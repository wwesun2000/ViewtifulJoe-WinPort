#!/usr/bin/env python3
"""
Zero-dependency pure-Python pixel-level dual-backend visual comparator
(Vulkan 1.3 vs. Direct3D 11) for Viewtiful Joe WinPort.

Reads uncompressed 24/32-bit BMP and 8-bit RGB/RGBA PNG frames (or crops),
computes MAE, RMSE, PSNR, max channel difference, differing pixel ratio,
and anomaly hotspot bounding box, and writes a highlighted diff PNG.
"""
from __future__ import annotations

import argparse
import json
import math
import struct
import sys
import zlib
from dataclasses import asdict, dataclass
from pathlib import Path

PNG_SIGNATURE = b"\x89PNG\r\n\x1a\n"


@dataclass(frozen=True)
class RgbImage:
    width: int
    height: int
    rgb: bytes

    def __post_init__(self) -> None:
        if self.width <= 0 or self.height <= 0:
            raise ValueError(f"Invalid image dimensions: {self.width}x{self.height}")
        expected = self.width * self.height * 3
        if len(self.rgb) != expected:
            raise ValueError(f"RGB buffer mismatch: got {len(self.rgb)}, expected {expected}")

    def crop(self, x: int, y: int, w: int, h: int) -> RgbImage:
        if x < 0 or y < 0 or w <= 0 or h <= 0 or x + w > self.width or y + h > self.height:
            raise ValueError(
                f"Crop ({x},{y},{w},{h}) out of bounds for {self.width}x{self.height}"
            )
        out = bytearray(w * h * 3)
        for row in range(h):
            src_off = ((y + row) * self.width + x) * 3
            dst_off = row * w * 3
            out[dst_off : dst_off + w * 3] = self.rgb[src_off : src_off + w * 3]
        return RgbImage(width=w, height=h, rgb=bytes(out))


@dataclass
class PixelDiffReport:
    ok: bool
    width: int
    height: int
    total_pixels: int
    mae: float
    rmse: float
    psnr_db: float | None
    max_channel_diff: int
    differing_pixel_count: int
    differing_pixel_ratio: float
    hotspot_bbox: list[int] | None
    diff_png_path: str | None = None
    failure_reasons: list[str] | None = None


def _paeth_predictor(a: int, b: int, c: int) -> int:
    p = a + b - c
    pa = abs(p - a)
    pb = abs(p - b)
    pc = abs(p - c)
    if pa <= pb and pa <= pc:
        return a
    if pb <= pc:
        return b
    return c


def read_bmp_rgb(path: Path) -> RgbImage:
    data = path.read_bytes()
    if len(data) < 54 or data[:2] != b"BM":
        raise ValueError(f"Invalid BMP file: {path}")
    bf_off_bits = struct.unpack_from("<I", data, 10)[0]
    bi_size, bi_w, bi_h, bi_planes, bi_bpp, bi_comp = struct.unpack_from("<IiiHHI", data, 14)
    if bi_size < 40 or bi_planes != 1 or bi_comp != 0 or bi_bpp not in (24, 32):
        raise ValueError(f"Unsupported BMP format in {path} (bpp={bi_bpp}, comp={bi_comp})")
    if bi_w <= 0 or bi_h == 0:
        raise ValueError(f"Invalid BMP dimensions {bi_w}x{bi_h}")

    top_down = bi_h < 0
    height = abs(bi_h)
    bpp_bytes = bi_bpp // 8
    stride = (bi_w * bpp_bytes + 3) & ~3
    if bf_off_bits + stride * height > len(data):
        raise ValueError(f"Truncated BMP payload in {path}")

    out = bytearray(bi_w * height * 3)
    for dst_y in range(height):
        src_y = dst_y if top_down else (height - 1 - dst_y)
        src_row = bf_off_bits + src_y * stride
        dst_row = dst_y * bi_w * 3
        for x in range(bi_w):
            s = src_row + x * bpp_bytes
            d = dst_row + x * 3
            out[d] = data[s + 2]
            out[d + 1] = data[s + 1]
            out[d + 2] = data[s]
    return RgbImage(width=bi_w, height=height, rgb=bytes(out))


def write_bmp24_rgb(img: RgbImage, path: Path) -> None:
    stride = (img.width * 3 + 3) & ~3
    pad = b"\x00" * (stride - img.width * 3)
    img_bytes = stride * img.height
    bfh = struct.pack("<2sIHHI", b"BM", 54 + img_bytes, 0, 0, 54)
    bih = struct.pack("<IIIHHIIIIII", 40, img.width, img.height, 1, 24, 0, img_bytes, 2835, 2835, 0, 0)
    rows = bytearray()
    for y in range(img.height - 1, -1, -1):
        row_start = y * img.width * 3
        for x in range(img.width):
            off = row_start + x * 3
            rows.append(img.rgb[off + 2])
            rows.append(img.rgb[off + 1])
            rows.append(img.rgb[off])
        rows.extend(pad)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(bfh + bih + bytes(rows))


def _png_chunk(chunk_type: bytes, payload: bytes) -> bytes:
    crc = zlib.crc32(chunk_type + payload) & 0xFFFFFFFF
    return struct.pack(">I", len(payload)) + chunk_type + payload + struct.pack(">I", crc)


def write_png_rgb(img: RgbImage, path: Path, compression_level: int = 6) -> None:
    ihdr = struct.pack(">IIBBBBB", img.width, img.height, 8, 2, 0, 0, 0)
    raw = bytearray()
    row_bytes = img.width * 3
    for y in range(img.height):
        raw.append(0)
        start = y * row_bytes
        raw.extend(img.rgb[start : start + row_bytes])
    idat = zlib.compress(bytes(raw), level=compression_level)
    blob = PNG_SIGNATURE + _png_chunk(b"IHDR", ihdr) + _png_chunk(b"IDAT", idat) + _png_chunk(b"IEND", b"")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(blob)


def read_png_rgb(path: Path) -> RgbImage:
    data = path.read_bytes()
    if len(data) < 33 or data[:8] != PNG_SIGNATURE:
        raise ValueError(f"Invalid PNG signature in {path}")

    pos = 8
    width = height = bit_depth = color_type = 0
    idat_parts: list[bytes] = []
    while pos + 12 <= len(data):
        length = struct.unpack_from(">I", data, pos)[0]
        ctype = data[pos + 4 : pos + 8]
        payload_start = pos + 8
        payload_end = payload_start + length
        if payload_end + 4 > len(data):
            raise ValueError(f"Truncated PNG chunk {ctype!r} in {path}")
        payload = data[payload_start:payload_end]
        pos = payload_end + 4

        if ctype == b"IHDR":
            width, height, bit_depth, color_type, comp, flt, interlace = struct.unpack(">IIBBBBB", payload)
            if bit_depth != 8 or color_type not in (2, 6) or comp != 0 or flt != 0 or interlace != 0:
                raise ValueError(
                    f"Unsupported PNG format in {path} (depth={bit_depth}, color={color_type}, interlace={interlace})"
                )
        elif ctype == b"IDAT":
            idat_parts.append(payload)
        elif ctype == b"IEND":
            break

    if width <= 0 or height <= 0 or not idat_parts:
        raise ValueError(f"Incomplete PNG data in {path}")

    bpp = 3 if color_type == 2 else 4
    row_bytes = width * bpp
    decompressed = zlib.decompress(b"".join(idat_parts))
    if len(decompressed) < height * (row_bytes + 1):
        raise ValueError(f"Truncated PNG scanlines in {path}")

    prev_row = bytearray(row_bytes)
    rgb_out = bytearray(width * height * 3)
    in_pos = 0
    for y in range(height):
        flt_type = decompressed[in_pos]
        in_pos += 1
        cur_row = bytearray(decompressed[in_pos : in_pos + row_bytes])
        in_pos += row_bytes

        if flt_type == 1:  # Sub
            for i in range(bpp, row_bytes):
                cur_row[i] = (cur_row[i] + cur_row[i - bpp]) & 0xFF
        elif flt_type == 2:  # Up
            for i in range(row_bytes):
                cur_row[i] = (cur_row[i] + prev_row[i]) & 0xFF
        elif flt_type == 3:  # Average
            for i in range(row_bytes):
                left = cur_row[i - bpp] if i >= bpp else 0
                cur_row[i] = (cur_row[i] + ((left + prev_row[i]) >> 1)) & 0xFF
        elif flt_type == 4:  # Paeth
            for i in range(row_bytes):
                left = cur_row[i - bpp] if i >= bpp else 0
                up = prev_row[i]
                up_left = prev_row[i - bpp] if i >= bpp else 0
                cur_row[i] = (cur_row[i] + _paeth_predictor(left, up, up_left)) & 0xFF
        elif flt_type != 0:
            raise ValueError(f"Unsupported PNG filter type {flt_type} in {path}")

        dst_base = y * width * 3
        if bpp == 3:
            rgb_out[dst_base : dst_base + width * 3] = cur_row
        else:
            for x in range(width):
                s = x * 4
                d = dst_base + x * 3
                rgb_out[d] = cur_row[s]
                rgb_out[d + 1] = cur_row[s + 1]
                rgb_out[d + 2] = cur_row[s + 2]
        prev_row = cur_row

    return RgbImage(width=width, height=height, rgb=bytes(rgb_out))


def load_image_rgb(path: Path) -> RgbImage:
    sig = path.read_bytes()[:8]
    if sig.startswith(b"BM"):
        return read_bmp_rgb(path)
    if sig == PNG_SIGNATURE:
        return read_png_rgb(path)
    raise ValueError(f"Unsupported image format (expected BMP or PNG): {path}")


def compare_images(
    img_a: RgbImage,
    img_b: RgbImage,
    *,
    pixel_threshold: int = 0,
    amplification: float = 4.0,
    diff_out_path: Path | None = None,
    max_mae: float | None = None,
    max_rmse: float | None = None,
    min_psnr_db: float | None = None,
) -> tuple[PixelDiffReport, RgbImage]:
    if img_a.width != img_b.width or img_a.height != img_b.height:
        raise ValueError(
            f"Dimension mismatch: {img_a.width}x{img_a.height} vs {img_b.width}x{img_b.height}"
        )

    w, h = img_a.width, img_a.height
    total_pixels = w * h
    total_channels = total_pixels * 3
    buf_a = img_a.rgb
    buf_b = img_b.rgb

    sum_abs = 0
    sum_sq = 0
    max_diff = 0
    diff_pixels = 0
    min_x, min_y = w, h
    max_x, max_y = -1, -1

    diff_rgb = bytearray(total_channels)
    for y in range(h):
        row_off = y * w * 3
        for x in range(w):
            off = row_off + x * 3
            dr = abs(buf_a[off] - buf_b[off])
            dg = abs(buf_a[off + 1] - buf_b[off + 1])
            db = abs(buf_a[off + 2] - buf_b[off + 2])

            sum_abs += dr + dg + db
            sum_sq += dr * dr + dg * dg + db * db
            px_max = dr if dr >= dg and dr >= db else (dg if dg >= db else db)
            if px_max > max_diff:
                max_diff = px_max

            if px_max > pixel_threshold:
                diff_pixels += 1
                if x < min_x:
                    min_x = x
                if y < min_y:
                    min_y = y
                if x > max_x:
                    max_x = x
                if y > max_y:
                    max_y = y
                amp = min(255, int(px_max * amplification))
                diff_rgb[off] = 255
                diff_rgb[off + 1] = max(0, 220 - amp)
                diff_rgb[off + 2] = min(255, amp)
            else:
                gray = (buf_a[off] * 77 + buf_a[off + 1] * 150 + buf_a[off + 2] * 29) >> 10
                diff_rgb[off] = gray
                diff_rgb[off + 1] = gray
                diff_rgb[off + 2] = gray

    mae = sum_abs / float(total_channels)
    rmse = math.sqrt(sum_sq / float(total_channels))
    psnr_db = None if rmse == 0.0 else (20.0 * math.log10(255.0 / rmse))
    hotspot = [min_x, min_y, max_x, max_y] if diff_pixels > 0 else None

    diff_img = RgbImage(width=w, height=h, rgb=bytes(diff_rgb))
    diff_path_str: str | None = None
    if diff_out_path is not None:
        write_png_rgb(diff_img, diff_out_path)
        diff_path_str = str(diff_out_path)

    failures: list[str] = []
    if max_mae is not None and mae > max_mae:
        failures.append(f"MAE {mae:.4f} exceeds limit {max_mae:.4f}")
    if max_rmse is not None and rmse > max_rmse:
        failures.append(f"RMSE {rmse:.4f} exceeds limit {max_rmse:.4f}")
    if min_psnr_db is not None and psnr_db is not None and psnr_db < min_psnr_db:
        failures.append(f"PSNR {psnr_db:.2f} dB below limit {min_psnr_db:.2f} dB")

    report = PixelDiffReport(
        ok=len(failures) == 0,
        width=w,
        height=h,
        total_pixels=total_pixels,
        mae=round(mae, 6),
        rmse=round(rmse, 6),
        psnr_db=(None if psnr_db is None else round(psnr_db, 4)),
        max_channel_diff=max_diff,
        differing_pixel_count=diff_pixels,
        differing_pixel_ratio=round(diff_pixels / float(total_pixels), 6),
        hotspot_bbox=hotspot,
        diff_png_path=diff_path_str,
        failure_reasons=failures,
    )
    return report, diff_img


def _parse_crop(spec: str) -> tuple[int, int, int, int]:
    parts = [int(p.strip()) for p in spec.split(",")]
    if len(parts) != 4:
        raise ValueError(f"Invalid --crop format (expected x,y,w,h): {spec}")
    return (parts[0], parts[1], parts[2], parts[3])


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Pure-Python BMP/PNG golden pixel diff comparator.")
    parser.add_argument("image_a", type=Path, help="Reference BMP/PNG frame")
    parser.add_argument("image_b", type=Path, help="Candidate BMP/PNG frame")
    parser.add_argument("--crop", type=str, default=None, help="Optional crop box: x,y,w,h")
    parser.add_argument("--pixel-threshold", type=int, default=0, help="Per-channel diff threshold")
    parser.add_argument("--diff-out", type=Path, default=None, help="Optional highlighted diff PNG path")
    parser.add_argument("--max-mae", type=float, default=None, help="Maximum allowed MAE")
    parser.add_argument("--max-rmse", type=float, default=None, help="Maximum allowed RMSE")
    parser.add_argument("--min-psnr", type=float, default=None, help="Minimum allowed PSNR (dB)")
    args = parser.parse_args(argv)

    img_a = load_image_rgb(args.image_a)
    img_b = load_image_rgb(args.image_b)
    if args.crop:
        cx, cy, cw, ch = _parse_crop(args.crop)
        img_a = img_a.crop(cx, cy, cw, ch)
        img_b = img_b.crop(cx, cy, cw, ch)

    report, _ = compare_images(
        img_a,
        img_b,
        pixel_threshold=args.pixel_threshold,
        diff_out_path=args.diff_out,
        max_mae=args.max_mae,
        max_rmse=args.max_rmse,
        min_psnr_db=args.min_psnr,
    )
    print(json.dumps(asdict(report), ensure_ascii=False, indent=2))
    return 0 if report.ok else 1


if __name__ == "__main__":
    sys.exit(main())

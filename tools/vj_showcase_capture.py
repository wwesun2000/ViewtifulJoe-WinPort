#!/usr/bin/env python3
"""
Automated showcase media capture, pure-Python BMP->PNG encoder, side-by-side / grid
comparison composer, and MANIFEST.md status updater for Viewtiful Joe WinPort.

Zero third-party dependencies: uses Python standard library (`zlib`, `struct`) for
standards-compliant 24-bit RGB PNG encoding and pixel-exact compositing.
"""
from __future__ import annotations

import argparse
import json
import struct
import subprocess
import sys
import zlib
from dataclasses import dataclass
from pathlib import Path
from typing import Any

PNG_SIGNATURE = b"\x89PNG\r\n\x1a\n"
COMIC_CRIMSON = (230, 33, 23)
DEEP_CEL_NAVY = (27, 32, 54)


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
            raise ValueError(f"RGB buffer size mismatch: got {len(self.rgb)}, expected {expected}")

    def get_pixel(self, x: int, y: int) -> tuple[int, int, int]:
        off = (y * self.width + x) * 3
        return (self.rgb[off], self.rgb[off + 1], self.rgb[off + 2])


def write_bmp24_rgb(img: RgbImage, out_path: Path) -> None:
    """Writes an uncompressed bottom-up 24-bit BMP (useful for synthetic fixtures/tests)."""
    row_stride = (img.width * 3 + 3) & ~3
    pad_bytes = b"\x00" * (row_stride - img.width * 3)
    img_bytes = row_stride * img.height
    file_size = 54 + img_bytes

    bfh = struct.pack("<2sIHHI", b"BM", file_size, 0, 0, 54)
    bih = struct.pack(
        "<IIIHHIIIIII",
        40,
        img.width,
        img.height,
        1,
        24,
        0,
        img_bytes,
        2835,
        2835,
        0,
        0,
    )
    rows = bytearray()
    for y in range(img.height - 1, -1, -1):
        row_start = y * img.width * 3
        for x in range(img.width):
            off = row_start + x * 3
            rows.append(img.rgb[off + 2])  # B
            rows.append(img.rgb[off + 1])  # G
            rows.append(img.rgb[off])      # R
        rows.extend(pad_bytes)

    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_bytes(bfh + bih + bytes(rows))


def read_bmp_rgb(bmp_path: Path) -> RgbImage:
    """Reads an uncompressed 24-bit or 32-bit BI_RGB Windows BMP into top-down RGB bytes."""
    data = bmp_path.read_bytes()
    if len(data) < 54 or data[:2] != b"BM":
        raise ValueError(f"Not a valid BMP file: {bmp_path}")

    bf_off_bits = struct.unpack_from("<I", data, 10)[0]
    bi_size, bi_w, bi_h, bi_planes, bi_bpp, bi_comp = struct.unpack_from("<IiiHHI", data, 14)
    if bi_size < 40 or bi_planes != 1 or bi_comp != 0:
        raise ValueError(f"Unsupported BMP header in {bmp_path} (size={bi_size}, comp={bi_comp})")
    if bi_bpp not in (24, 32):
        raise ValueError(f"Unsupported BMP bit depth {bi_bpp} in {bmp_path} (expected 24 or 32)")
    if bi_w <= 0 or bi_h == 0:
        raise ValueError(f"Invalid BMP dimensions {bi_w}x{bi_h} in {bmp_path}")

    top_down = bi_h < 0
    height = abs(bi_h)
    bytes_per_px = bi_bpp // 8
    row_stride = (bi_w * bytes_per_px + 3) & ~3
    if bf_off_bits + row_stride * height > len(data):
        raise ValueError(f"Truncated BMP pixel payload in {bmp_path}")

    out = bytearray(bi_w * height * 3)
    for dst_y in range(height):
        src_y = dst_y if top_down else (height - 1 - dst_y)
        src_row = bf_off_bits + src_y * row_stride
        dst_row = dst_y * bi_w * 3
        for x in range(bi_w):
            s = src_row + x * bytes_per_px
            d = dst_row + x * 3
            out[d] = data[s + 2]      # R
            out[d + 1] = data[s + 1]  # G
            out[d + 2] = data[s]      # B
    return RgbImage(width=bi_w, height=height, rgb=bytes(out))


def _png_chunk(chunk_type: bytes, payload: bytes) -> bytes:
    crc = zlib.crc32(chunk_type + payload) & 0xFFFFFFFF
    return struct.pack(">I", len(payload)) + chunk_type + payload + struct.pack(">I", crc)


def encode_png_rgb(img: RgbImage, compression_level: int = 6) -> bytes:
    """Pure-Python standards-compliant 8-bit RGB PNG encoder using zlib + struct."""
    ihdr = struct.pack(">IIBBBBB", img.width, img.height, 8, 2, 0, 0, 0)
    raw_scanlines = bytearray()
    row_bytes = img.width * 3
    for y in range(img.height):
        raw_scanlines.append(0)  # Filter type 0 (None)
        start = y * row_bytes
        raw_scanlines.extend(img.rgb[start : start + row_bytes])
    compressed = zlib.compress(bytes(raw_scanlines), level=compression_level)
    return (
        PNG_SIGNATURE
        + _png_chunk(b"IHDR", ihdr)
        + _png_chunk(b"IDAT", compressed)
        + _png_chunk(b"IEND", b"")
    )


def write_png_rgb(img: RgbImage, out_path: Path) -> None:
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_bytes(encode_png_rgb(img))


def convert_bmp_to_png(bmp_path: Path, png_path: Path) -> RgbImage:
    img = read_bmp_rgb(bmp_path)
    write_png_rgb(img, png_path)
    return img


def resize_nearest_rgb(img: RgbImage, target_w: int, target_h: int) -> RgbImage:
    if target_w <= 0 or target_h <= 0:
        raise ValueError(f"Invalid target size: {target_w}x{target_h}")
    if img.width == target_w and img.height == target_h:
        return img
    out = bytearray(target_w * target_h * 3)
    for dy in range(target_h):
        sy = (dy * img.height) // target_h
        s_row = sy * img.width * 3
        d_row = dy * target_w * 3
        for dx in range(target_w):
            sx = (dx * img.width) // target_w
            s = s_row + sx * 3
            d = d_row + dx * 3
            out[d : d + 3] = img.rgb[s : s + 3]
    return RgbImage(width=target_w, height=target_h, rgb=bytes(out))


def _blit_rgb(dst: bytearray, dst_w: int, src: RgbImage, ox: int, oy: int) -> None:
    src_row_bytes = src.width * 3
    for y in range(src.height):
        d_off = ((oy + y) * dst_w + ox) * 3
        s_off = y * src_row_bytes
        dst[d_off : d_off + src_row_bytes] = src.rgb[s_off : s_off + src_row_bytes]


def _fill_rect_rgb(
    dst: bytearray,
    dst_w: int,
    x: int,
    y: int,
    w: int,
    h: int,
    color: tuple[int, int, int],
) -> None:
    px = bytes(color)
    row_fill = px * w
    for row in range(y, y + h):
        off = (row * dst_w + x) * 3
        dst[off : off + w * 3] = row_fill


def compose_side_by_side(
    left: RgbImage,
    right: RgbImage,
    *,
    divider_px: int = 6,
    divider_rgb: tuple[int, int, int] = COMIC_CRIMSON,
    bg_rgb: tuple[int, int, int] = DEEP_CEL_NAVY,
) -> RgbImage:
    """Composes two images horizontally with uniform height alignment and a solid divider bar."""
    target_h = max(left.height, right.height)
    left_w = max(1, round(left.width * target_h / left.height)) if left.height != target_h else left.width
    right_w = max(1, round(right.width * target_h / right.height)) if right.height != target_h else right.width

    left_scaled = resize_nearest_rgb(left, left_w, target_h)
    right_scaled = resize_nearest_rgb(right, right_w, target_h)

    total_w = left_scaled.width + divider_px + right_scaled.width
    canvas = bytearray(bytes(bg_rgb) * (total_w * target_h))
    _blit_rgb(canvas, total_w, left_scaled, 0, 0)
    if divider_px > 0:
        _fill_rect_rgb(canvas, total_w, left_scaled.width, 0, divider_px, target_h, divider_rgb)
    _blit_rgb(canvas, total_w, right_scaled, left_scaled.width + divider_px, 0)
    return RgbImage(width=total_w, height=target_h, rgb=bytes(canvas))


def compose_grid(
    images: list[RgbImage],
    *,
    cols: int = 2,
    pad_px: int = 8,
    bg_rgb: tuple[int, int, int] = DEEP_CEL_NAVY,
) -> RgbImage:
    """Composes multiple showcase slots into a clean uniform contact-sheet grid."""
    if not images:
        raise ValueError("compose_grid requires at least one image")
    cols = max(1, min(cols, len(images)))
    rows = (len(images) + cols - 1) // cols
    cell_w = max(im.width for im in images)
    cell_h = max(im.height for im in images)

    total_w = cols * cell_w + (cols + 1) * pad_px
    total_h = rows * cell_h + (rows + 1) * pad_px
    canvas = bytearray(bytes(bg_rgb) * (total_w * total_h))

    for idx, im in enumerate(images):
        r = idx // cols
        c = idx % cols
        fitted = resize_nearest_rgb(im, cell_w, cell_h)
        ox = pad_px + c * (cell_w + pad_px)
        oy = pad_px + r * (cell_h + pad_px)
        _blit_rgb(canvas, total_w, fitted, ox, oy)

    return RgbImage(width=total_w, height=total_h, rgb=bytes(canvas))


def update_manifest_statuses(manifest_path: Path, captured_rel_paths: set[str]) -> int:
    """Marks matching `Planned` rows in media/showcase/MANIFEST.md as `Captured` (preserves `Verified`)."""
    if not manifest_path.is_file():
        return 0
    lines = manifest_path.read_text(encoding="utf-8").splitlines()
    updated = 0
    new_lines: list[str] = []
    for line in lines:
        if "| `Planned` |" in line and any(f"`{p}`" in line for p in captured_rel_paths):
            line = line.replace("| `Planned` |", "| `Captured` |", 1)
            updated += 1
        new_lines.append(line)
    if updated > 0:
        manifest_path.write_text("\n".join(new_lines) + "\n", encoding="utf-8")
    return updated


def run_dump_launcher(port_exe: Path, out_bmp: Path, out_png: Path) -> bool:
    out_bmp.parent.mkdir(parents=True, exist_ok=True)
    proc = subprocess.run(
        [str(port_exe), "--dump-launcher", str(out_bmp)],
        capture_output=True,
        text=True,
        encoding="utf-8",
        check=False,
    )
    if proc.returncode != 0 or not out_bmp.is_file():
        return False
    convert_bmp_to_png(out_bmp, out_png)
    return True


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Automated showcase capture & pure-Python BMP->PNG / comparison sheet builder"
    )
    parser.add_argument("--port-exe", default="build/src/runtime/Release/vj_port.exe")
    parser.add_argument("--out-dir", default="media/showcase")
    parser.add_argument("--manifest", default="media/showcase/MANIFEST.md")
    parser.add_argument("--dump-launcher", action="store_true", help="Capture static launcher via --dump-launcher")
    parser.add_argument("--pair-left", default="", help="Optional left BMP/PNG for side-by-side comparison")
    parser.add_argument("--pair-right", default="", help="Optional right BMP/PNG for side-by-side comparison")
    parser.add_argument("--pair-out", default="", help="Output PNG path for side-by-side comparison")
    parser.add_argument("--update-manifest", action="store_true", help="Update Planned -> Captured in MANIFEST.md")
    args = parser.parse_args(argv)

    out_dir = Path(args.out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)
    report: dict[str, Any] = {"ok": True, "outputs": []}

    if args.dump_launcher:
        port_exe = Path(args.port_exe)
        if not port_exe.is_file():
            print(f"[ERROR] --port-exe not found: {port_exe}", file=sys.stderr)
            return 2
        tmp_bmp = out_dir / "m2_launcher_live.bmp"
        out_png = out_dir / "m2_launcher_live.png"
        if not run_dump_launcher(port_exe, tmp_bmp, out_png):
            print("[ERROR] --dump-launcher failed", file=sys.stderr)
            return 1
        tmp_bmp.unlink(missing_ok=True)
        report["outputs"].append(out_png.as_posix())

    if args.pair_left and args.pair_right and args.pair_out:
        left_img = read_bmp_rgb(Path(args.pair_left))
        right_img = read_bmp_rgb(Path(args.pair_right))
        comp = compose_side_by_side(left_img, right_img)
        pair_out = Path(args.pair_out)
        write_png_rgb(comp, pair_out)
        report["outputs"].append(pair_out.as_posix())

    if args.update_manifest and report["outputs"]:
        count = update_manifest_statuses(Path(args.manifest), set(report["outputs"]))
        report["manifest_rows_updated"] = count

    print(json.dumps(report, ensure_ascii=False, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

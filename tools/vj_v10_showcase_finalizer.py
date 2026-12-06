#!/usr/bin/env python3
"""
Live Showcase Comparison Stitcher & MANIFEST Sync Tool (VjV10).

Pure Python 3.11+ standard library only (zlib/struct, zero PIL/Pillow).
  - Validates captured Vulkan (16:9) and D3D11 (21:9) PNGs from build/v10_live_qa_*.
  - Enforces non_black_ratio >= 0.30 and valid dimensions.
  - Stitches clean side-by-side comparison PNGs with a high-contrast divider.
  - Audits media/showcase/MANIFEST.md to report captured vs missing entries.
"""
from __future__ import annotations

import argparse
import dataclasses
import json
import re
import struct
import sys
import tempfile
import zlib
from pathlib import Path
from typing import Any

VJV10_SHOWCASE_MIN_NON_BLACK = 0.30
VJV10_BLACK_LUMA_THRESHOLD = 8
VJV10_DIVIDER_WIDTH = 6


@dataclasses.dataclass
class VjV10PngImage:
    width: int
    height: int
    rgb: bytes

    @property
    def non_black_ratio(self) -> float:
        total = self.width * self.height
        if total <= 0:
            return 0.0
        non_black = 0
        rgb = self.rgb
        for i in range(0, len(rgb), 3):
            luma = (rgb[i] * 77 + rgb[i + 1] * 150 + rgb[i + 2] * 29) >> 8
            if luma > VJV10_BLACK_LUMA_THRESHOLD:
                non_black += 1
        return round(non_black / float(total), 4)


def _paeth(a: int, b: int, c: int) -> int:
    p = a + b - c
    pa = abs(p - a)
    pb = abs(p - b)
    pc = abs(p - c)
    if pa <= pb and pa <= pc:
        return a
    if pb <= pc:
        return b
    return c


def vj_v10_read_png(path: Path) -> VjV10PngImage:
    data = path.read_bytes()
    if len(data) < 8 or data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError(f"Invalid PNG header: {path}")
    pos = 8
    width = 0
    height = 0
    bit_depth = 0
    color_type = 0
    idat_chunks: list[bytes] = []
    while pos + 8 <= len(data):
        length = struct.unpack(">I", data[pos:pos + 4])[0]
        ctype = data[pos + 4:pos + 8]
        chunk = data[pos + 8:pos + 8 + length]
        pos += 12 + length
        if ctype == b"IHDR":
            width, height, bit_depth, color_type, _, _, interlace = struct.unpack(">IIBBBBB", chunk)
            if bit_depth != 8 or color_type not in (2, 6) or interlace != 0:
                raise ValueError(f"Unsupported PNG format: depth={bit_depth}, type={color_type}")
        elif ctype == b"IDAT":
            idat_chunks.append(chunk)
        elif ctype == b"IEND":
            break
    if width <= 0 or height <= 0:
        raise ValueError(f"Invalid PNG dimensions in {path}")

    bpp = 3 if color_type == 2 else 4
    stride = width * bpp
    raw = zlib.decompress(b"".join(idat_chunks))
    out_rgb = bytearray(width * height * 3)
    prev = bytearray(stride)
    src = 0
    dst = 0
    for _ in range(height):
        flt = raw[src]
        src += 1
        row = bytearray(raw[src:src + stride])
        src += stride
        if flt == 1:
            for i in range(bpp, stride):
                row[i] = (row[i] + row[i - bpp]) & 0xFF
        elif flt == 2:
            for i in range(stride):
                row[i] = (row[i] + prev[i]) & 0xFF
        elif flt == 3:
            for i in range(stride):
                left = row[i - bpp] if i >= bpp else 0
                row[i] = (row[i] + ((left + prev[i]) >> 1)) & 0xFF
        elif flt == 4:
            for i in range(stride):
                left = row[i - bpp] if i >= bpp else 0
                up = prev[i]
                up_left = prev[i - bpp] if i >= bpp else 0
                row[i] = (row[i] + _paeth(left, up, up_left)) & 0xFF
        elif flt != 0:
            raise ValueError(f"Unsupported PNG filter: {flt}")

        if bpp == 3:
            out_rgb[dst:dst + stride] = row
            dst += stride
        else:
            for x in range(0, stride, 4):
                out_rgb[dst] = row[x]
                out_rgb[dst + 1] = row[x + 1]
                out_rgb[dst + 2] = row[x + 2]
                dst += 3
        prev = row
    return VjV10PngImage(width=width, height=height, rgb=bytes(out_rgb))


def vj_v10_write_png(path: Path, img: VjV10PngImage) -> None:
    def _chunk(ctype: bytes, payload: bytes) -> bytes:
        crc = zlib.crc32(ctype + payload) & 0xFFFFFFFF
        return struct.pack(">I", len(payload)) + ctype + payload + struct.pack(">I", crc)

    stride = img.width * 3
    raw = bytearray()
    for y in range(img.height):
        raw.append(0)
        raw.extend(img.rgb[y * stride:(y + 1) * stride])
    ihdr = struct.pack(">IIBBBBB", img.width, img.height, 8, 2, 0, 0, 0)
    png = b"\x89PNG\r\n\x1a\n" + _chunk(b"IHDR", ihdr) + _chunk(b"IDAT", zlib.compress(bytes(raw), 6)) + _chunk(b"IEND", b"")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(png)


def vj_v10_resize_nearest(img: VjV10PngImage, target_w: int, target_h: int) -> VjV10PngImage:
    if img.width == target_w and img.height == target_h:
        return img
    out = bytearray(target_w * target_h * 3)
    src = img.rgb
    for y in range(target_h):
        sy = (y * img.height) // target_h
        srow = sy * img.width * 3
        drow = y * target_w * 3
        for x in range(target_w):
            sx = (x * img.width) // target_w
            so = srow + sx * 3
            do = drow + x * 3
            out[do] = src[so]
            out[do + 1] = src[so + 1]
            out[do + 2] = src[so + 2]
    return VjV10PngImage(width=target_w, height=target_h, rgb=bytes(out))


def vj_v10_stitch_side_by_side(
    left_path: Path,
    right_path: Path,
    out_path: Path,
    *,
    min_non_black: float = VJV10_SHOWCASE_MIN_NON_BLACK,
    divider_width: int = VJV10_DIVIDER_WIDTH,
) -> dict[str, Any]:
    left = vj_v10_read_png(left_path)
    right = vj_v10_read_png(right_path)

    l_ratio = left.non_black_ratio
    r_ratio = right.non_black_ratio
    if l_ratio < min_non_black:
        raise ValueError(f"Left image failed non_black_ratio ({l_ratio:.4f} < {min_non_black}): {left_path}")
    if r_ratio < min_non_black:
        raise ValueError(f"Right image failed non_black_ratio ({r_ratio:.4f} < {min_non_black}): {right_path}")

    target_h = max(left.height, right.height)
    l_w = max(1, int(round(left.width * (target_h / float(left.height)))))
    r_w = max(1, int(round(right.width * (target_h / float(right.height)))))
    left_scaled = vj_v10_resize_nearest(left, l_w, target_h)
    right_scaled = vj_v10_resize_nearest(right, r_w, target_h)

    total_w = l_w + divider_width + r_w
    stitched = bytearray(total_w * target_h * 3)
    # High-contrast divider: 1px black border, gold core (255, 215, 0), 1px black border
    div_row = bytearray(divider_width * 3)
    for dx in range(divider_width):
        if dx == 0 or dx == divider_width - 1:
            div_row[dx * 3:dx * 3 + 3] = b"\x00\x00\x00"
        else:
            div_row[dx * 3:dx * 3 + 3] = b"\xFF\xD7\x00"

    l_stride = l_w * 3
    r_stride = r_w * 3
    d_stride = divider_width * 3
    out_stride = total_w * 3
    for y in range(target_h):
        d_off = y * out_stride
        stitched[d_off:d_off + l_stride] = left_scaled.rgb[y * l_stride:(y + 1) * l_stride]
        stitched[d_off + l_stride:d_off + l_stride + d_stride] = div_row
        stitched[d_off + l_stride + d_stride:d_off + out_stride] = right_scaled.rgb[y * r_stride:(y + 1) * r_stride]

    out_img = VjV10PngImage(width=total_w, height=target_h, rgb=bytes(stitched))
    vj_v10_write_png(out_path, out_img)
    return {
        "output_path": str(out_path),
        "width": total_w,
        "height": target_h,
        "left_non_black_ratio": l_ratio,
        "right_non_black_ratio": r_ratio,
        "stitched_non_black_ratio": out_img.non_black_ratio,
    }


def vj_v10_audit_showcase_manifest(manifest_path: Path, showcase_dir: Path) -> dict[str, Any]:
    if not manifest_path.is_file():
        return {
            "manifest_exists": False,
            "expected_entries": [],
            "captured_entries": [],
            "missing_entries": [],
            "all_captured": False,
        }
    text = manifest_path.read_text(encoding="utf-8")
    pattern = re.compile(r"`?([A-Za-z0-9_\-./]+\.(?:png|mp4|webp|jpg))`?")
    expected: list[str] = []
    seen: set[str] = set()
    for match in pattern.finditer(text):
        rel = match.group(1).strip()
        if rel not in seen:
            seen.add(rel)
            expected.append(rel)

    captured: list[str] = []
    missing: list[str] = []
    for rel in expected:
        cand = showcase_dir / rel
        cand_name = showcase_dir / Path(rel).name
        if cand.is_file() or cand_name.is_file():
            captured.append(rel)
        else:
            missing.append(rel)

    return {
        "manifest_exists": True,
        "expected_entries": expected,
        "captured_entries": captured,
        "missing_entries": missing,
        "all_captured": len(expected) > 0 and len(missing) == 0,
    }


def vj_v10_run_mock_self_test() -> int:
    with tempfile.TemporaryDirectory(prefix="vj_v10_showcase_selftest_") as tmp:
        root = Path(tmp)
        vk_png = root / "vk_16x9.png"
        d3d_png = root / "d3d11_21x9.png"
        stitched_png = root / "comparison_vk_vs_d3d11.png"

        # Generate synthetic 16:9 and 21:9 non-black PNGs
        w1, h1 = 64, 36
        rgb1 = bytes([(40 + (x * 180) // w1) & 0xFF for y in range(h1) for x in range(w1) for _ in range(3)])
        vj_v10_write_png(vk_png, VjV10PngImage(w1, h1, rgb1))

        w2, h2 = 84, 36
        rgb2 = bytes([(60 + (y * 160) // h2) & 0xFF for y in range(h2) for x in range(w2) for _ in range(3)])
        vj_v10_write_png(d3d_png, VjV10PngImage(w2, h2, rgb2))

        res = vj_v10_stitch_side_by_side(vk_png, d3d_png, stitched_png)
        if res["width"] != (w1 + VJV10_DIVIDER_WIDTH + w2) or res["height"] != 36:
            print(f"[FAIL] unexpected stitched dimensions: {res}", file=sys.stderr)
            return 1

        manifest = root / "MANIFEST.md"
        manifest.write_text(
            "# Showcase Manifest\n- `comparison_vk_vs_d3d11.png`\n- `missing_trailer_shot.png`\n",
            encoding="utf-8",
        )
        audit = vj_v10_audit_showcase_manifest(manifest, root)
        if audit["captured_entries"] != ["comparison_vk_vs_d3d11.png"] or audit["missing_entries"] != ["missing_trailer_shot.png"]:
            print(f"[FAIL] unexpected manifest audit: {audit}", file=sys.stderr)
            return 1

    print("[PASS] vj_v10_showcase_finalizer --mock-self-test (PNG roundtrip + stitch + MANIFEST audit OK)")
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="VjV10 Live Showcase Comparison Stitcher & MANIFEST Sync Tool")
    parser.add_argument("--left", type=Path, default=None, help="Left (Vulkan 16:9) PNG path")
    parser.add_argument("--right", type=Path, default=None, help="Right (D3D11 21:9) PNG path")
    parser.add_argument("--out", type=Path, default=None, help="Output side-by-side comparison PNG path")
    parser.add_argument("--manifest", type=Path, default=Path("media/showcase/MANIFEST.md"))
    parser.add_argument("--showcase-dir", type=Path, default=Path("media/showcase"))
    parser.add_argument("--report-out", type=Path, default=None)
    parser.add_argument("--mock-self-test", action="store_true")
    args = parser.parse_args(argv)

    if args.mock_self_test:
        return vj_v10_run_mock_self_test()

    report: dict[str, Any] = {"schema_version": "10.0"}
    if args.left and args.right and args.out:
        report["stitch"] = vj_v10_stitch_side_by_side(args.left, args.right, args.out)
    report["manifest_audit"] = vj_v10_audit_showcase_manifest(args.manifest, args.showcase_dir)

    payload = json.dumps(report, indent=2, ensure_ascii=False) + "\n"
    if args.report_out:
        args.report_out.parent.mkdir(parents=True, exist_ok=True)
        args.report_out.write_text(payload, encoding="utf-8")
    print(payload)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

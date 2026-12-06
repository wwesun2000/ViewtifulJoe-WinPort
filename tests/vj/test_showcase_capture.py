#!/usr/bin/env python3
"""
Non-ISO unit tests for tools/vj_showcase_capture.py:
  - Pure-Python 24-bit/32-bit BMP reader (bottom-up, top-down, odd-width row stride padding)
  - Pure-Python zlib+struct PNG encoder (header/CRC32/IDAT pixel round-trip verification)
  - Side-by-side 4:3 vs 16:9 comparison composer & multi-slot contact-sheet grid composer
  - MANIFEST.md status updater (`Planned` -> `Captured`, preserving `Verified`)
"""
from __future__ import annotations

import struct
import sys
import tempfile
import unittest
import zlib
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools"))

import vj_showcase_capture as sc  # noqa: E402


def decode_png_rgb_for_test(png_bytes: bytes) -> tuple[int, int, bytes]:
    assert png_bytes[:8] == sc.PNG_SIGNATURE, "Invalid PNG signature"
    pos = 8
    width = 0
    height = 0
    idat = bytearray()
    saw_iend = False
    while pos < len(png_bytes):
        length = struct.unpack_from(">I", png_bytes, pos)[0]
        ctype = png_bytes[pos + 4 : pos + 8]
        payload = png_bytes[pos + 8 : pos + 8 + length]
        crc_got = struct.unpack_from(">I", png_bytes, pos + 8 + length)[0]
        crc_exp = zlib.crc32(ctype + payload) & 0xFFFFFFFF
        assert crc_got == crc_exp, f"CRC mismatch on chunk {ctype!r}"
        pos += 12 + length
        if ctype == b"IHDR":
            width, height, bit_depth, color_type, comp, flt, interlace = struct.unpack(">IIBBBBB", payload)
            assert (bit_depth, color_type, comp, flt, interlace) == (8, 2, 0, 0, 0)
        elif ctype == b"IDAT":
            idat.extend(payload)
        elif ctype == b"IEND":
            saw_iend = True
            break
    assert saw_iend, "Missing IEND chunk"
    raw = zlib.decompress(bytes(idat))
    row_len = width * 3
    rgb = bytearray()
    for y in range(height):
        row_start = y * (row_len + 1)
        assert raw[row_start] == 0, "Expected filter type 0"
        rgb.extend(raw[row_start + 1 : row_start + 1 + row_len])
    return width, height, bytes(rgb)


def make_solid_image(w: int, h: int, color: tuple[int, int, int]) -> sc.RgbImage:
    return sc.RgbImage(width=w, height=h, rgb=bytes(color) * (w * h))


class TestShowcaseCapture(unittest.TestCase):
    def test_01_bmp24_odd_width_and_png_roundtrip(self) -> None:
        # 5x3 odd width exercises 4-byte BMP row padding (15 -> 16 bytes/row)
        pixels = bytearray()
        for y in range(3):
            for x in range(5):
                pixels.extend([(x * 40) & 0xFF, (y * 80) & 0xFF, ((x + y) * 30) & 0xFF])
        src = sc.RgbImage(width=5, height=3, rgb=bytes(pixels))

        with tempfile.TemporaryDirectory() as tmp:
            bmp_p = Path(tmp) / "odd.bmp"
            png_p = Path(tmp) / "odd.png"
            sc.write_bmp24_rgb(src, bmp_p)
            loaded = sc.convert_bmp_to_png(bmp_p, png_p)
            self.assertEqual(loaded, src)

            w, h, decoded_rgb = decode_png_rgb_for_test(png_p.read_bytes())
            self.assertEqual((w, h), (5, 3))
            self.assertEqual(decoded_rgb, src.rgb)

    def test_02_side_by_side_4x3_vs_16x9_comparison(self) -> None:
        left_43 = make_solid_image(40, 30, (20, 40, 200))
        right_169 = make_solid_image(80, 45, (200, 180, 20))
        comp = sc.compose_side_by_side(left_43, right_169, divider_px=4, divider_rgb=(255, 0, 0))

        # Height scales to 45 -> left_43 becomes 60x45, right_169 stays 80x45, divider 4px -> 144x45
        self.assertEqual((comp.width, comp.height), (144, 45))
        self.assertEqual(comp.get_pixel(5, 5), (20, 40, 200))
        self.assertEqual(comp.get_pixel(61, 10), (255, 0, 0))
        self.assertEqual(comp.get_pixel(70, 20), (200, 180, 20))

        png_bytes = sc.encode_png_rgb(comp)
        w, h, decoded = decode_png_rgb_for_test(png_bytes)
        self.assertEqual((w, h), (144, 45))
        self.assertEqual(decoded, comp.rgb)

    def test_03_multi_slot_grid_composer(self) -> None:
        slots = [
            make_solid_image(16, 12, (255, 0, 0)),
            make_solid_image(16, 12, (0, 255, 0)),
            make_solid_image(16, 12, (0, 0, 255)),
            make_solid_image(16, 12, (255, 255, 0)),
        ]
        grid = sc.compose_grid(slots, cols=2, pad_px=4, bg_rgb=(10, 10, 10))
        self.assertEqual((grid.width, grid.height), (2 * 16 + 3 * 4, 2 * 12 + 3 * 4))
        self.assertEqual(grid.get_pixel(0, 0), (10, 10, 10))
        self.assertEqual(grid.get_pixel(6, 6), (255, 0, 0))
        self.assertEqual(grid.get_pixel(26, 6), (0, 255, 0))
        self.assertEqual(grid.get_pixel(6, 22), (0, 0, 255))
        self.assertEqual(grid.get_pixel(26, 22), (255, 255, 0))

    def test_04_manifest_status_updater(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            mpath = Path(tmp) / "MANIFEST.md"
            mpath.write_text(
                "| `SC-M1-02` | `Boot-Title` | `Planned` | `--mcp-stdio` | `media/showcase/m1_xfb_boot_smoke.png` | `640x480` | smoke |\n"
                "| `SC-M2-01` | `Boot-Title` | `Verified` | `--mcp-stdio` | `media/showcase/m2_title_screen.png` | `1708x960` | title |\n",
                encoding="utf-8",
            )
            changed = sc.update_manifest_statuses(mpath, {"media/showcase/m1_xfb_boot_smoke.png"})
            self.assertEqual(changed, 1)
            updated = mpath.read_text(encoding="utf-8")
            self.assertIn("| `SC-M1-02` | `Boot-Title` | `Captured` |", updated)
            self.assertIn("| `SC-M2-01` | `Boot-Title` | `Verified` |", updated)

    def test_05_invalid_bmp_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            bad = Path(tmp) / "bad.bmp"
            bad.write_bytes(b"NOT_A_BMP")
            with self.assertRaises(ValueError):
                sc.read_bmp_rgb(bad)


if __name__ == "__main__":
    unittest.main()

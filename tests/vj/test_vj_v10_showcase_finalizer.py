#!/usr/bin/env python3
from __future__ import annotations

import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
if str(ROOT / "tools") not in sys.path:
    sys.path.insert(0, str(ROOT / "tools"))

import vj_v10_showcase_finalizer as fin


class TestVjV10ShowcaseFinalizer(unittest.TestCase):
    def _make_solid_png(self, path: Path, w: int, h: int, rgb_tuple: tuple[int, int, int]) -> None:
        buf = bytes(rgb_tuple) * (w * h)
        fin.vj_v10_write_png(path, fin.VjV10PngImage(w, h, buf))

    def test_png_roundtrip_and_side_by_side_stitch_with_divider(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            p_left = Path(tmp) / "vk.png"
            p_right = Path(tmp) / "d3d11.png"
            p_out = Path(tmp) / "stitched.png"
            self._make_solid_png(p_left, 64, 36, (180, 40, 40))
            self._make_solid_png(p_right, 84, 36, (40, 120, 200))

            res = fin.vj_v10_stitch_side_by_side(p_left, p_right, p_out)
            self.assertEqual(res["width"], 64 + fin.VJV10_DIVIDER_WIDTH + 84)
            self.assertEqual(res["height"], 36)
            img = fin.vj_v10_read_png(p_out)
            self.assertEqual(img.width, res["width"])
            self.assertEqual(img.height, 36)
            # Check gold divider pixel in center of divider
            div_x = 64 + fin.VJV10_DIVIDER_WIDTH // 2
            off = (18 * img.width + div_x) * 3
            self.assertEqual((img.rgb[off], img.rgb[off + 1], img.rgb[off + 2]), (255, 215, 0))

    def test_rejects_black_input_image(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            p_black = Path(tmp) / "black.png"
            p_good = Path(tmp) / "good.png"
            p_out = Path(tmp) / "out.png"
            self._make_solid_png(p_black, 32, 18, (0, 0, 0))
            self._make_solid_png(p_good, 32, 18, (120, 120, 120))
            with self.assertRaises(ValueError):
                fin.vj_v10_stitch_side_by_side(p_black, p_good, p_out)

    def test_manifest_audit_reports_captured_and_missing(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            self._make_solid_png(root / "shot_a.png", 16, 9, (100, 150, 200))
            manifest = root / "MANIFEST.md"
            manifest.write_text("- `shot_a.png`\n- `shot_b.png`\n", encoding="utf-8")
            audit = fin.vj_v10_audit_showcase_manifest(manifest, root)
            self.assertTrue(audit["manifest_exists"])
            self.assertEqual(audit["captured_entries"], ["shot_a.png"])
            self.assertEqual(audit["missing_entries"], ["shot_b.png"])
            self.assertFalse(audit["all_captured"])

    def test_cli_mock_self_test(self) -> None:
        self.assertEqual(fin.main(["--mock-self-test"]), 0)


if __name__ == "__main__":
    unittest.main()

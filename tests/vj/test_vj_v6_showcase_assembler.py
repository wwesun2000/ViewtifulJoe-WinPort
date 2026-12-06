import pathlib
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET

TOOLS_DIR = pathlib.Path(__file__).resolve().parents[2] / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import vj_v6_showcase_assembler as asm


class TestVjV6ShowcaseAssembler(unittest.TestCase):
    def test_png_encode_decode_and_split_stitch_roundtrip(self):
        with tempfile.TemporaryDirectory() as td:
            d = pathlib.Path(td)
            w, h = 20, 10
            left_px = bytes([230, 33, 23] * (w * h))
            right_px = bytes([76, 232, 255, 255] * (w * h))

            left_p = d / "left.png"
            right_p = d / "right.png"
            out_p = d / "split.png"
            left_p.write_bytes(asm.encode_png(w, h, 3, left_px))
            right_p.write_bytes(asm.encode_png(w, h, 4, right_px))

            res = asm.stitch_split_png(left_p, right_p, out_p, divider_width=4)
            self.assertEqual(res["width"], w)
            self.assertEqual(res["height"], h)

            ow, oh, obpp, opix = asm.decode_png(out_p.read_bytes())
            self.assertEqual((ow, oh, obpp), (w, h, 4))
            self.assertEqual(tuple(opix[0:4]), (230, 33, 23, 255))
            div_idx = 10 * 4
            self.assertEqual(tuple(opix[div_idx:div_idx + 4]), (255, 210, 30, 255))
            right_idx = 19 * 4
            self.assertEqual(tuple(opix[right_idx:right_idx + 4]), (76, 232, 255, 255))

    def test_manifest_parser(self):
        with tempfile.TemporaryDirectory() as td:
            d = pathlib.Path(td)
            (d / "shot_01.png").write_bytes(asm.encode_png(4, 4, 3, bytes([0] * 48)))
            manifest = d / "MANIFEST.md"
            manifest.write_text(
                "# Showcase Manifest\n"
                "- [x] Captured `shot_01.png` - Stage 1 16:9\n"
                "- [ ] Pending `shot_02.png` - Boss Slow Mode\n",
                encoding="utf-8",
            )
            rep = asm.parse_showcase_manifest(manifest)
            self.assertTrue(rep["valid"])
            self.assertEqual(rep["captured_count"], 1)
            self.assertEqual(rep["pending_count"], 1)
            self.assertEqual(rep["missing_captured_files"], [])

    def test_svg_generation_is_valid_xml(self):
        with tempfile.TemporaryDirectory() as td:
            svg_p = pathlib.Path(td) / "arch.svg"
            rc = asm.main(["--emit-svg", str(svg_p)])
            self.assertEqual(rc, 0)
            self.assertTrue(svg_p.exists())
            root = ET.fromstring(svg_p.read_text(encoding="utf-8"))
            self.assertTrue(root.tag.endswith("svg"))


if __name__ == "__main__":
    unittest.main()

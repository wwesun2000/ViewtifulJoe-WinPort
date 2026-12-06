#!/usr/bin/env python3
"""Unit tests for VjV14 Vulkan M5 Showcase Assembler & MANIFEST Verifier."""
from __future__ import annotations

import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from tools.vj_v14_vulkan_m5_showcase_assembler import (  # noqa: E402
    VjV14RgbImage,
    _make_test_rgb,
    _write_test_bmp24,
    vj_v14_compose_contact_sheet,
    vj_v14_read_image,
    vj_v14_read_png,
    vj_v14_run_mock_self_test,
    vj_v14_verify_manifest,
    vj_v14_write_png,
)


class TestVjV14VulkanM5ShowcaseAssembler(unittest.TestCase):
    def test_png_and_bmp_read_and_compose_2x2_and_strip(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            tdir = Path(tmp)
            p1 = tdir / "a.png"
            p2 = tdir / "b.bmp"
            vj_v14_write_png(p1, VjV14RgbImage(64, 36, _make_test_rgb(64, 36, (40, 80, 120))))
            _write_test_bmp24(p2, 84, 36, _make_test_rgb(84, 36, (120, 60, 40)))

            i1 = vj_v14_read_image(p1, label="16:9 VK")
            i2 = vj_v14_read_image(p2, label="21:9 VK")

            sheet_2x2 = vj_v14_compose_contact_sheet([i1, i2, i1, i2], layout="2x2", cell_width=120, cell_height=68)
            sheet_strip = vj_v14_compose_contact_sheet([i1, i2], layout="strip", cell_width=120, cell_height=68)

            out_2x2 = tdir / "sheet_2x2.png"
            out_strip = tdir / "sheet_strip.png"
            vj_v14_write_png(out_2x2, sheet_2x2)
            vj_v14_write_png(out_strip, sheet_strip)

            dec_2x2 = vj_v14_read_png(out_2x2)
            dec_strip = vj_v14_read_png(out_strip)
            self.assertEqual((dec_2x2.width, dec_2x2.height), (sheet_2x2.width, sheet_2x2.height))
            self.assertEqual((dec_strip.width, dec_strip.height), (sheet_strip.width, sheet_strip.height))
            self.assertGreater(dec_2x2.non_black_ratio, 0.5)

    def test_truncated_png_is_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "test.png"
            vj_v14_write_png(path, VjV14RgbImage(1, 1, b"\x08\x20\x40"))
            path.write_bytes(path.read_bytes()[:-4])
            with self.assertRaisesRegex(ValueError, "PNG"):
                vj_v14_read_png(path)

    def test_manifest_verifier_rejects_d3d11_only_m5_and_copyrighted_ext(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            repo = Path(tmp)
            img = repo / "media" / "showcase" / "ok.png"
            vj_v14_write_png(img, VjV14RgbImage(32, 18, _make_test_rgb(32, 18, (80, 90, 100))))
            bad_iso = repo / "media" / "showcase" / "bad.iso"
            bad_iso.write_bytes(b"not-an-iso")

            manifest = repo / "media" / "showcase" / "MANIFEST.md"
            manifest.write_text(
                "\n".join(
                    [
                        "### Milestone 1 — Boot",
                        "| `SC-M1-01` | `Boot-Title` | `Verified` | `mcp` | `media/showcase/ok.png` | `640x480 / Vulkan 1.3` | ok |",
                        "### Milestone 5 — Finale",
                        "| `SC-M5-01` | `VFX-Gameplay` | `Verified` | `mcp` | `media/showcase/bad.iso` | `2560x1080 / D3D11` | d3d11 only |",
                        "| `SC-M5-02` | `VFX-Gameplay` | `Verified` | `mcp` | `media/showcase/missing.png` | `2560x1080 / D3D11` | missing |",
                    ]
                )
                + "\n",
                encoding="utf-8",
            )
            res = vj_v14_verify_manifest(manifest, repo_root=repo)
            self.assertFalse(res["passed"])
            self.assertEqual(res["m5_vulkan_verified_ids"], [])
            self.assertEqual(len(res["missing_files"]), 1)
            self.assertEqual(len(res["copyrighted_violations"]), 1)

    def test_missing_or_outside_assets_do_not_count_as_verified(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            repo = Path(tmp) / "repo"
            repo.mkdir()
            manifest = repo / "MANIFEST.md"
            manifest.write_text(
                "| SC-M5-01 | VFX | Verified | MCP | media/showcase/raw/lost.png | Vulkan 1.3 | Missing |\n"
                "| SC-M5-02 | VFX | Verified | MCP | ../outside.png | Vulkan 1.3 | Outside |\n"
                "| SC-M5-03 | VFX | Verified | MCP | Vulkan 1.3 | No linked asset |\n",
                encoding="utf-8",
            )
            result = vj_v14_verify_manifest(manifest, repo, ignore_missing_raw=True)
            self.assertEqual(result["m5_vulkan_verified_ids"], [])
            self.assertEqual(result["milestone_verified_counts"]["M5"], 0)
            self.assertEqual([asset["id"] for asset in result["invalid_asset_paths"]], ["SC-M5-02"])
            self.assertEqual([asset["id"] for asset in result["missing_files"]], ["SC-M5-03"])

    def test_mock_self_test_passes_and_emits_reports(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            out_dir = Path(tmp) / "m5_out"
            rep = vj_v14_run_mock_self_test(out_dir=out_dir)
            self.assertEqual(rep["verdict"], "PASS")
            self.assertEqual(rep["evidence_source"], "mock_self_test")
            self.assertTrue(Path(rep["contact_sheet"]["output_png"]).is_file())
            self.assertTrue((out_dir / "v14_m5_showcase_report.json").is_file())
            self.assertTrue((out_dir / "v14_m5_showcase_report.md").is_file())
            self.assertIn("SC-M5-02", rep["manifest_verification"]["m5_vulkan_verified_ids"])


if __name__ == "__main__":
    unittest.main()

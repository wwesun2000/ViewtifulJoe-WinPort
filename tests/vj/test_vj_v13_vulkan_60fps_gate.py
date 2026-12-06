#!/usr/bin/env python3
"""Unit tests for VjV13 Vulkan 1.3 Primary-Backend 60 FPS & Anti-Garble Gate (DEC-051)."""
from __future__ import annotations

import json
import sys
import tempfile
import unittest
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parents[2] / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import vj_v13_vulkan_60fps_gate as gate


def _solid_garbled_rgb(width: int, height: int) -> bytes:
    """Create a bright uniform buffer where every 8x8 tile is identical (garble/stuck-tile)."""
    return bytes([120, 180, 200] * (width * height))


def _unique_rgb(width: int, height: int, lit_rows: int | None = None) -> bytes:
    rows = height if lit_rows is None else lit_rows
    buf = bytearray(width * height * 3)
    for y in range(rows):
        for x in range(width):
            off = (y * width + x) * 3
            buf[off] = (20 + x * 7 + y * 5) & 0xFF
            buf[off + 1] = (40 + x * 3 + y * 11) & 0xFF
            buf[off + 2] = (80 + x * 13 + y * 2) & 0xFF
    return bytes(buf)


class TestVjV13Vulkan60FpsGate(unittest.TestCase):
    def test_dec051_pass_with_windows_fifo_jitter_and_frozen_d3d11_occlusion(self) -> None:
        # 16.93 ms is > strict_ntsc_p50_ms (16.80) but <= release target_p50_ms (17.05)
        report = gate.vj_v13_evaluate_vulkan_gate(
            phase_frame_times_ms={
                "boot_and_progscan": [16.72] * 30,
                "post_progscan_steady": [16.93] * 30,
            },
            overlay_text_count=0,
            inplace_font_glyphs=28,
            progscan_visual={"non_black_ratio": 0.012, "repeated_tile_ratio": 0.10, "visual_ok": True},
            steady_visual={"non_black_ratio": 0.62, "repeated_tile_ratio": 0.12, "visual_ok": True},
            d3d11_diag={"dxgi_occluded": True},
            windowed=True,
        )
        self.assertEqual(report["verdict"], "PASS")
        self.assertEqual(report["d3d11"], {"status": "FROZEN_BY_DEC051", "blocking": False})
        self.assertEqual(report["vulkan"]["phases"]["post_progscan_steady"]["strict_ntsc_p50_ms"], 16.80)
        self.assertFalse(report["vulkan"]["phases"]["post_progscan_steady"]["strict_ntsc_p50_advisory_met"])
        self.assertTrue(report["vulkan"]["phases"]["post_progscan_steady"]["passed"])
        self.assertTrue(any("FROZEN_BY_DEC051" in w for w in report["warnings"]))

    def test_real_sub_58fps_stall_fails_gate(self) -> None:
        report = gate.vj_v13_evaluate_vulkan_gate(
            phase_frame_times_ms={
                "boot_and_progscan": [16.70] * 30,
                "post_progscan_steady": [17.45] * 30,
            },
            overlay_text_count=0,
            inplace_font_glyphs=24,
            progscan_visual={"non_black_ratio": 0.02, "repeated_tile_ratio": 0.05, "visual_ok": True},
            steady_visual={"non_black_ratio": 0.55, "repeated_tile_ratio": 0.15, "visual_ok": True},
        )
        self.assertEqual(report["verdict"], "FAIL")
        self.assertFalse(report["vulkan"]["phases"]["post_progscan_steady"]["passed"])

    def test_inplace_localization_and_anti_garble_checks(self) -> None:
        # Non-zero overlay text or zero inplace glyphs must fail
        r_overlay = gate.vj_v13_evaluate_vulkan_gate(
            phase_frame_times_ms={"boot_and_progscan": [16.68] * 10, "post_progscan_steady": [16.68] * 10},
            overlay_text_count=1,
            inplace_font_glyphs=10,
            progscan_visual={"non_black_ratio": 0.02, "repeated_tile_ratio": 0.05, "visual_ok": True},
            steady_visual={"non_black_ratio": 0.55, "repeated_tile_ratio": 0.15, "visual_ok": True},
        )
        self.assertEqual(r_overlay["verdict"], "FAIL")

        r_glyphs = gate.vj_v13_evaluate_vulkan_gate(
            phase_frame_times_ms={"boot_and_progscan": [16.68] * 10, "post_progscan_steady": [16.68] * 10},
            overlay_text_count=0,
            inplace_font_glyphs=0,
            progscan_visual={"non_black_ratio": 0.02, "repeated_tile_ratio": 0.05, "visual_ok": True},
            steady_visual={"non_black_ratio": 0.55, "repeated_tile_ratio": 0.15, "visual_ok": True},
        )
        self.assertEqual(r_glyphs["verdict"], "FAIL")

        # Anti-garble repeated-tile detection on uniform solid buffer
        garbled = gate.vj_v13_analyze_rgb_integrity(64, 48, _solid_garbled_rgb(64, 48))
        self.assertFalse(garbled["visual_ok"])
        self.assertGreater(garbled["repeated_tile_ratio"], gate.VJV13_MAX_REPEATED_TILE_RATIO)

        clean = gate.vj_v13_analyze_rgb_integrity(64, 48, _unique_rgb(64, 48))
        self.assertTrue(clean["visual_ok"])
        self.assertLessEqual(clean["repeated_tile_ratio"], gate.VJV13_MAX_REPEATED_TILE_RATIO)

    def test_invalid_samples_and_missing_phase_rejected(self) -> None:
        r_nan = gate.vj_v13_evaluate_vulkan_gate(
            phase_frame_times_ms={"boot_and_progscan": [16.68, float("nan")], "post_progscan_steady": [16.68] * 5},
            overlay_text_count=0,
            inplace_font_glyphs=12,
            progscan_visual={"non_black_ratio": 0.05, "repeated_tile_ratio": 0.1, "visual_ok": True},
            steady_visual={"non_black_ratio": 0.45, "repeated_tile_ratio": 0.1, "visual_ok": True},
        )
        self.assertEqual(r_nan["verdict"], "FAIL")

        r_missing = gate.vj_v13_evaluate_vulkan_gate(
            phase_frame_times_ms={"boot_and_progscan": [16.68] * 5},
            overlay_text_count=0,
            inplace_font_glyphs=12,
            progscan_visual={"non_black_ratio": 0.05, "repeated_tile_ratio": 0.1, "visual_ok": True},
            steady_visual={"non_black_ratio": 0.45, "repeated_tile_ratio": 0.1, "visual_ok": True},
        )
        self.assertEqual(r_missing["verdict"], "FAIL")

        self.assertFalse(gate.vj_v13_skip_fadein_black_frames([{"non_black_ratio": 0.8}])["visual_ok"])
        r_headless = gate.vj_v13_evaluate_vulkan_gate(
            phase_frame_times_ms={phase: [16.68] * 30 for phase in gate.VJV13_REQUIRED_PHASES},
            overlay_text_count=0,
            inplace_font_glyphs=12,
            progscan_visual={"non_black_ratio": 0.05, "repeated_tile_ratio": 0.1},
            steady_visual={"non_black_ratio": 0.45, "repeated_tile_ratio": 0.1},
            windowed=False,
        )
        self.assertEqual(r_headless["verdict"], "FAIL")

    def test_mock_self_test_cli_and_report_files(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            out_dir = Path(tmp) / "out"
            rc = gate.main(["--mock-self-test", "--out-dir", str(out_dir)])
            self.assertEqual(rc, 0)
            json_path = out_dir / "v13_vulkan_60fps_report.json"
            md_path = out_dir / "v13_vulkan_60fps_report.md"
            self.assertTrue(json_path.is_file())
            self.assertTrue(md_path.is_file())
            data = json.loads(json_path.read_text(encoding="utf-8"))
            self.assertEqual(data["verdict"], "PASS")
            self.assertEqual(data["d3d11"], {"status": "FROZEN_BY_DEC051", "blocking": False})
            self.assertIn("FROZEN_BY_DEC051", md_path.read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()

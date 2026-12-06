#!/usr/bin/env python3
"""Unit tests for VjV13 Vulkan 1.3 Stage 1 x03, V-Watch VFX & AX Soft-Limiter Driver (DEC-051)."""
from __future__ import annotations

import json
import struct
import sys
import tempfile
import unittest
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parents[2] / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import vj_v13_vulkan_vwatch_driver as drv


class TestVjV13VulkanVWatchDriver(unittest.TestCase):
    def test_mock_self_test_passes_all_6_pillars_vulkan_only_default(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            out_dir = Path(tmp) / "qa"
            rc = drv.main(["--mock-self-test", "--out-dir", str(out_dir)])
            self.assertEqual(rc, 0)
            report = json.loads((out_dir / "v13_vulkan_vwatch_report.json").read_text(encoding="utf-8"))
            self.assertEqual(report["verdict"], "PASS")
            self.assertEqual(report["total_matrix_runs"], 2)  # vulkan 16:9 and 21:9 only
            self.assertEqual(report["d3d11"]["status"], "FROZEN_BY_DEC051")
            self.assertFalse(report["d3d11"]["blocking"])
            for pillar in drv.VJV13_SIX_PILLARS:
                self.assertEqual(report["merged_pillars"][pillar], "PASS")
            for run in report["runs"]:
                self.assertGreater(run["combat_telemetry"]["combat_frame_delta"], 256)
                self.assertTrue(run["vfx_telemetry"]["slow_seen"])
                self.assertTrue(run["vfx_telemetry"]["mach_seen"])
                self.assertTrue(run["vfx_telemetry"]["zoom_seen"])
                for p in run["captured_pngs"]:
                    self.assertTrue(Path(p).is_file())
                    self.assertEqual(Path(p).read_bytes()[:8], b"\x89PNG\r\n\x1a\n")

    def test_audio_soft_limiter_passes_clean_and_fails_real_clipping(self) -> None:
        clean = drv.vj_v13_evaluate_audio_soft_limiter(
            {"ax_nonzero_samples": 12000, "clipped_samples": 0, "peak_abs": 0.96, "soft_limiter_verified": True}
        )
        self.assertTrue(clean["passed"])

        clipped = drv.vj_v13_evaluate_audio_soft_limiter(
            {"ax_nonzero_samples": 12000, "clipped_samples": 3, "peak_abs": 1.05, "soft_limiter_verified": True}
        )
        self.assertFalse(clipped["passed"])

        silent = drv.vj_v13_evaluate_audio_soft_limiter(
            {"ax_nonzero_samples": 0, "clipped_samples": 0, "peak_abs": 0.0, "soft_limiter_verified": True}
        )
        self.assertFalse(silent["passed"])

        unverified = drv.vj_v13_evaluate_audio_soft_limiter(
            {"ax_nonzero_samples": 4096, "clipped_samples": 0, "peak_abs": 0.85, "soft_limiter_verified": False}
        )
        self.assertFalse(unverified["passed"])

    def test_include_frozen_d3d11_flag_is_non_blocking(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            out_dir = Path(tmp) / "qa_both"
            report = drv.vj_v13_run_mock_self_test(out_dir, include_frozen_d3d11=True)
            self.assertEqual(report["verdict"], "PASS")
            self.assertEqual(report["total_matrix_runs"], 4)
            self.assertEqual(report["blocking_matrix_runs"], 2)
            self.assertTrue(report["d3d11"]["included_as_advisory"])

            partial = drv.vj_v13_merge_matrix_runs([report["runs"][0]])
            self.assertEqual(partial["verdict"], "FAIL")

            # Verify a failed D3D11 run does not fail the DEC-051 Vulkan verdict
            vk_run = report["runs"][0]
            bad_d3d11 = dict(report["runs"][2])
            bad_d3d11["pillars"] = dict(bad_d3d11["pillars"])
            bad_d3d11["pillars"]["audio_soft_limiter_and_zero_crash_soak"] = False
            merged = drv.vj_v13_merge_matrix_runs([vk_run, report["runs"][1], bad_d3d11], include_frozen_d3d11=True)
            self.assertEqual(merged["verdict"], "PASS")
            self.assertTrue(any("FROZEN_BY_DEC051" in w for w in merged["warnings"]))

    def test_bmp_to_png_roundtrip_and_malformed_rejection(self) -> None:
        rgb = drv._make_smooth_scene_rgb(32, 24, 3)
        bmp = drv._encode_bmp24(32, 24, rgb)
        w, h, dec_rgb = drv.vj_v13_decode_bmp_rgb(bmp)
        self.assertEqual((w, h), (32, 24))
        self.assertEqual(dec_rgb, rgb)

        png = drv.vj_v13_encode_rgb_png(32, 24, rgb)
        pw, ph, png_rgb = drv.vj_v13_decode_png_rgb(png)
        self.assertEqual((pw, ph), (32, 24))
        self.assertEqual(png_rgb, rgb)

        padded_rgb = bytes(range(18))
        padded = bytearray(drv._encode_bmp24(3, 2, padded_rgb))
        struct.pack_into("<i", padded, 22, -2)
        padded[54:] = padded[66:78] + padded[54:66]
        self.assertEqual(drv.vj_v13_decode_bmp_rgb(bytes(padded)), (3, 2, padded_rgb))
        invalid_masks = bytearray(drv._encode_bmp24(1, 1, b"\x12\x34\x56"))
        struct.pack_into("<H", invalid_masks, 28, 32)
        struct.pack_into("<I", invalid_masks, 30, 3)
        with self.assertRaises(ValueError):
            drv.vj_v13_decode_bmp_rgb(bytes(invalid_masks))
        bad_crc = bytearray(png)
        bad_crc[-1] ^= 1
        with self.assertRaises(ValueError):
            drv.vj_v13_decode_png_rgb(bytes(bad_crc))
        with self.assertRaises(ValueError):
            drv.vj_v13_decode_bmp_rgb(b"NOT_A_BMP")
        with self.assertRaises(ValueError):
            drv.vj_v13_decode_png_rgb(b"NOT_A_PNG")


if __name__ == "__main__":
    unittest.main()

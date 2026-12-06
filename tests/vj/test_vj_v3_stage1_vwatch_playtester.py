#!/usr/bin/env python3
"""Unit tests for tools/vj_v3_stage1_vwatch_playtester.py (stdlib unittest)."""
from __future__ import annotations

import struct
import sys
import tempfile
import unittest
import zlib
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
TOOLS_DIR = REPO_ROOT / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import vj_v3_stage1_vwatch_playtester as pt  # noqa: E402


class TestVjV3Stage1VwatchPlaytester(unittest.TestCase):
    def test_bmp24_roundtrip_and_png_encoding(self) -> None:
        w, h = 64, 36
        rgb = pt.vj_v3_generate_synthetic_rgb(w, h, "16:9", inject_43_seam=False)
        with tempfile.TemporaryDirectory(prefix="vj_v3_img_") as tmp:
            bmp_path = Path(tmp) / "sample.bmp"
            png_path = Path(tmp) / "sample.png"
            pt.vj_v3_write_bmp24(w, h, rgb, bmp_path)
            dw, dh, decoded = pt.vj_v3_decode_bmp24(bmp_path)
            self.assertEqual((dw, dh), (w, h))
            self.assertEqual(decoded, rgb)

            png_bytes = pt.vj_v3_encode_png_rgb(w, h, decoded, png_path)
            self.assertTrue(png_bytes.startswith(b"\x89PNG\r\n\x1a\n"))
            self.assertTrue(png_path.exists())
            # Verify IHDR width/height and zlib decompression of IDAT
            ihdr_w, ihdr_h = struct.unpack_from(">II", png_bytes, 16)
            self.assertEqual((ihdr_w, ihdr_h), (w, h))
            idat_len = struct.unpack_from(">I", png_bytes, 33)[0]
            self.assertEqual(png_bytes[37:41], b"IDAT")
            raw_scanlines = zlib.decompress(png_bytes[41 : 41 + idat_len])
            self.assertEqual(len(raw_scanlines), h * (1 + w * 3))

    def test_pillar_seam_detector_16x9_and_21x9(self) -> None:
        for aspect, w, h in (("16:9", 320, 180), ("21:9", 384, 164)):
            clean_rgb = pt.vj_v3_generate_synthetic_rgb(w, h, aspect, inject_43_seam=False)
            clean_m = pt.vj_v3_detect_pillar_seam(w, h, clean_rgb, aspect)
            self.assertFalse(clean_m.seam_detected, f"Clean {aspect} frame triggered false seam: {clean_m}")

            seam_rgb = pt.vj_v3_generate_synthetic_rgb(w, h, aspect, inject_43_seam=True)
            seam_m = pt.vj_v3_detect_pillar_seam(w, h, seam_rgb, aspect)
            self.assertTrue(seam_m.seam_detected, f"Injected {aspect} 4:3 seam was missed: {seam_m}")
            self.assertGreater(seam_m.inside_variance, seam_m.outside_variance)

    def test_dual_backend_parity_mae_and_psnr(self) -> None:
        w, h = 160, 90
        vk_rgb = pt.vj_v3_generate_synthetic_rgb(w, h, "16:9", backend_bias=0)
        dx_close = pt.vj_v3_generate_synthetic_rgb(w, h, "16:9", backend_bias=1)
        dx_far = pt.vj_v3_generate_synthetic_rgb(w, h, "16:9", backend_bias=40)

        p_exact = pt.vj_v3_compare_backend_images(w, h, vk_rgb, w, h, vk_rgb)
        self.assertTrue(p_exact.parity_passed)
        self.assertEqual(p_exact.mae, 0.0)
        self.assertEqual(p_exact.psnr_db, 99.99)

        p_close = pt.vj_v3_compare_backend_images(w, h, vk_rgb, w, h, dx_close)
        self.assertTrue(p_close.parity_passed)
        self.assertLessEqual(p_close.mae, 1.5)

        p_far = pt.vj_v3_compare_backend_images(w, h, vk_rgb, w, h, dx_far)
        self.assertFalse(p_far.parity_passed)
        self.assertGreater(p_far.mae, 10.0)

    def test_state_machine_to_vwatch_and_shadow_readonly(self) -> None:
        client = pt.VjV3MockMcpClient(backend="vulkan", aspect="16:9", inject_43_seam=False)
        with tempfile.TemporaryDirectory(prefix="vj_v3_fsm_") as tmp:
            runner = pt.VjV3Stage1VwatchPlaytester(
                client, pt.VjV3PlaytestConfig(backend="vulkan", aspect="16:9")
            )
            res = runner.run_to_vwatch_and_capture(None, Path(tmp))
            self.assertTrue(res["vwatch_detected"])
            self.assertTrue(res["ortho_bounds_ok"])
            self.assertFalse(res["any_seam_detected"])
            self.assertEqual(client.write_attempts, 0)
            # Verify distinct VFX bitmasks observed for Slow (L), Mach (R), Zoom (Z)
            probes = res["vfx_probes"]
            self.assertNotEqual(probes["vfx_slow_L"]["vfx_bitmask"], probes["forest_base"]["vfx_bitmask"])
            self.assertNotEqual(probes["vfx_mach_R"]["vfx_bitmask"], probes["vfx_slow_L"]["vfx_bitmask"])
            self.assertNotEqual(probes["vfx_zoom_Z"]["vfx_bitmask"], probes["vfx_mach_R"]["vfx_bitmask"])

    def test_cli_mock_self_test_exit_zero(self) -> None:
        with tempfile.TemporaryDirectory(prefix="vj_v3_cli_") as tmp:
            rc = pt.main(["--mock-self-test", "--out-dir", tmp])
            self.assertEqual(rc, 0)
            self.assertTrue((Path(tmp) / "vj_v3_playtester_mock_report.json").exists())


if __name__ == "__main__":
    unittest.main()

#!/usr/bin/env python3
"""Unit tests for tools/vj_v12_vwatch_unlock_driver.py (pure stdlib, offline)."""
from __future__ import annotations

import json
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TOOLS_DIR = ROOT / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import vj_v12_vwatch_unlock_driver as drv  # noqa: E402


class TestVjV12VWatchUnlockDriver(unittest.TestCase):
    def test_mock_self_test_cli_returns_zero_and_overall_ok(self) -> None:
        proc = subprocess.run(
            [sys.executable, str(TOOLS_DIR / "vj_v12_vwatch_unlock_driver.py"), "--mock-self-test"],
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertEqual(proc.returncode, 0, msg=proc.stderr)
        payload = json.loads(proc.stdout)
        self.assertTrue(payload["overall_ok"])
        self.assertEqual(len(payload["runs"]), 4)
        for pillar in drv.VJV12_SIX_PILLARS:
            self.assertTrue(payload["merged_pillars"][pillar]["passed"])

    def test_report_files_and_bmp_to_png_conversion(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            out_dir = Path(tmp) / "qa"
            rc, report = drv.vj_v12_run_mock_self_test(out_dir=out_dir)
            self.assertEqual(rc, 0)
            self.assertTrue(report["overall_ok"])
            self.assertTrue((out_dir / "v12_vwatch_report.json").is_file())
            self.assertTrue((out_dir / "v12_vwatch_report.md").is_file())
            # Verify BMP24 -> PNG auto-conversion produced valid PNGs
            slow_png = out_dir / "screenshots" / "vulkan_16x9" / "03_vfx_slow.png"
            self.assertTrue(slow_png.is_file())
            self.assertEqual(slow_png.read_bytes()[:8], b"\x89PNG\r\n\x1a\n")

    def test_rejects_legacy_nonzero_overlay_text_count(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            cfg = drv.VjV12DriverConfig(out_dir=Path(tmp), evidence_source="test")
            client = drv._VjV12MockMcpClient(overlay_text_count=3)
            run = drv.vj_v12_run_single_backend(client, backend="vulkan", aspect="16:9", config=cfg)
            self.assertFalse(run["pillars"]["boot_and_progressive_scan_l10n"]["passed"])
            self.assertFalse(run["overall_ok"])

    def test_rejects_black_progscan_frame(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            cfg = drv.VjV12DriverConfig(out_dir=Path(tmp), evidence_source="test")
            client = drv._VjV12MockMcpClient(force_black_progscan=True)
            run = drv.vj_v12_run_single_backend(client, backend="d3d11", aspect="21:9", config=cfg)
            self.assertFalse(run["pillars"]["boot_and_progressive_scan_l10n"]["passed"])

    def test_honestly_fails_when_vwatch_vfx_missing(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            cfg = drv.VjV12DriverConfig(out_dir=Path(tmp), evidence_source="test")
            client = drv._VjV12MockMcpClient(allow_vwatch_vfx=False)
            run = drv.vj_v12_run_single_backend(client, backend="vulkan", aspect="16:9", config=cfg)
            self.assertFalse(run["pillars"]["vwatch_transformation_and_vfx"]["passed"])

    def test_honestly_fails_when_combat_mask_missing(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            cfg = drv.VjV12DriverConfig(out_dir=Path(tmp), evidence_source="test")
            client = drv._VjV12MockMcpClient(allow_combat_mask=False)
            run = drv.vj_v12_run_single_backend(client, backend="d3d11", aspect="16:9", config=cfg)
            self.assertFalse(run["pillars"]["live_forest_combat_and_x03_arena"]["passed"])

    def test_repeated_tile_corruption_detected(self) -> None:
        # Construct uniform repeating 8x8 bright block frame
        w, h = 64, 48
        rgb = bytes([180, 120, 60] * (w * h))
        m = drv.vj_v12_analyze_rgb_metrics(w, h, rgb, aspect="16:9")
        self.assertGreater(m.repeated_tile_ratio, drv.VJV12_MAX_REPEATED_TILE_RATIO)
        self.assertFalse(m.visual_ok)

    def test_bmp_row_padding_top_down_and_invalid_pixel_offset(self) -> None:
        header = struct.pack("<2sIHHI", b"BM", 62, 0, 0, 54)
        dib = struct.pack("<IiiHHIIiiII", 40, 1, -2, 1, 24, 0, 8, 0, 0, 0, 0)
        bmp = header + dib + b"\x00\x00\xff\x22\xff\x00\x00\x33"
        self.assertEqual(drv.vj_v12_decode_bmp24(bmp), (1, 2, b"\xff\x00\x00\x00\x00\xff"))
        malformed = bytearray(bmp)
        struct.pack_into("<I", malformed, 10, 18)
        with self.assertRaises(ValueError):
            drv.vj_v12_decode_bmp24(malformed)


if __name__ == "__main__":
    unittest.main()

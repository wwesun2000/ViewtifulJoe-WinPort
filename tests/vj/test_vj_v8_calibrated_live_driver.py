#!/usr/bin/env python3
"""Unit tests for tools/vj_v8_calibrated_live_driver.py."""
from __future__ import annotations

import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

import vj_v8_calibrated_live_driver as drv


class TestVjV8CalibratedLiveDriver(unittest.TestCase):
    def test_mock_self_test_passes(self) -> None:
        res = drv.vj_v8_run_mock_self_test()
        self.assertTrue(res["mock_self_test_passed"])
        self.assertTrue(res["black_guard_rejected_correctly"])
        self.assertGreaterEqual(res["positive_min_non_black_ratio"], 0.05)

    def test_black_frame_strictly_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            p = Path(tmp) / "black.bmp"
            drv.vj_v8_write_synthetic_bmp(p, 64, 36, lambda x, y, w, h: (0, 0, 0))
            m = drv.vj_v8_analyze_bmp_frame(p)
            self.assertEqual(m.non_black_ratio, 0.0)
            self.assertTrue(m.black_frame_rejected)
            self.assertFalse(m.seam_free_ok)

    def test_seam_spike_rejected_on_non_black_frame(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            p = Path(tmp) / "seam.bmp"
            # Sharp 0 -> 255 jump at 12.5% column simulates pillarbox seam
            drv.vj_v8_write_synthetic_bmp(
                p,
                64,
                36,
                lambda x, y, w, h: (20, 20, 20) if x < int(w * 0.125) else (240, 240, 240),
            )
            m = drv.vj_v8_analyze_bmp_frame(p)
            self.assertFalse(m.black_frame_rejected)
            self.assertGreater(m.left_edge_delta, 48.0)
            self.assertFalse(m.seam_free_ok)

    def test_calibrated_session_21_9_d3d11_six_pillars(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            tmp_dir = Path(tmp)
            cfg = drv.VjV8CalibratedDriverConfig(
                port_exe=tmp_dir / "vj_port.exe",
                iso_path=tmp_dir / "disc.iso",
                out_dir=tmp_dir / "qa",
                backend="d3d11",
                aspect="21:9",
                source_tag="mock_self_test",
            )
            client = drv.VjV8MockMcpClient(aspect="21:9", force_black_frames=False)
            ev = drv.vj_v8_run_calibrated_session(client, drv.vj_v8_verify_handshake, cfg)
            self.assertTrue(ev["all_six_pillars_passed"])
            self.assertEqual(len(ev["pillars"]), 6)
            self.assertTrue(ev["seam_free_ok"])
            self.assertTrue((tmp_dir / "qa" / "v8_six_pillar_evidence.json").is_file())

    def test_cli_mock_self_test_exit_zero(self) -> None:
        rc = drv.main(["--mock-self-test"])
        self.assertEqual(rc, 0)


if __name__ == "__main__":
    unittest.main()

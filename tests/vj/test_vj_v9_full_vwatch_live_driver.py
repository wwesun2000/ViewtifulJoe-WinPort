#!/usr/bin/env python3
"""Unit tests for tools/vj_v9_full_vwatch_live_driver.py."""
from __future__ import annotations

import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

import vj_v9_full_vwatch_live_driver as drv


class TestVjV9FullVWatchLiveDriver(unittest.TestCase):
    def test_mock_self_test_and_cli(self) -> None:
        res = drv.vj_v9_run_mock_self_test()
        self.assertTrue(res["mock_self_test_passed"])
        self.assertTrue(res["six_pillars_passed"])
        self.assertTrue(res["black_frame_guard_rejected"])
        self.assertEqual(drv.main(["--mock-self-test"]), 0)

    def test_png_black_and_seam_guards(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            p_black = Path(tmp) / "black.png"
            drv.vj_v9_write_synthetic_png(p_black, 64, 36, lambda x, y, w, h: (0, 0, 0))
            an_b = drv.vj_v9_analyze_frame_image(p_black, aspect="16:9")
            self.assertTrue(an_b.black_frame_rejected)
            self.assertFalse(an_b.seam_free_ok)

            p_seam = Path(tmp) / "seam21.png"
            drv.vj_v9_write_synthetic_png(
                p_seam,
                100,
                40,
                lambda x, y, w, h: (20, 20, 20) if x < int(w * 0.2143) else (230, 230, 230),
            )
            an_s = drv.vj_v9_analyze_frame_image(p_seam, aspect="21:9")
            self.assertFalse(an_s.black_frame_rejected)
            self.assertFalse(an_s.seam_free_ok)


if __name__ == "__main__":
    unittest.main()

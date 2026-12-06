#!/usr/bin/env python3
from __future__ import annotations

import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
if str(ROOT / "tools") not in sys.path:
    sys.path.insert(0, str(ROOT / "tools"))

import vj_v11_60fps_perf_gate as gate


class TestVjV11SixtyFpsPerfGate(unittest.TestCase):
    def test_detects_repeated_tile_corruption(self) -> None:
        w, h = 64, 48
        # Identical 8x8 tile pattern repeated across whole image -> high repeated_tile_ratio
        rgb = bytes([200, 180, 160] * (w * h))
        vis = gate.vj_v11_analyze_rgba_integrity(w, h, rgb)
        self.assertFalse(vis["visual_ok"])
        self.assertGreater(vis["repeated_tile_ratio"], gate.VJV11_MAX_REPEATED_TILE_RATIO)

    def test_rejects_nonzero_overlay_and_slow_p99(self) -> None:
        rep = gate.vj_v11_evaluate_perf_gate(
            phase_frame_times_ms={"logos_and_opening_movie": [16.0, 16.0, 48.0]},
            overlay_text_count=2,
            visual_metrics={"non_black_ratio": 0.9, "repeated_tile_ratio": 0.05, "visual_ok": True},
        )
        self.assertFalse(rep["passed"])
        self.assertFalse(rep["overlay_in_place_ok"])
        self.assertEqual(len(rep["blockers"]), 2)

    def test_cli_mock_self_test(self) -> None:
        self.assertEqual(gate.main(["--mock-self-test"]), 0)


if __name__ == "__main__":
    unittest.main()

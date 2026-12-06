#!/usr/bin/env python3
"""Unit tests for tools/vj_v12_dual_backend_60fps_gate.py (pure stdlib, offline)."""
from __future__ import annotations

import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TOOLS_DIR = ROOT / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import vj_v12_dual_backend_60fps_gate as gate  # noqa: E402


class TestVjV12DualBackend60FpsGate(unittest.TestCase):
    def test_mock_self_test_cli_passes(self) -> None:
        proc = subprocess.run(
            [sys.executable, str(TOOLS_DIR / "vj_v12_dual_backend_60fps_gate.py"), "--mock-self-test"],
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertEqual(proc.returncode, 0, msg=proc.stderr)
        data = json.loads(proc.stdout)
        self.assertTrue(data["passed"])
        self.assertEqual(data["backends"]["vulkan"]["visual_metrics"]["skipped_black_frames"], 1)
        self.assertEqual(data["backends"]["d3d11"]["visual_metrics"]["skipped_black_frames"], 2)

    def test_ntsc_59_94hz_passes_while_real_stall_fails(self) -> None:
        good = gate.vj_v12_evaluate_single_backend(
            backend="vulkan",
            phase_frame_times_ms={"boot_and_progscan": [16.681, 16.681, 17.019]},
            overlay_text_count=0,
            visual_metrics={"non_black_ratio": 0.45, "repeated_tile_ratio": 0.10, "visual_ok": True},
        )
        self.assertTrue(good["passed"])

        stall = gate.vj_v12_evaluate_single_backend(
            backend="vulkan",
            phase_frame_times_ms={"boot_and_progscan": [24.5, 25.0, 41.2]},
            overlay_text_count=0,
            visual_metrics={"non_black_ratio": 0.45, "repeated_tile_ratio": 0.10, "visual_ok": True},
        )
        self.assertFalse(stall["passed"])

    def test_dxgi_occlusion_flagged_as_warning_not_corruption(self) -> None:
        res = gate.vj_v12_evaluate_single_backend(
            backend="d3d11",
            phase_frame_times_ms={"boot_and_progscan": [16.60, 16.68, 16.70]},
            overlay_text_count=0,
            visual_metrics={"non_black_ratio": 0.0, "repeated_tile_ratio": 0.0, "visual_ok": False},
            d3d11_diag={"dxgi_occluded": True},
        )
        self.assertEqual(res["occlusion_status"], "OCCLUDED_WARNING")
        self.assertFalse(res["passed"])
        self.assertTrue(any("occlusion" in w for w in res["warnings"]))

    def test_missing_dxgi_status_and_invalid_timings_block_release(self) -> None:
        res = gate.vj_v12_evaluate_single_backend(
            backend="d3d11",
            phase_frame_times_ms={"steady": [-0.5, float("nan")]},
            overlay_text_count=None,
            visual_metrics={"non_black_ratio": 0.2, "repeated_tile_ratio": 0.1},
        )
        self.assertEqual(res["occlusion_status"], "UNOBSERVED")
        self.assertFalse(res["passed"])

    def test_nonzero_overlay_text_fails(self) -> None:
        res = gate.vj_v12_evaluate_single_backend(
            backend="vulkan",
            phase_frame_times_ms={"boot": [16.5, 16.6]},
            overlay_text_count=2,
            visual_metrics={"non_black_ratio": 0.5, "repeated_tile_ratio": 0.1, "visual_ok": True},
        )
        self.assertFalse(res["passed"])

    def test_cross_backend_parity_delta_failure_and_report_files(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            out_dir = Path(tmp)
            rc, rep = gate.vj_v12_run_mock_self_test(out_dir=out_dir)
            self.assertEqual(rc, 0)
            self.assertTrue(rep["passed"])
            self.assertTrue((out_dir / "v12_dual_60fps_report.json").is_file())
            self.assertTrue((out_dir / "v12_dual_60fps_report.md").is_file())

        bad = gate.vj_v12_evaluate_dual_backend_gate(
            vulkan_input={
                "phase_frame_times_ms": {"steady": [12.0, 12.1]},
                "overlay_text_count": 0,
                "visual_metrics": {"non_black_ratio": 0.5, "repeated_tile_ratio": 0.1, "visual_ok": True},
            },
            d3d11_input={
                "phase_frame_times_ms": {"steady": [16.7, 16.75]},
                "overlay_text_count": 0,
                "visual_metrics": {"non_black_ratio": 0.5, "repeated_tile_ratio": 0.1, "visual_ok": True},
            },
        )
        self.assertFalse(bad["parity"]["parity_ok"])
        self.assertFalse(bad["passed"])


if __name__ == "__main__":
    unittest.main()

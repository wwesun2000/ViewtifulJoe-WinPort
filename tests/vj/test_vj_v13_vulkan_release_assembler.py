#!/usr/bin/env python3
"""Unit tests for VjV13 DEC-051 Vulkan Primary Release Gate Assembler."""
from __future__ import annotations

import json
import sys
import tempfile
import unittest
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parents[2] / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import vj_v13_vulkan_release_assembler as asm


def _passing_inputs() -> dict:
    return {
        "ci_verify": {"passed": True, "summary": {"passed_count": 328, "failed_count": 0, "skipped_count": 0}},
        "ngc_audit": {
            "passed": True,
            "hygiene_errors": [],
            "drive_path_violations": [],
            "todo_violations": [],
            "launcher_static_violations": [],
            "hle_audit": {"violations": []},
            "phase4_anchor_audit": {"violations": []},
        },
        "vulkan_60fps_gate": {
            "verdict": "PASS",
            "primary_backend": "vulkan",
            "evidence_source": "live_vulkan_mcp",
            "decision_policy": "DEC-051",
            "windowed": True,
            "blockers": [],
            "vulkan": {"phases": {phase: {"passed": True, "samples": 30}
                                  for phase in asm.VJV13_REQUIRED_PHASES}},
            "d3d11": {"status": "FROZEN_BY_DEC051", "blocking": False},
        },
        "vulkan_vwatch_6pillar": {
            "verdict": "PASS",
            "primary_backend": "vulkan",
            "evidence_source": "live_vulkan_mcp",
            "decision_policy": "DEC-051",
            "blockers": [],
            "runs": [{"backend": "vulkan", "aspect": aspect, "pillars": dict.fromkeys(asm.VJV13_SIX_PILLARS, True)}
                     for aspect in ("16:9", "21:9")],
            "merged_pillars": {
                "boot_and_progressive_scan_l10n": "PASS",
                "stage1_cutscene_and_tutorials": "PASS",
                "live_forest_combat_and_x03_arena": "PASS",
                "vwatch_transformation_and_vfx": "PASS",
                "vulkan_widescreen_seam_integrity": "PASS",
                "audio_soft_limiter_and_zero_crash_soak": "PASS",
            },
        },
        "showcase_manifest": {"passed": True, "verified_rows": 12},
        "git_preflight": {"passed": True, "template_iso_path_empty": True, "copyright_untracked_files": 0},
        "template_backport": {"passed": True, "approved_count": 14, "rejected_count": 0},
    }


class TestVjV13VulkanReleaseAssembler(unittest.TestCase):
    def test_ready_for_first_git_push_with_frozen_d3d11(self) -> None:
        report = asm.vj_v13_assemble_vulkan_release_gate(**_passing_inputs())
        self.assertEqual(report["decision"], "READY_FOR_FIRST_GIT_PUSH")
        self.assertTrue(report["ready"])
        self.assertEqual(report["d3d11_status"], "FROZEN_OPTIONAL (DEC-051)")
        self.assertEqual(report["blockers"], [])

    def test_honesty_guard_locks_on_mock_evidence(self) -> None:
        inputs = _passing_inputs()
        inputs["vulkan_60fps_gate"]["evidence_source"] = "mock_self_test"
        report = asm.vj_v13_assemble_vulkan_release_gate(**inputs)
        self.assertEqual(report["decision"], "LOCKED")
        self.assertFalse(report["ready"])
        self.assertFalse(report["gates"]["vulkan_60fps_gate"]["passed"])

    def test_locks_when_any_gate_fails(self) -> None:
        inputs = _passing_inputs()
        inputs["template_backport"]["rejected_count"] = 1
        inputs["template_backport"]["passed"] = False
        report = asm.vj_v13_assemble_vulkan_release_gate(**inputs)
        self.assertEqual(report["decision"], "LOCKED")
        self.assertFalse(report["gates"]["template_backport"]["passed"])

        inputs2 = _passing_inputs()
        inputs2["ci_verify"]["summary"]["skipped_count"] = 1
        report2 = asm.vj_v13_assemble_vulkan_release_gate(**inputs2)
        self.assertEqual(report2["decision"], "LOCKED")
        self.assertFalse(report2["gates"]["ci_verify"]["passed"])

    def test_mock_self_test_cli_writes_reports(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            out_dir = Path(tmp) / "rel"
            rc = asm.main(["--mock-self-test", "--out-dir", str(out_dir)])
            self.assertEqual(rc, 0)
            data = json.loads((out_dir / "v13_vulkan_release_gate.json").read_text(encoding="utf-8"))
            md = (out_dir / "v13_vulkan_release_gate.md").read_text(encoding="utf-8")
            self.assertEqual(data["decision"], "LOCKED")
            self.assertIn("FROZEN_OPTIONAL (DEC-051)", md)


if __name__ == "__main__":
    unittest.main()

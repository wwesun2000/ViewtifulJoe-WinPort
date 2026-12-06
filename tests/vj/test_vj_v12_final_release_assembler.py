#!/usr/bin/env python3
"""Unit tests for tools/vj_v12_final_release_assembler.py (pure stdlib, offline)."""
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

import vj_v12_final_release_assembler as asm  # noqa: E402


class TestVjV12FinalReleaseAssembler(unittest.TestCase):
    def test_mock_self_test_cli_rejects_mock_as_release_evidence(self) -> None:
        proc = subprocess.run(
            [sys.executable, str(TOOLS_DIR / "vj_v12_final_release_assembler.py"), "--mock-self-test"],
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertEqual(proc.returncode, 0, msg=proc.stderr)
        data = json.loads(proc.stdout)
        self.assertEqual(data["decision"], "LOCKED")
        self.assertFalse(data["ready"])
        self.assertEqual(len(data["blockers"]), 2)

    def test_locked_when_any_single_gate_fails(self) -> None:
        rep = asm.vj_v12_assemble_release_gate(
            ci_verify={"passed": True, "summary": {"passed_count": 322, "failed_count": 0, "skipped_count": 1}},
            ngc_audit={"passed": True, "hygiene_errors": [], "drive_path_violations": [], "todo_violations": [],
                       "launcher_static_violations": [], "hle_audit": {"violations": []},
                       "phase4_anchor_audit": {"violations": []}},
            dual_60fps_gate={"passed": True, "evidence_source": "live_mcp_stdio"},
            vwatch_6pillar={"overall_ok": False, "evidence_source": "live_mcp_stdio"},
            backport={"passed": True, "approved_count": 4},
            showcase_manifest={"passed": True, "verified_rows": 10},
            git_preflight={"passed": True, "template_iso_path_empty": True, "copyright_untracked_files": 0},
        )
        self.assertEqual(rep["decision"], "LOCKED")
        self.assertFalse(rep["ready"])
        self.assertEqual(len(rep["blockers"]), 2)

    def test_report_files_written_cleanly(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            out_dir = Path(tmp)
            rc, rep = asm.vj_v12_run_mock_self_test(out_dir=out_dir)
            self.assertEqual(rc, 0)
            self.assertEqual(rep["decision"], "LOCKED")
            self.assertTrue((out_dir / "v12_final_release_gate.json").is_file())
            self.assertTrue((out_dir / "v12_final_release_gate.md").is_file())

    def test_handbook_doc_exists_and_clean(self) -> None:
        doc = ROOT / "docs" / "V12_SKILL_EVOLUTION_AND_RELEASE_CHECKLIST.md"
        self.assertTrue(doc.is_file())
        txt = doc.read_text(encoding="utf-8")
        for needle in ("@vj_all.rsp", "GXInit", "CMODE0", "OSGetFontTexel", "efb_resolved_tex"):
            self.assertIn(needle, txt)


if __name__ == "__main__":
    unittest.main()

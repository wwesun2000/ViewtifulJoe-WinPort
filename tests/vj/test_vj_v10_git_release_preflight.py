#!/usr/bin/env python3
from __future__ import annotations

import json
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
if str(ROOT / "tools") not in sys.path:
    sys.path.insert(0, str(ROOT / "tools"))

import vj_v10_git_release_preflight as pre


class TestVjV10GitReleasePreflight(unittest.TestCase):
    def _build_clean_repo(self, root: Path) -> tuple[Path, Path]:
        (root / ".gitignore").write_text(
            "*.iso\n*.gcm\n*.dol\n*.rel\nre_data/rea_evidence/\nweb_handoff/\nbuild/\n",
            encoding="utf-8",
        )
        (root / "config").mkdir(parents=True, exist_ok=True)
        (root / "config" / "game_settings.template.json").write_text(
            json.dumps({"iso_path": ""}),
            encoding="utf-8",
        )
        (root / "src").mkdir(parents=True, exist_ok=True)
        (root / "src" / "ok.py").write_text(
            "# synthetic path D:\\mock\\ok # ngc-audit: allow-drive-path\nX = 1\n",  # ngc-audit: allow-drive-path
            encoding="utf-8",
        )
        build = root / "build"
        build.mkdir(parents=True, exist_ok=True)
        ci = build / "ci.json"
        gate = build / "gate.json"
        ci.write_text(json.dumps({"summary": {"passed_count": 311, "failed_count": 0}}), encoding="utf-8")
        gate.write_text(json.dumps({"phase5_and_git_release_unlocked": True}), encoding="utf-8")
        return ci, gate

    def test_clean_repo_passes_preflight(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            ci, gate = self._build_clean_repo(root)
            verdict = pre.vj_v10_run_git_release_preflight(repo_root=root, ci_summary_path=ci, release_gate_path=gate)
            self.assertTrue(verdict["ready_for_first_git_push"])
            self.assertEqual(verdict["blockers"], [])

    def test_blocks_missing_gitignore_rules_and_nonempty_iso_path(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            ci, gate = self._build_clean_repo(root)
            (root / ".gitignore").write_text("*.iso\n", encoding="utf-8")
            (root / "config" / "game_settings.template.json").write_text(
                json.dumps({"iso_path": "game.iso"}),
                encoding="utf-8",
            )
            verdict = pre.vj_v10_run_git_release_preflight(repo_root=root, ci_summary_path=ci, release_gate_path=gate)
            self.assertFalse(verdict["ready_for_first_git_push"])
            self.assertFalse(verdict["checks"]["gitignore_ok"])
            self.assertFalse(verdict["checks"]["settings_template_rule1_ok"])

    def test_blocks_unexempted_drive_path_and_locked_release_gate(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            ci, gate = self._build_clean_repo(root)
            (root / "src" / "bad.py").write_text("P = 'E:\\\\private\\\\path'\n", encoding="utf-8")  # ngc-audit: allow-drive-path
            gate.write_text(json.dumps({"phase5_and_git_release_unlocked": False}), encoding="utf-8")
            verdict = pre.vj_v10_run_git_release_preflight(repo_root=root, ci_summary_path=ci, release_gate_path=gate)
            self.assertFalse(verdict["ready_for_first_git_push"])
            self.assertFalse(verdict["checks"]["tracked_tree_clean_ok"])
            self.assertFalse(verdict["checks"]["release_gate_unlocked"])

    def test_cli_mock_self_test(self) -> None:
        self.assertEqual(pre.main(["--mock-self-test"]), 0)


if __name__ == "__main__":
    unittest.main()

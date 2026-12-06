#!/usr/bin/env python3
"""Unit tests for tools/vj_doc_consistency_audit.py."""
from __future__ import annotations

import sys
import tempfile
import unittest
from pathlib import Path

REPO_TOOLS_DIR = Path(__file__).resolve().parents[2] / "tools"
if str(REPO_TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(REPO_TOOLS_DIR))

import vj_doc_consistency_audit as doc_audit


class TestDocConsistencyAudit(unittest.TestCase):
    def _write(self, root: Path, rel: str, text: str) -> Path:
        p = root / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(text, encoding="utf-8")
        return p

    def test_clean_repo_passes_with_planned_mp4_slot(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            repo = Path(tmp)
            flags_line = " ".join(doc_audit.EXPECTED_CLI_FLAGS)
            self._write(repo, "docs/GUIDE.md", "# Guide\nClean doc.\n")
            self._write(
                repo,
                "README.md",
                f"# Project\nSee [Guide](docs/GUIDE.md).\nCLI: `{flags_line}`\n",
            )
            self._write(
                repo,
                "README.zh-CN.md",
                f"# 项目\n参见 [指南](docs/GUIDE.md)。\n命令行：`{flags_line}`\n",
            )
            self._write(
                repo,
                "media/showcase/MANIFEST.md",
                "# Showcase\nPlanned: [Clip](raw/demo_01.mp4)\n",
            )

            rep = doc_audit.audit_repo_docs(repo)
            self.assertTrue(rep["passed"], rep)
            self.assertEqual(len(rep["docs_checked"]), 4)
            self.assertEqual(rep["broken_links"], [])

    def test_detects_broken_link_drive_path_and_todo(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            repo = Path(tmp)
            flags_line = " ".join(doc_audit.EXPECTED_CLI_FLAGS)
            self._write(
                repo,
                "README.md",
                f"# Broken\nCLI: `{flags_line}`\n"
                "[Missing](docs/DOES_NOT_EXIST.md)\n"
                "Local: C:\\Users\\Dev\\game.txt\n"  # ngc-audit: allow-drive-path
                "Marker: " + "TO" + "DO fix later\n",
            )

            rep = doc_audit.audit_repo_docs(repo)
            self.assertFalse(rep["passed"])
            self.assertEqual(len(rep["broken_links"]), 1)
            self.assertEqual(len(rep["drive_path_violations"]), 1)
            self.assertEqual(len(rep["todo_violations"]), 1)

    def test_detects_missing_cli_flags(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            repo = Path(tmp)
            self._write(repo, "README.md", "# Incomplete CLI\nOnly --launcher here.\n")
            rep = doc_audit.audit_repo_docs(repo)
            self.assertFalse(rep["passed"])
            self.assertEqual(len(rep["cli_flag_errors"]), 1)
            self.assertIn("--mcp-stdio", rep["cli_flag_errors"][0]["missing_cli_flags"])


if __name__ == "__main__":
    unittest.main()

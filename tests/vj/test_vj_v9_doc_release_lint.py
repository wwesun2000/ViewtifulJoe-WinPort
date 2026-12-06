#!/usr/bin/env python3
"""Unit tests for tools/vj_v9_doc_release_lint.py."""
from __future__ import annotations

import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

import vj_v9_doc_release_lint as linter


class TestVjV9DocReleaseLint(unittest.TestCase):
    def test_release_guide_passes_lint(self) -> None:
        doc = ROOT / "docs" / "V9_RELEASE_NOTES_AND_PLAY_GUIDE.md"
        res = linter.vj_v9_lint_markdown_doc(doc)
        self.assertTrue(res["passed"], f"Unexpected lint violations: {res['violations']}")
        self.assertEqual(linter.main([str(doc)]), 0)

    def test_detects_local_drive_path_and_bom(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            p = Path(tmp) / "bad.md"
            bad_path = "C:\\Users\\demo\\game.iso"  # ngc-audit: allow-drive-path
            p.write_bytes(b"\xef\xbb\xbf# Bad Doc\n" + bad_path.encode("utf-8"))
            res = linter.vj_v9_lint_markdown_doc(p)
            self.assertFalse(res["passed"])
            self.assertTrue(any("BOM" in v for v in res["violations"]))
            self.assertTrue(any("drive path" in v for v in res["violations"]))


if __name__ == "__main__":
    unittest.main()

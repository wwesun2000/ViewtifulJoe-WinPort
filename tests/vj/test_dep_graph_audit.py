#!/usr/bin/env python3
"""Unit tests for tools/vj_dep_graph_audit.py."""

import sys
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools"))
import vj_dep_graph_audit as auditor  # noqa: E402


class TestDepGraphAudit(unittest.TestCase):
    def test_clean_layered_repo_passes(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            (root / "include").mkdir()
            (root / "src" / "runtime").mkdir(parents=True)
            (root / "src" / "gfx").mkdir(parents=True)
            (root / "include" / "ngc_game_adapter.hpp").write_text("#pragma once\n#include <cstdint>\n", encoding="utf-8")
            (root / "src" / "runtime" / "vj_rt.hpp").write_text('#pragma once\n#include "ngc_game_adapter.hpp"\n', encoding="utf-8")
            (root / "src" / "gfx" / "vj_gx.hpp").write_text('#pragma once\n#include "runtime/vj_rt.hpp"\n', encoding="utf-8")

            rep = auditor.audit_repo(root)
            self.assertTrue(rep["ok"], rep["errors"])
            self.assertEqual(rep["cycles"], [])
            self.assertEqual(rep["windows_h_header_leaks"], [])
            self.assertEqual(rep["fan_out"]["gfx"], 1)
            self.assertEqual(rep["fan_in"]["runtime"], 1)

    def test_cycle_detection(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            (root / "src" / "runtime").mkdir(parents=True)
            (root / "src" / "gfx").mkdir(parents=True)
            (root / "src" / "runtime" / "a.hpp").write_text('#include "gfx/b.hpp"\n', encoding="utf-8")
            (root / "src" / "gfx" / "b.hpp").write_text('#include "runtime/a.hpp"\n', encoding="utf-8")

            rep = auditor.audit_repo(root)
            self.assertFalse(rep["ok"])
            self.assertEqual(len(rep["cycles"]), 1)

    def test_windows_h_header_leak_and_adapter_purity(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            (root / "include").mkdir()
            (root / "src" / "launcher").mkdir(parents=True)
            (root / "include" / "ngc_game_adapter.hpp").write_text('#include "vj_game_adapter.hpp"\n', encoding="utf-8")
            (root / "src" / "launcher" / "bad.hpp").write_text("#include <windows.h>\n", encoding="utf-8")

            rep = auditor.audit_repo(root)
            self.assertFalse(rep["ok"])
            self.assertEqual(len(rep["windows_h_header_leaks"]), 1)
            self.assertEqual(len(rep["adapter_violations"]), 1)


if __name__ == "__main__":
    unittest.main()

#!/usr/bin/env python3
"""Unit tests for tools/vj_cmake_ninja_verify.py."""

from __future__ import annotations

import json
import pathlib
import sys
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
TOOLS_DIR = REPO_ROOT / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import vj_cmake_ninja_verify as verifier  # noqa: E402


class TestCmakeNinjaVerify(unittest.TestCase):
    def _create_clean_repo(self, root: pathlib.Path) -> None:
        gfx = root / "src" / "gfx"
        gfx.mkdir(parents=True)
        (gfx / "vj_alpha.hpp").write_text("#pragma once\n", encoding="utf-8")
        (gfx / "vj_alpha.cpp").write_text('#include "vj_alpha.hpp"\n', encoding="utf-8")
        (gfx / "CMakeLists.txt").write_text(
            "add_library(vj_gfx STATIC\n  vj_alpha.hpp\n  vj_alpha.cpp\n)\n"
            "target_link_libraries(vj_gfx PRIVATE vj_runtime)\n",
            encoding="utf-8",
        )
        scripts = root / "scripts"
        scripts.mkdir(parents=True)
        (scripts / "vj_build_windows.bat").write_text(
            "@echo off\n"
            "cl /c src\\gfx\\vj_alpha.cpp\n"
            "link /OUT:build\\full\\Release\\vj_tests.exe vj_alpha.obj\n"
            "exit /b 0\n"
            ":helper_sub\n"
            "echo helper\n"
            "exit /b 0\n",
            encoding="utf-8",
        )

    def test_clean_repo_passes(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            self._create_clean_repo(root)
            out_json = root / "verify.json"
            rc = verifier.main(["--repo-root", str(root), "--json-out", str(out_json)])
            self.assertEqual(rc, 0)
            data = json.loads(out_json.read_text(encoding="utf-8"))
            self.assertTrue(data["ok"])
            self.assertEqual(data["error_count"], 0)
            self.assertIn("vj_gfx", data["defined_libraries"])
            self.assertIn("vj_runtime", data["library_graph"]["vj_gfx"])

    def test_unlisted_header_or_source_detected(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            self._create_clean_repo(root)
            (root / "src" / "gfx" / "vj_orphan.cpp").write_text("int x = 1;\n", encoding="utf-8")
            rep = verifier.verify_repo(root)
            self.assertFalse(rep["ok"])
            self.assertTrue(any("vj_orphan.cpp" in e for e in rep["errors"]))

    def test_post_exit_orphan_link_detected(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            self._create_clean_repo(root)
            bat = root / "scripts" / "vj_build_windows.bat"
            bat.write_text(
                "@echo off\n"
                "cl /c src\\gfx\\vj_alpha.cpp\n"
                "exit /b 0\n"
                "link /OUT:build\\full\\Release\\orphan_test.exe vj_alpha.obj\n",
                encoding="utf-8",
            )
            rep = verifier.verify_repo(root)
            self.assertFalse(rep["ok"])
            self.assertEqual(len(rep["windows_bat"]["orphan_commands"]), 1)
            self.assertTrue(any("ORPHAN_POST_EXIT_LINK" in e for e in rep["errors"]))


if __name__ == "__main__":
    unittest.main()

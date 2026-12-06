#!/usr/bin/env python3
"""Unit tests for tools/vj_w7_arch_hygiene_and_dag_gate.py (>= 14 test methods)."""

from __future__ import annotations

import json
import pathlib
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

import vj_w7_arch_hygiene_and_dag_gate as gate  # noqa: E402


class TestVjW7ArchHygieneAndDagGate(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.repo = pathlib.Path(self._tmp.name)

    def tearDown(self) -> None:
        self._tmp.cleanup()

    def _write(self, rel: str, content: str) -> pathlib.Path:
        p = self.repo / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        with p.open("w", encoding="utf-8") as f:
            f.write(content)
        return p

    def test_01_clean_repo_passes_strict(self) -> None:
        self._write("src/runtime/a.hpp", "#pragma once\n#include <cstdint>\n")
        self._write("src/runtime/b.hpp", '#pragma once\n#include "a.hpp"\n')
        self._write("src/runtime/b.cpp", '#include "b.hpp"\nint x = 1;\n')
        rep = gate.scan_repository(self.repo)
        self.assertTrue(rep["hygiene_ok"])
        self.assertEqual(rep["header_cycles_count"], 0)
        self.assertEqual(rep["files_scanned"], 3)

    def test_02_windows_h_in_header_flagged(self) -> None:
        self._write("src/gfx/bad.hpp", "#pragma once\n#include <windows.h>\n")
        rep = gate.scan_repository(self.repo)
        self.assertFalse(rep["hygiene_ok"])
        self.assertEqual(len(rep["windows_h_leaks"]), 1)
        self.assertTrue(rep["windows_h_leaks"][0]["is_header"])

    def test_03_windows_h_in_allowed_platform_cpp_passes(self) -> None:
        self._write("src/gfx/vj_d3d11_host.cpp", "#include <windows.h>\nint ok = 1;\n")
        rep = gate.scan_repository(self.repo)
        self.assertTrue(rep["hygiene_ok"])
        self.assertEqual(len(rep["windows_h_leaks"]), 0)

    def test_04_windows_h_in_non_platform_cpp_flagged(self) -> None:
        self._write("src/decompiled/bad_recomp.cpp", "#include <windows.h>\n")
        rep = gate.scan_repository(self.repo)
        self.assertFalse(rep["hygiene_ok"])
        self.assertEqual(len(rep["windows_h_leaks"]), 1)

    def test_05_missing_pragma_once_flagged(self) -> None:
        self._write("src/runtime/no_guard.hpp", "#include <cstdint>\nstruct S {};\n")
        rep = gate.scan_repository(self.repo)
        self.assertFalse(rep["hygiene_ok"])
        self.assertIn("src/runtime/no_guard.hpp", rep["missing_pragma_once"])

    def test_06_two_file_include_cycle_detected_by_tarjan(self) -> None:
        self._write("src/runtime/c1.hpp", '#pragma once\n#include "c2.hpp"\n')
        self._write("src/runtime/c2.hpp", '#pragma once\n#include "c1.hpp"\n')
        rep = gate.scan_repository(self.repo)
        self.assertEqual(rep["header_cycles_count"], 1)
        self.assertEqual(rep["header_cycles"][0], ["src/runtime/c1.hpp", "src/runtime/c2.hpp"])

    def test_07_three_file_include_cycle_detected_by_tarjan(self) -> None:
        self._write("src/gfx/x.hpp", '#pragma once\n#include "y.hpp"\n')
        self._write("src/gfx/y.hpp", '#pragma once\n#include "z.hpp"\n')
        self._write("src/gfx/z.hpp", '#pragma once\n#include "x.hpp"\n')
        rep = gate.scan_repository(self.repo)
        self.assertEqual(rep["header_cycles_count"], 1)
        self.assertEqual(len(rep["header_cycles"][0]), 3)

    def test_08_c4996_unsafe_calls_flagged(self) -> None:
        self._write("src/runtime/unsafe.cpp", 'void f(){ fopen("a","r"); strcpy(a,b); sprintf(a,"%d",1); getenv("X"); }\n')
        rep = gate.scan_repository(self.repo)
        self.assertFalse(rep["hygiene_ok"])
        apis = {v["api"] for v in rep["c4996_violations"]}
        self.assertEqual(apis, {"fopen", "strcpy", "sprintf", "getenv"})

    def test_09_c4324_alignas_risk_detected_when_unguarded(self) -> None:
        self._write("src/gfx/aligned.hpp", "#pragma once\nstruct alignas(64) Foo { int x; };\n")
        rep = gate.scan_repository(self.repo)
        self.assertEqual(len(rep["c4324_risks"]), 1)
        self.assertEqual(rep["c4324_risks"][0]["align"], 64)

    def test_10_launcher_dec004_timer_and_animate_flagged(self) -> None:
        self._write("src/launcher/bad_ui.cpp", "void tick(){ SetTimer(0,1,16,0); AnimateWindow(0,100,0); }\n")
        rep = gate.scan_repository(self.repo)
        self.assertFalse(rep["hygiene_ok"])
        tokens = {v["token"] for v in rep["launcher_dec004_violations"]}
        self.assertIn("SetTimer", tokens)
        self.assertIn("AnimateWindow", tokens)

    def test_11_drive_letter_path_leak_flagged(self) -> None:
        self._write("src/runtime/leak.cpp", 'const char* p = "C:\\\\Users\\\\dev\\\\game.iso";\n')  # ngc-audit: allow-drive-path
        rep = gate.scan_repository(self.repo)
        self.assertFalse(rep["hygiene_ok"])
        self.assertEqual(len(rep["drive_path_leaks"]), 1)

    def test_12_include_layer_violation_flagged(self) -> None:
        self._write("src/runtime/priv.hpp", "#pragma once\n")
        self._write("include/pub.hpp", '#pragma once\n#include "runtime/priv.hpp"\n')
        rep = gate.scan_repository(self.repo)
        self.assertFalse(rep["hygiene_ok"])
        self.assertEqual(len(rep["layer_violations"]), 1)

    def test_13_msvc_build_log_parser(self) -> None:
        log = self._write(
            "build.log",
            "foo.cpp(12): warning C4996: 'fopen'\n"
            "bar.cpp(33): warning C4324: structure was padded\n"
            "baz.cpp(44): warning C4996: 'strcpy'\n",
        )
        summary = gate.parse_msvc_build_log(log)
        self.assertEqual(summary["total_warnings"], 3)
        self.assertEqual(summary["by_code"]["C4996"], 2)
        self.assertEqual(summary["by_code"]["C4324"], 1)

    def test_14_cli_strict_cycles_returns_nonzero_and_writes_json(self) -> None:
        self._write("src/runtime/a.hpp", '#pragma once\n#include "b.hpp"\n')
        self._write("src/runtime/b.hpp", '#pragma once\n#include "a.hpp"\n')
        out_json = self.repo / "out" / "audit.json"
        rc = gate.main(["--repo", str(self.repo), "--strict-cycles", "--json-out", str(out_json)])
        self.assertEqual(rc, 1)
        self.assertTrue(out_json.exists())
        with out_json.open("r", encoding="utf-8") as f:
            data = json.load(f)
        self.assertEqual(data["header_cycles_count"], 1)

    def test_15_readonly_scan_against_live_workspace_root(self) -> None:
        rep = gate.scan_repository(ROOT)
        self.assertIn("files_scanned", rep)
        self.assertIn("header_cycles_count", rep)
        self.assertIsInstance(rep["windows_h_leaks"], list)


if __name__ == "__main__":
    unittest.main()

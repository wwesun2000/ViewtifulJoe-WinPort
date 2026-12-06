#!/usr/bin/env python3
"""Unit tests for tools/vj_symbol_coverage_report.py."""

import json
import sys
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools"))
import vj_symbol_coverage_report as cov  # noqa: E402


def mk_va(offset: int) -> str:
    return f"0x{((1 << 31) | offset):08X}"


class TestSymbolCoverageReport(unittest.TestCase):
    def test_valid_entry_hooks_and_sdk_coverage(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            (root / "re_data").mkdir()
            (root / "src" / "runtime").mkdir(parents=True)

            va_os = mk_va(0x001BD6B8)
            va_vi = mk_va(0x001CD83C)
            va_gx = mk_va(0x001E69DC)
            va_gsys = mk_va(0x00338F90)

            sym_path = root / "re_data" / "vj_text_symbols.json"
            sym_path.write_text(
                json.dumps(
                    {
                        "symbols": [
                            {"addr": va_os, "name": "OSInit"},
                            {"addr": va_vi, "name": "VIInit"},
                            {"addr": va_gx, "name": "GXInit"},
                            {"addr": mk_va(0x00003100), "name": "__start"},
                        ]
                    }
                ),
                encoding="utf-8",
            )
            sdk_path = root / "re_data" / "vj_sdk_matches.json"
            sdk_path.write_text(
                json.dumps(
                    {
                        "matches": [
                            {"addr": va_os, "unit": "os"},
                            {"addr": va_vi, "unit": "vi"},
                        ]
                    }
                ),
                encoding="utf-8",
            )
            anchors_path = root / "re_data" / "re_anchors_phase4_gameplay.json"
            anchors_path.write_text(
                json.dumps({"verified_globals": {"g_sys_ptr_addr": va_gsys}}),
                encoding="utf-8",
            )

            (root / "src" / "runtime" / "hle.cpp").write_text(
                f"void f(unsigned pc) {{\n"
                f"  unsigned g = {va_gsys}u;\n"
                f"  switch(pc) {{\n"
                f"    case {va_os}u: break;\n"
                f"    case {va_vi}u: break;\n"
                f"  }}\n"
                f"}}\n",
                encoding="utf-8",
            )

            rep = cov.analyze_symbol_coverage(root, sym_path, sdk_path, anchors_path)
            self.assertTrue(rep["ok"])
            self.assertTrue(rep["zero_non_entry_compliant"])
            self.assertEqual(rep["total_text_symbols"], 4)
            self.assertEqual(rep["sdk_matched_count"], 2)
            self.assertAlmostEqual(rep["sdk_coverage_percent"], 50.0)
            self.assertEqual(rep["valid_entry_hook_count"], 2)
            self.assertIn(va_gsys, rep["verified_data_anchors_used"])

            md = cov.render_markdown(rep)
            self.assertIn("SDK Unit Breakdown", md)

    def test_non_entry_hook_violation_detected(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            (root / "re_data").mkdir()
            (root / "src" / "runtime").mkdir(parents=True)

            va_valid = mk_va(0x001BD6B8)
            va_mid_fn = mk_va(0x001BD6BC)  # non-entry mid-function address

            sym_path = root / "re_data" / "vj_text_symbols.json"
            sym_path.write_text(json.dumps({"symbols": [{"addr": va_valid, "name": "OSInit"}]}), encoding="utf-8")

            (root / "src" / "runtime" / "bad_hle.cpp").write_text(
                f"void bad(unsigned pc) {{ switch(pc) {{ case {va_mid_fn}u: break; }} }}\n",
                encoding="utf-8",
            )

            rep = cov.analyze_symbol_coverage(root, sym_path)
            self.assertFalse(rep["ok"])
            self.assertFalse(rep["zero_non_entry_compliant"])
            self.assertEqual(len(rep["non_entry_hook_violations"]), 1)
            self.assertEqual(rep["non_entry_hook_violations"][0]["addr"], va_mid_fn)


if __name__ == "__main__":
    unittest.main()

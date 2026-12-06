#!/usr/bin/env python3
"""Unit tests for tools/vj_arch_cycle_remediation_plan.py (synthetic & real repo)."""

from __future__ import annotations

import json
import sys
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools"))

import vj_arch_cycle_remediation_plan as planner  # noqa: E402


class TestArchCycleRemediationPlan(unittest.TestCase):
    def test_synthetic_cyclic_headers_and_windows_leak(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "src" / "runtime").mkdir(parents=True)
            (root / "src" / "gfx").mkdir(parents=True)
            (root / "src" / "launcher").mkdir(parents=True)

            # Create module & file cycle: runtime <-> gfx
            (root / "src" / "runtime" / "rt_core.hpp").write_text(
                '#pragma once\n#include "gfx/gfx_bridge.hpp"\nstruct RtCore {};\n',
                encoding="utf-8",
            )
            (root / "src" / "gfx" / "gfx_bridge.hpp").write_text(
                '#pragma once\n#include "runtime/rt_core.hpp"\n#include <windows.h>\nstruct GfxBridge { HWND hwnd; };\n',
                encoding="utf-8",
            )
            (root / "src" / "launcher" / "ui_panel.hpp").write_text(
                '#pragma once\n#include <windows.h>\nstruct UiPanel { ID3D11Device* dev; };\n',
                encoding="utf-8",
            )

            plan = planner.build_remediation_plan(root)
            self.assertFalse(plan["ok"])
            self.assertGreaterEqual(plan["module_cycle_count"], 1)
            self.assertGreaterEqual(plan["file_cycle_count"], 1)
            self.assertEqual(plan["windows_h_leak_count"], 2)

            win_strats = {item["file"]: item["strategy"] for item in plan["windows_h_remediations"]}
            self.assertEqual(win_strats["src/gfx/gfx_bridge.hpp"], "opaque_handle_forward_decl")
            self.assertEqual(win_strats["src/launcher/ui_panel.hpp"], "pimpl_isolation")

            md = planner.render_markdown_report(plan)
            self.assertIn("Module Cycle Remediation Recommendations", md)
            self.assertIn("`<windows.h>` Header Leak Remediation Recommendations", md)

            json_out = root / "out" / "plan.json"
            md_out = root / "out" / "plan.md"
            rc_strict = planner.main(["--repo-root", str(root), "--json-out", str(json_out), "--md-out", str(md_out), "--strict"])
            self.assertEqual(rc_strict, 1)
            self.assertTrue(json_out.is_file())
            self.assertTrue(md_out.is_file())
            loaded = json.loads(json_out.read_text(encoding="utf-8"))
            self.assertEqual(loaded["windows_h_leak_count"], 2)

    def test_synthetic_clean_acyclic_repo(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "include").mkdir(parents=True)
            (root / "src" / "runtime").mkdir(parents=True)
            (root / "include" / "ngc_types.hpp").write_text("#pragma once\nstruct NgcId { int v; };\n", encoding="utf-8")
            (root / "src" / "runtime" / "rt_clean.hpp").write_text(
                '#pragma once\n#include "include/ngc_types.hpp"\nstruct RtClean { NgcId id; };\n',
                encoding="utf-8",
            )

            plan = planner.build_remediation_plan(root)
            self.assertTrue(plan["ok"])
            self.assertEqual(plan["module_cycle_count"], 0)
            self.assertEqual(plan["file_cycle_count"], 0)
            self.assertEqual(plan["windows_h_leak_count"], 0)

            rc = planner.main(["--repo-root", str(root), "--strict"])
            self.assertEqual(rc, 0)

    def test_real_repository_scan_succeeds(self) -> None:
        plan = planner.build_remediation_plan(REPO_ROOT)
        self.assertIn("files_scanned", plan)
        self.assertIn("module_cycle_remediations", plan)
        self.assertIn("windows_h_remediations", plan)
        md = planner.render_markdown_report(plan)
        self.assertIn("# C++20 Header Layering Cycle", md)


if __name__ == "__main__":
    unittest.main()

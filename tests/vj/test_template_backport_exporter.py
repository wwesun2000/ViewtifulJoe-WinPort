#!/usr/bin/env python3
"""Unit tests for tools/vj_template_backport_exporter.py."""
from __future__ import annotations

import json
import sys
import tempfile
import unittest
from pathlib import Path

REPO_TOOLS_DIR = Path(__file__).resolve().parents[2] / "tools"
if str(REPO_TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(REPO_TOOLS_DIR))

import vj_template_backport_exporter as exporter


class TestTemplateBackportExporter(unittest.TestCase):
    def _write(self, root: Path, rel: str, content: str) -> Path:
        p = root / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(content, encoding="utf-8")
        return p

    def test_clean_export_and_exclusions(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            repo = Path(tmp) / "repo"
            out = Path(tmp) / "stage"

            # Approved Layer A/B generic modules
            self._write(repo, "src/runtime/vj_ppc_runtime.hpp", "namespace vj { struct Mem {}; }\n")
            self._write(repo, "src/gfx/vj_gx_types.hpp", "namespace vj { struct GXVertex {}; }\n")
            self._write(repo, "src/launcher/vj_launcher_window.hpp", "namespace vj::launcher {}\n")

            # Strictly excluded game-specific files
            self._write(repo, "src/decompiled/vj_decomp_stage_fsm.hpp", "// game specific\n")
            self._write(repo, "re_data/vj_text_symbols.json", "{}\n")
            self._write(repo, "assets/locales/zh_CN.json", "{\"title\": \"GVFJ08\"}\n")
            self._write(repo, "src/runtime/vj_dat_eff_parser.hpp", "// capcom dat\n")
            self._write(repo, "include/vj_game_adapter.hpp", "// game anchors\n")

            rep = exporter.run_export(repo, out, dry_run=False, rename_namespace="ngc")
            self.assertTrue(rep["passed"])
            self.assertEqual(rep["exported_count"], 3)
            self.assertIn("src/runtime/vj_ppc_runtime.hpp", rep["exported_files"])
            self.assertNotIn("src/decompiled/vj_decomp_stage_fsm.hpp", rep["exported_files"])
            self.assertNotIn("re_data/vj_text_symbols.json", rep["exported_files"])
            self.assertNotIn("assets/locales/zh_CN.json", rep["exported_files"])
            self.assertNotIn("src/runtime/vj_dat_eff_parser.hpp", rep["exported_files"])
            self.assertFalse((out / "src/decompiled/vj_decomp_stage_fsm.hpp").exists())

            # Verify optional namespace rewrite
            staged_ppc = (out / "src/runtime/vj_ppc_runtime.hpp").read_text(encoding="utf-8")
            self.assertIn("namespace ngc", staged_ppc)
            staged_launcher = (out / "src/launcher/vj_launcher_window.hpp").read_text(encoding="utf-8")
            self.assertIn("ngc::launcher", staged_launcher)

    def test_rejects_leaked_mem1_address_and_drive_path(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            repo = Path(tmp) / "repo"
            out = Path(tmp) / "stage"

            leaked_hex = "0x80" + "123456"
            self._write(
                repo,
                "src/runtime/vj_ppc_runtime.hpp",
                f"constexpr uint32_t kBad = {leaked_hex}u;\n",
            )
            self._write(
                repo,
                "src/gfx/vj_gx_types.hpp",
                'const char* p = "C:\\\\Users\\\\Demo\\\\file.txt";\n',  # ngc-audit: allow-drive-path
            )

            rep = exporter.run_export(repo, out, dry_run=True)
            self.assertFalse(rep["passed"])
            kinds = {v["kind"] for v in rep["violations"]}
            self.assertIn("hardcoded_mem1_address", kinds)
            self.assertIn("hardcoded_drive_path", kinds)

    def test_cli_dry_run_and_json_out(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            repo = Path(tmp) / "repo"
            out = Path(tmp) / "stage"
            json_out = Path(tmp) / "report.json"

            self._write(repo, "src/runtime/vj_region_compat.hpp", "namespace vj {}\n")
            rc = exporter.main([
                "--repo", str(repo),
                "--out-dir", str(out),
                "--dry-run",
                "--json-out", str(json_out),
            ])
            self.assertEqual(rc, 0)
            self.assertFalse(out.exists())
            data = json.loads(json_out.read_text(encoding="utf-8"))
            self.assertTrue(data["passed"])
            self.assertTrue(data["dry_run"])
            self.assertEqual(data["exported_count"], 1)


if __name__ == "__main__":
    unittest.main()

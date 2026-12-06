#!/usr/bin/env python3
"""Unit tests for tools/vj_w7_phase5_release_orchestrator.py (>= 14 test methods)."""

from __future__ import annotations

import json
import pathlib
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

import vj_w7_phase5_release_orchestrator as orch  # noqa: E402


class TestVjW7Phase5ReleaseOrchestrator(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.base = pathlib.Path(self._tmp.name)
        self.repo = self.base / "repo"
        self.stage = self.base / "stage"
        self._seed_clean_repo()

    def tearDown(self) -> None:
        self._tmp.cleanup()

    def _write(self, rel: str, content: str) -> pathlib.Path:
        p = self.repo / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        with p.open("w", encoding="utf-8") as f:
            f.write(content)
        return p

    def _seed_clean_repo(self) -> None:
        self._write("config/game_settings.template.json", json.dumps({"iso_path": "", "backend": "Vulkan"}, indent=2))
        self._write("src/runtime/generic_timer.hpp", "#pragma once\n#include <cstdint>\ninline constexpr uint32_t kBase = 0x80000000u;\n")
        self._write("src/gfx/generic_blit.hpp", "#pragma once\n#include <cstdint>\nstruct BlitRect { int w; int h; };\n")
        self._write("src/decompiled/game_only.hpp", "#pragma once\ninline constexpr uint32_t kGameAddr = 0x80338F90u;\n")

    def test_01_clean_repo_execute_stages_all_4_files(self) -> None:
        res = orch.orchestrate_phase5(self.repo, self.stage, mode="execute", version="v1.0.0")
        summary = res["gate_summary"]
        self.assertTrue(summary["ready_for_phase5_ship"])
        self.assertEqual(summary["blockers"], [])
        self.assertTrue((self.stage / "release_preflight.json").exists())
        self.assertTrue((self.stage / "template_backport_manifest.json").exists())
        self.assertTrue((self.stage / "siyuan_kb_viewtiful_joe_entry.md").exists())
        self.assertTrue((self.stage / "phase5_gate_summary.json").exists())

    def test_02_decompiled_directory_excluded_from_backport(self) -> None:
        res = orch.orchestrate_phase5(self.repo, self.stage, mode="dry-run", version="v1.0.0")
        paths = [f["relative_path"] for f in res["template_backport_manifest"]["approved_files"]]
        self.assertIn("src/runtime/generic_timer.hpp", paths)
        self.assertIn("src/gfx/generic_blit.hpp", paths)
        self.assertNotIn("src/decompiled/game_only.hpp", paths)

    def test_03_dry_run_writes_nothing_to_stage_dir(self) -> None:
        res = orch.orchestrate_phase5(self.repo, self.stage, mode="dry-run", version="v1.0.0")
        self.assertTrue(res["gate_summary"]["ready_for_phase5_ship"])
        self.assertFalse(self.stage.exists())

    def test_04_dirty_repo_with_iso_fails_preflight(self) -> None:
        self._write("game.iso", "fake")
        res = orch.orchestrate_phase5(self.repo, self.stage, mode="dry-run", version="v1.0.0")
        self.assertFalse(res["gate_summary"]["ready_for_phase5_ship"])
        self.assertIn("game.iso", res["release_preflight"]["copyright_leaks"])

    def test_05_dirty_repo_with_dol_fails_preflight(self) -> None:
        self._write("boot/main.dol", "fake")
        res = orch.orchestrate_phase5(self.repo, self.stage, mode="dry-run", version="v1.0.0")
        self.assertFalse(res["gate_summary"]["ready_for_phase5_ship"])
        self.assertIn("boot/main.dol", res["release_preflight"]["copyright_leaks"])

    def test_06_rea_evidence_leak_fails_preflight(self) -> None:
        self._write("re_data/rea_evidence/disasm.txt", "raw")
        res = orch.orchestrate_phase5(self.repo, self.stage, mode="dry-run", version="v1.0.0")
        self.assertFalse(res["gate_summary"]["ready_for_phase5_ship"])
        self.assertEqual(len(res["release_preflight"]["rea_evidence_leaks"]), 1)

    def test_07_non_empty_template_iso_path_fails_preflight(self) -> None:
        self._write("config/game_settings.template.json", json.dumps({"iso_path": "local.iso"}))
        res = orch.orchestrate_phase5(self.repo, self.stage, mode="dry-run", version="v1.0.0")
        self.assertFalse(res["gate_summary"]["ready_for_phase5_ship"])
        self.assertFalse(res["release_preflight"]["template_iso_clean"])

    def test_08_mem1_address_leak_in_generic_file_blocked(self) -> None:
        self._write("src/runtime/leaked.hpp", "#pragma once\ninline constexpr uint32_t kLeak = 0x80338F90u;\n")
        res = orch.orchestrate_phase5(self.repo, self.stage, mode="dry-run", version="v1.0.0")
        self.assertFalse(res["gate_summary"]["ready_for_phase5_ship"])
        self.assertEqual(len(res["template_backport_manifest"]["leaks"]), 1)

    def test_09_game_id_leak_in_generic_file_blocked(self) -> None:
        self._write("src/launcher/leaked_ui.hpp", '#pragma once\nconst char* kId = "GVFJ08";\n')
        res = orch.orchestrate_phase5(self.repo, self.stage, mode="dry-run", version="v1.0.0")
        self.assertFalse(res["gate_summary"]["ready_for_phase5_ship"])
        self.assertEqual(len(res["template_backport_manifest"]["leaks"]), 1)

    def test_10_siyuan_kb_markdown_schema(self) -> None:
        res = orch.orchestrate_phase5(self.repo, self.stage, mode="dry-run", version="v1.2.0")
        md = res["siyuan_kb_markdown"]
        self.assertIn("Additive / Fork-Only", md)
        self.assertIn("Verified Patterns", md)
        self.assertIn("Pitfalls & Anti-Patterns", md)
        self.assertIn("ngc-winport-kit", md)
        self.assertIn("v1.2.0", md)

    def test_11_manifest_sha256_integrity(self) -> None:
        res = orch.orchestrate_phase5(self.repo, self.stage, mode="execute", version="v1.0.0")
        for item in res["template_backport_manifest"]["approved_files"]:
            actual = orch.sha256_file(self.repo / item["relative_path"])
            self.assertEqual(item["sha256"], actual)
        for st in res["gate_summary"]["staged_artifacts"]:
            if st["file"] != "phase5_gate_summary.json":
                actual = orch.sha256_file(self.stage / st["file"])
                self.assertEqual(st["sha256"], actual)

    def test_12_apply_template_dir_blocked_without_confirm_flag(self) -> None:
        target_tpl = self.base / "target_template"
        res = orch.orchestrate_phase5(
            self.repo, self.stage, mode="execute", version="v1.0.0",
            apply_template_dir=target_tpl, confirm_apply_template=False,
        )
        self.assertFalse(res["gate_summary"]["ready_for_phase5_ship"])
        self.assertFalse(target_tpl.exists())

    def test_13_apply_template_dir_succeeds_with_confirm_flag(self) -> None:
        target_tpl = self.base / "target_template"
        res = orch.orchestrate_phase5(
            self.repo, self.stage, mode="execute", version="v1.0.0",
            apply_template_dir=target_tpl, confirm_apply_template=True,
        )
        self.assertTrue(res["gate_summary"]["ready_for_phase5_ship"])
        self.assertTrue(res["gate_summary"]["applied_to_template"])
        self.assertTrue((target_tpl / "src/runtime/generic_timer.hpp").exists())
        self.assertFalse((target_tpl / "src/decompiled/game_only.hpp").exists())

    def test_14_cli_main_writes_json_report_and_exit_codes(self) -> None:
        rep_json = self.base / "report.json"
        rc_ok = orch.main([
            "--repo", str(self.repo), "--stage-out", str(self.stage),
            "--mode", "dry-run", "--version", "v1.0.0", "--json-report", str(rep_json),
        ])
        self.assertEqual(rc_ok, 0)
        self.assertTrue(rep_json.exists())

        self._write("bad.iso", "x")
        rc_fail = orch.main([
            "--repo", str(self.repo), "--stage-out", str(self.stage),
            "--mode", "dry-run", "--version", "v1.0.0",
        ])
        self.assertEqual(rc_fail, 1)

    def test_15_readonly_dry_run_against_live_workspace_root(self) -> None:
        res = orch.orchestrate_phase5(ROOT, self.stage, mode="dry-run", version="v1.0.0-ci")
        self.assertIn("ready_for_phase5_ship", res["gate_summary"])
        self.assertFalse(self.stage.exists())


if __name__ == "__main__":
    unittest.main()

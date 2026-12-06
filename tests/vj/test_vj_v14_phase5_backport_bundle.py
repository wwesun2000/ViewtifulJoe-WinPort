#!/usr/bin/env python3
"""Unit tests for VjV14 Phase 5 Clean-Room Template Backport Bundler."""
from __future__ import annotations

import hashlib
import json
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from tools.vj_v14_phase5_backport_bundle import (  # noqa: E402
    VJV14_DEFAULT_APPROVED_12,
    main,
    vj_v14_audit_cleanroom_file,
    vj_v14_run_backport_bundle,
    vj_v14_run_mock_self_test,
)


class TestVjV14Phase5BackportBundle(unittest.TestCase):
    def test_mock_self_test_and_deterministic_zip_hash(self) -> None:
        with tempfile.TemporaryDirectory() as t1, tempfile.TemporaryDirectory() as t2:
            r1 = vj_v14_run_mock_self_test(out_dir=Path(t1))
            r2 = vj_v14_run_mock_self_test(out_dir=Path(t2))
            self.assertEqual(r1["verdict"], "PASS")
            self.assertEqual(r2["verdict"], "PASS")
            self.assertEqual(r1["module_count"], 12)
            self.assertEqual(r1["rejected_count"], 0)
            self.assertEqual(r1["bundle_zip_sha256"], r2["bundle_zip_sha256"])

            zpath = Path(t1) / "phase5_cleanroom_backport.zip"
            self.assertTrue(zpath.is_file())
            with zipfile.ZipFile(zpath, "r") as zf:
                names = zf.namelist()
                self.assertEqual(len(names), 13)
                self.assertEqual(names, sorted(names))
                self.assertIsNone(zf.testzip())
                self.assertIn("phase5_cleanroom_backport_manifest.json", names)
                for entry in r1["modules"]:
                    self.assertEqual(hashlib.sha256(zf.read(entry["rel_path"])).hexdigest(), entry["sha256"])

    def test_dry_run_writes_no_zip_or_manifest(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            tdir = Path(tmp)
            repo = tdir / "repo"
            for rel in VJV14_DEFAULT_APPROVED_12:
                p = repo / rel
                p.parent.mkdir(parents=True, exist_ok=True)
                p.write_text("#pragma once\n// clean\n", encoding="utf-8")
            vj = tdir / "v12_backport_verify.json"
            vj.write_text(json.dumps({"approved_files": list(VJV14_DEFAULT_APPROVED_12)}), encoding="utf-8")
            template = repo / "config/game_settings.template.json"
            template.parent.mkdir()
            template.write_text('{"iso_path": ""}', encoding="utf-8")
            out_zip = tdir / "out.zip"
            out_man = tdir / "out_manifest.json"
            res = vj_v14_run_backport_bundle(repo, vj, out_zip, out_man, dry_run=True)
            self.assertEqual(res["verdict"], "PASS")
            self.assertFalse(out_zip.exists())
            self.assertFalse(out_man.exists())

    def test_contamination_detectors_catch_game_id_mem1_paths_and_headers(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            repo = Path(tmp)
            cases = [
                ("src/a.hpp", "const char* id = \"GVFJ08\";\n", "hardcoded_game_id:GVFJ08"),
                ("src/b.cpp", "uint32_t ptr = 0x803F1234u;\n", "hardcoded_mem1_address:0x80xxxxxx"),
                ("src/c.cpp", "// file: C:\\Users\\dev\\game.iso\n", "local_host_path_detected"),  # ngc-audit: allow-drive-path
                ("src/d.hpp", "#include <windows.h>\n", "windows_h_in_header"),
                ("src/f.hpp", "#include <WINDOWS.H>\n", "windows_h_in_header"),
                ("src/g.cpp", 'auto id = "GVFP08";\n', "hardcoded_game_id:GVFP08"),
                ("src/h.cpp", "auto addr = 0X817FFFFC;\n", "hardcoded_mem1_address:0x80xxxxxx"),
                ("src/e.iso", "dummy", "forbidden_extension:src/e.iso"),
            ]
            for rel, content, expected_violation in cases:
                p = repo / rel
                p.parent.mkdir(parents=True, exist_ok=True)
                p.write_text(content, encoding="utf-8")
                audit = vj_v14_audit_cleanroom_file(repo, rel)
                self.assertFalse(audit.passed)
                self.assertIn(expected_violation, audit.violations)

    def test_cli_reports_and_refuses_traversal_or_dirty_template(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            directory = Path(tmp)
            vj_v14_run_mock_self_test(directory)
            repo = directory / "_mock_repo"
            approval = directory / "v12_backport_verify.json"
            out_zip = directory / "verified.zip"
            out_json = directory / "verified.json"
            out_md = directory / "verified.md"
            args = [
                "--repo", str(repo), "--verify-json", str(approval),
                "--out-zip", str(out_zip), "--json-out", str(out_json), "--md-out", str(out_md),
            ]
            self.assertEqual(main(args), 0)
            sha = hashlib.sha256(out_zip.read_bytes()).hexdigest()
            self.assertIn(sha, out_md.read_text(encoding="utf-8"))
            (repo / "config/game_settings.template.json").write_text('{"iso_path": "test"}', encoding="utf-8")
            paths = ["../outside.cpp", *VJV14_DEFAULT_APPROVED_12[1:]]
            approval.write_text(json.dumps({"approved_files": paths}), encoding="utf-8")
            self.assertEqual(main(args), 1)
            report = json.loads(out_json.read_text(encoding="utf-8"))
            self.assertEqual(report["rejected_count"], 1)
            self.assertFalse(report["rule1_clean_template_iso_path_empty"])
            self.assertIn("invalid_repo_relative_path", report["modules"][0]["violations"])
            self.assertEqual(hashlib.sha256(out_zip.read_bytes()).hexdigest(), sha)


if __name__ == "__main__":
    unittest.main()

#!/usr/bin/env python3
"""Wave 5 E2E smoke regression suite for repository audit, coverage, and validation Python CLIs."""

from __future__ import annotations

import json
import subprocess
import sys
import unittest
from pathlib import Path
from typing import Any

REPO_ROOT = Path(__file__).resolve().parents[2]
TOOLS_DIR = REPO_ROOT / "tools"


def run_cli(args: list[str], timeout_sec: int = 120) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        [sys.executable, *args],
        cwd=REPO_ROOT,
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=timeout_sec,
        check=False,
    )


def parse_json_output(stdout: str) -> dict[str, Any]:
    text = stdout.strip()
    start = text.find("{")
    end = text.rfind("}")
    if start < 0 or end < start:
        raise ValueError(f"Expected JSON object in stdout, got: {text[:300]!r}")
    data = json.loads(text[start : end + 1])
    if not isinstance(data, dict):
        raise ValueError("Top-level JSON output must be a dictionary")
    return data


class TestWave5AllToolsSmokeE2E(unittest.TestCase):
    def test_ngc_audit_cli(self) -> None:
        script = TOOLS_DIR / "ngc_audit.py"
        if not script.is_file():
            self.skipTest("tools/ngc_audit.py not present")

        proc = run_cli([str(script), str(REPO_ROOT), "--check-todos", "--check-launcher-static"])
        self.assertEqual(proc.returncode, 0, f"ngc_audit failed:\n{proc.stdout}\n{proc.stderr}")
        payload = parse_json_output(proc.stdout)
        self.assertTrue(payload.get("passed"), f"ngc_audit reported failure: {payload}")
        self.assertEqual(payload.get("hygiene_errors"), [])
        self.assertEqual(payload.get("drive_path_violations"), [])
        self.assertEqual(payload.get("todo_violations"), [])
        self.assertEqual(payload.get("launcher_static_violations"), [])

    def test_validate_locales_cli(self) -> None:
        script = TOOLS_DIR / "validate_locales.py"
        locales_dir = REPO_ROOT / "assets" / "locales"
        if not script.is_file() or not locales_dir.is_dir():
            self.skipTest("tools/validate_locales.py or assets/locales not present")

        proc = run_cli([str(script), str(locales_dir)])
        self.assertEqual(proc.returncode, 0, f"validate_locales failed:\n{proc.stdout}\n{proc.stderr}")
        payload = parse_json_output(proc.stdout)
        self.assertTrue(payload.get("passed"), f"validate_locales errors: {payload.get('errors', [])[:5]}")
        self.assertEqual(payload.get("error_count"), 0)
        self.assertIsInstance(payload.get("counts"), dict)

    def test_vj_sync_build_manifests_check_cli(self) -> None:
        script = TOOLS_DIR / "vj_sync_build_manifests.py"
        if not script.is_file():
            self.skipTest("tools/vj_sync_build_manifests.py not present")

        proc = run_cli([str(script), "--check"])
        self.assertEqual(proc.returncode, 0, f"vj_sync_build_manifests --check failed:\n{proc.stdout}\n{proc.stderr}")
        if "{" in proc.stdout and "}" in proc.stdout:
            payload = parse_json_output(proc.stdout)
            if "ok" in payload:
                self.assertTrue(payload["ok"])
            elif "aligned" in payload:
                self.assertTrue(payload["aligned"])

    def test_vj_re_anchor_cross_check_cli(self) -> None:
        script = TOOLS_DIR / "vj_re_anchor_cross_check.py"
        if not script.is_file():
            self.skipTest("tools/vj_re_anchor_cross_check.py not present")
        if not (REPO_ROOT / "re_data" / "re_anchors_phase4_gameplay.json").is_file():
            self.skipTest("local re_data/re_anchors_phase4_gameplay.json not present in clean-room CI checkout")

        proc = run_cli([str(script), "--repo", str(REPO_ROOT)])
        self.assertEqual(proc.returncode, 0, f"vj_re_anchor_cross_check failed:\n{proc.stdout}\n{proc.stderr}")
        payload = parse_json_output(proc.stdout)
        self.assertTrue(payload.get("ok"), f"Anchor cross-check mismatches: {payload.get('mismatches', [])}")
        self.assertEqual(payload.get("mismatch_count"), 0)
        self.assertGreater(payload.get("checks_performed", 0), 0)

    def test_vj_symbol_coverage_report_cli(self) -> None:
        script = TOOLS_DIR / "vj_symbol_coverage_report.py"
        if not script.is_file():
            self.skipTest("tools/vj_symbol_coverage_report.py not present")

        proc = run_cli([str(script), "--repo-root", str(REPO_ROOT)])
        self.assertEqual(proc.returncode, 0, f"vj_symbol_coverage_report failed:\n{proc.stdout}\n{proc.stderr}")
        payload = parse_json_output(proc.stdout)
        self.assertTrue(payload.get("ok"))
        self.assertTrue(payload.get("zero_non_entry_compliant"))
        self.assertEqual(payload.get("non_entry_hook_violations"), [])

    def test_vj_cpp_test_coverage_matrix_cli(self) -> None:
        script = TOOLS_DIR / "vj_cpp_test_coverage_matrix.py"
        if not script.is_file():
            self.skipTest("tools/vj_cpp_test_coverage_matrix.py not present")

        proc = run_cli([str(script)])
        self.assertEqual(proc.returncode, 0, f"vj_cpp_test_coverage_matrix failed:\n{proc.stdout}\n{proc.stderr}")
        if "{" in proc.stdout and "}" in proc.stdout:
            payload = parse_json_output(proc.stdout)
            if "ok" in payload:
                self.assertTrue(payload["ok"])

    def test_ci_local_verify_cli_help(self) -> None:
        script = TOOLS_DIR / "ci_local_verify.py"
        if not script.is_file():
            self.skipTest("tools/ci_local_verify.py not present")

        proc = run_cli([str(script), "--help"])
        self.assertEqual(proc.returncode, 0, f"ci_local_verify --help failed:\n{proc.stderr}")
        self.assertIn("--check-sync", proc.stdout)


if __name__ == "__main__":
    unittest.main()

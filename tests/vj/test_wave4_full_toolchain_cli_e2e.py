import json
import pathlib
import subprocess
import sys
import tempfile
import unittest
from typing import Any, List, Optional

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
TOOLS_DIR = REPO_ROOT / "tools"


def _run_cli(script_path: pathlib.Path, args: List[str], timeout_sec: int = 60) -> subprocess.CompletedProcess:
    return subprocess.run(
        [sys.executable, str(script_path), *args],
        cwd=str(REPO_ROOT),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=timeout_sec,
    )


def _extract_json_payload(stdout: str) -> Optional[Any]:
    text = stdout.strip()
    if not text:
        return None
    try:
        return json.loads(text)
    except json.JSONDecodeError:
        idx = text.find("{")
        if idx >= 0:
            try:
                return json.loads(text[idx:])
            except json.JSONDecodeError:
                return None
    return None


class TestWave4FullToolchainCliE2E(unittest.TestCase):
    def test_ngc_audit_cli_clean_exit(self):
        script = TOOLS_DIR / "ngc_audit.py"
        if not script.is_file():
            self.skipTest("tools/ngc_audit.py not present")
        proc = _run_cli(
            script,
            [str(REPO_ROOT), "--check-todos", "--check-launcher-static"],
        )
        self.assertEqual(
            proc.returncode,
            0,
            f"ngc_audit.py failed (rc={proc.returncode}):\nSTDOUT:\n{proc.stdout}\nSTDERR:\n{proc.stderr}",
        )

    def test_validate_locales_cli_clean_exit(self):
        script = TOOLS_DIR / "validate_locales.py"
        locales_dir = REPO_ROOT / "assets" / "locales"
        if not script.is_file() or not (locales_dir / "zh_CN.json").is_file():
            self.skipTest("tools/validate_locales.py or base locales not present")
        proc = _run_cli(script, [str(locales_dir)])
        self.assertEqual(
            proc.returncode,
            0,
            f"validate_locales.py failed (rc={proc.returncode}):\nSTDOUT:\n{proc.stdout}\nSTDERR:\n{proc.stderr}",
        )

    def test_vj_locale_glossary_lint_cli_json_contract(self):
        script = TOOLS_DIR / "vj_locale_glossary_lint.py"
        locales_dir = REPO_ROOT / "assets" / "locales"
        if not script.is_file() or not locales_dir.is_dir():
            self.skipTest("tools/vj_locale_glossary_lint.py or assets/locales not present")
        with tempfile.TemporaryDirectory() as td:
            out_json = pathlib.Path(td) / "glossary_lint.json"
            proc = _run_cli(
                script,
                ["--locales-dir", str(locales_dir), "--patches-dir", "_none", "--json-report", str(out_json)],
            )
            self.assertEqual(
                proc.returncode,
                0,
                f"vj_locale_glossary_lint.py failed (rc={proc.returncode}):\n{proc.stdout}\n{proc.stderr}",
            )
            proc_patches = _run_cli(
                script,
                ["--locales-dir", "_none", "--patches-dir", str(locales_dir / "patches")],
            )
            self.assertEqual(
                proc_patches.returncode,
                0,
                f"vj_locale_glossary_lint.py patches failed (rc={proc_patches.returncode}):\n{proc_patches.stdout}\n{proc_patches.stderr}",
            )
            self.assertTrue(out_json.is_file())
            data = json.loads(out_json.read_text(encoding="utf-8"))
            self.assertIsInstance(data, dict)
            self.assertEqual(data.get("error_count", 0), 0)

    def test_vj_sync_build_manifests_check_cli_json_contract(self):
        script = TOOLS_DIR / "vj_sync_build_manifests.py"
        cmake = REPO_ROOT / "tests" / "vj" / "CMakeLists.txt"
        if not script.is_file() or not cmake.is_file():
            self.skipTest("tools/vj_sync_build_manifests.py or CMakeLists.txt not present")
        proc = _run_cli(script, ["--repo", str(REPO_ROOT), "--check"])
        self.assertEqual(
            proc.returncode,
            0,
            f"vj_sync_build_manifests.py --check failed (rc={proc.returncode}):\n{proc.stdout}\n{proc.stderr}",
        )
        payload = _extract_json_payload(proc.stdout)
        if isinstance(payload, dict) and "aligned" in payload:
            self.assertTrue(payload["aligned"])

    def test_vj_template_backport_exporter_dry_run_cli(self):
        script = TOOLS_DIR / "vj_template_backport_exporter.py"
        if not script.is_file():
            self.skipTest("tools/vj_template_backport_exporter.py not present")
        with tempfile.TemporaryDirectory() as td:
            out_dir = pathlib.Path(td) / "template_dry"
            proc = _run_cli(
                script,
                ["--repo", str(REPO_ROOT), "--out", str(out_dir), "--dry-run"],
            )
            self.assertEqual(
                proc.returncode,
                0,
                f"vj_template_backport_exporter.py --dry-run failed (rc={proc.returncode}):\n{proc.stdout}\n{proc.stderr}",
            )

    def test_vj_doc_consistency_audit_cli(self):
        script = TOOLS_DIR / "vj_doc_consistency_audit.py"
        if not script.is_file() or not (REPO_ROOT / "README.md").is_file():
            self.skipTest("tools/vj_doc_consistency_audit.py or README.md not present")
        proc = _run_cli(script, [str(REPO_ROOT)])
        self.assertEqual(
            proc.returncode,
            0,
            f"vj_doc_consistency_audit.py failed (rc={proc.returncode}):\n{proc.stdout}\n{proc.stderr}",
        )


if __name__ == "__main__":
    unittest.main()

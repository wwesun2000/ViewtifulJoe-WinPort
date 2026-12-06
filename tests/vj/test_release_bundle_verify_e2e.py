#!/usr/bin/env python3
"""Unit tests for tools/vj_release_bundle_verify_e2e.py."""
from __future__ import annotations

import json
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
TOOLS_DIR = REPO_ROOT / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import vj_release_bundle_verify_e2e as e2e  # noqa: E402


class TestReleaseBundleVerifyE2E(unittest.TestCase):
    def test_full_packaging_and_smoke_pass(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            repo_dir, build_dir = e2e.build_mock_release_inputs(root)
            out_dir = root / "dist"
            report = e2e.verify_release_bundle_e2e(repo_dir, build_dir, out_dir, version="v1.2.3")
            self.assertTrue(report["ok"], report)
            self.assertEqual(report["smoke"]["errors"], [])
            self.assertEqual(len(report["smoke"]["locale_counts"]), 3)

    def test_checksum_tampering_fails_smoke(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            repo_dir, build_dir = e2e.build_mock_release_inputs(root)
            out_dir = root / "dist"
            pkg = e2e.assemble_release_bundle(repo_dir, build_dir, out_dir, version="v1.2.3")
            self.assertTrue(pkg["ok"])

            zip_path = Path(pkg["zip_path"])
            sums_path = Path(pkg["sha256sums_path"])

            # Tamper with SHA256SUMS.txt
            sums_path.write_text("0" * 64 + f"  {zip_path.name}\n", encoding="utf-8")
            smoke = e2e.smoke_verify_release_zip(zip_path, sums_path)
            self.assertFalse(smoke["ok"])
            self.assertTrue(any(e.startswith("sha256_mismatch") for e in smoke["errors"]))

    def test_non_empty_iso_path_fails_smoke(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            repo_dir, build_dir = e2e.build_mock_release_inputs(root)
            tmpl = repo_dir / "config" / "game_settings.template.json"
            bad_cfg = json.loads(tmpl.read_text(encoding="utf-8"))
            bad_cfg["iso_path"] = "C:\\Games\\vj.iso"  # ngc-audit: allow-drive-path
            tmpl.write_text(json.dumps(bad_cfg), encoding="utf-8")

            report = e2e.verify_release_bundle_e2e(repo_dir, build_dir, root / "dist", version="v1.2.3")
            self.assertFalse(report["ok"])
            self.assertIn("template_iso_path_not_empty", report["smoke"]["errors"])
            self.assertIn("template_contains_drive_path", report["smoke"]["errors"])

    def test_forbidden_asset_injected_into_zip_fails_smoke(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            repo_dir, build_dir = e2e.build_mock_release_inputs(root)
            out_dir = root / "dist"
            pkg = e2e.assemble_release_bundle(repo_dir, build_dir, out_dir, version="v1.2.3")
            zip_path = Path(pkg["zip_path"])
            sums_path = Path(pkg["sha256sums_path"])

            with zipfile.ZipFile(zip_path, "a") as zf:
                zf.writestr("ViewtifulJoe_WinPort_v1.2.3/main.dol", b"bad")
            sums_path.write_text(f"{e2e.sha256_file(zip_path)}  {zip_path.name}\n", encoding="utf-8")

            smoke = e2e.smoke_verify_release_zip(zip_path, sums_path)
            self.assertFalse(smoke["ok"])
            self.assertTrue(any(e.startswith("forbidden_asset_in_zip") for e in smoke["errors"]))

    def test_cli_dry_run_exits_zero(self) -> None:
        rc = e2e.main(["--dry-run", "--version", "v9.9.9-test"])
        self.assertEqual(rc, 0)


if __name__ == "__main__":
    unittest.main()

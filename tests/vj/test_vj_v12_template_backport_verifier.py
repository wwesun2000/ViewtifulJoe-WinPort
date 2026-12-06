#!/usr/bin/env python3
"""Unit tests for tools/vj_v12_template_backport_verifier.py (pure stdlib, offline)."""
from __future__ import annotations

import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TOOLS_DIR = ROOT / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import vj_v12_template_backport_verifier as ver  # noqa: E402


class TestVjV12TemplateBackportVerifier(unittest.TestCase):
    def test_mock_self_test_cli_passes(self) -> None:
        proc = subprocess.run(
            [sys.executable, str(TOOLS_DIR / "vj_v12_template_backport_verifier.py"), "--mock-self-test"],
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertEqual(proc.returncode, 0, msg=proc.stderr)
        data = json.loads(proc.stdout)
        self.assertTrue(data["passed"])
        self.assertEqual(data["approved_count"], 1)
        self.assertEqual(data["rejected_count"], 0)

    def test_rejects_game_id_address_terms_and_local_paths(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            repo = Path(tmp)
            (repo / "config").mkdir(parents=True)
            (repo / "src").mkdir(parents=True)
            (repo / "config" / "game_settings.template.json").write_text('{"iso_path": ""}', encoding="utf-8")

            bad_file = repo / "src" / "leaky.hpp"
            synthetic_path = "C:\\Users\\demo\\game.txt"  # ngc-audit: allow-drive-path
            bad_file.write_text(
                f"// {ver.VJV12_FORBIDDEN_GAME_IDS[0]}\n"
                f"constexpr uint32_t kBadAddr = 0x80338F90u;\n"
                f"// {ver.VJV12_FORBIDDEN_VJ_TERMS[0]}\n"
                f"// {synthetic_path}\n",
                encoding="utf-8",
            )
            rep = ver.vj_v12_verify_repository(repo, ["src/leaky.hpp"])
            self.assertFalse(rep["passed"])
            self.assertEqual(rep["rejected_count"], 1)
            self.assertGreaterEqual(len(rep["rejected_files"][0]["violations"]), 4)

    def test_rejects_nonempty_iso_path_in_template(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            repo = Path(tmp)
            (repo / "config").mkdir(parents=True)
            (repo / "src").mkdir(parents=True)
            (repo / "config" / "game_settings.template.json").write_text('{"iso_path": "disc.iso"}', encoding="utf-8")
            (repo / "src" / "clean.hpp").write_text("#pragma once\nconstexpr uint32_t kBase = 0x80000000u;\n", encoding="utf-8")
            rep = ver.vj_v12_verify_repository(repo, ["src/clean.hpp"])
            self.assertFalse(rep["settings_template_check"]["passed"])
            self.assertFalse(rep["passed"])

    def test_rejects_copyrighted_extension(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            repo = Path(tmp)
            iso_dummy = repo / "dummy.iso"
            iso_dummy.write_bytes(b"")
            res = ver.vj_v12_scan_file(iso_dummy, "dummy.iso")
            self.assertFalse(res["approved"])


if __name__ == "__main__":
    unittest.main()

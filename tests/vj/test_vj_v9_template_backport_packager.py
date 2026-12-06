#!/usr/bin/env python3
"""Unit tests for tools/vj_v9_template_backport_packager.py."""
from __future__ import annotations

import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

import vj_v9_template_backport_packager as pkg


class TestVjV9TemplateBackportPackager(unittest.TestCase):
    def test_approves_clean_and_rejects_leaks(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            repo = Path(tmp) / "repo"
            out = Path(tmp) / "export"
            (repo / "src").mkdir(parents=True)
            (repo / "src" / "clean_ring.hpp").write_text("#pragma once\nstruct GenericRing {};\n", encoding="utf-8")
            (repo / "src" / "leaky_game.hpp").write_text("#pragma once\n// Viewtiful Joe Captain Blue\n", encoding="utf-8")
            (repo / "src" / "bad.iso").write_bytes(b"0000")

            # Dry-run writes nothing to export dir
            res_dry = pkg.vj_v9_package_backport_candidates(
                repo,
                ["src/clean_ring.hpp", "src/leaky_game.hpp", "src/bad.iso"],
                export_dir=out,
                dry_run=True,
            )
            self.assertEqual(res_dry["approved_count"], 1)
            self.assertEqual(res_dry["rejected_count"], 2)
            self.assertFalse(out.exists())

            # Explicit export writes only approved clean files
            res_exp = pkg.vj_v9_package_backport_candidates(
                repo,
                ["src/clean_ring.hpp", "src/leaky_game.hpp"],
                export_dir=out,
                dry_run=False,
            )
            self.assertEqual(res_exp["approved_count"], 1)
            self.assertTrue((out / "src" / "clean_ring.hpp").is_file())
            self.assertFalse((out / "src" / "leaky_game.hpp").is_file())
            self.assertTrue((out / "backport_manifest.json").is_file())

    def test_cli_dry_run(self) -> None:
        self.assertEqual(pkg.main(["--dry-run"]), 0)


if __name__ == "__main__":
    unittest.main()

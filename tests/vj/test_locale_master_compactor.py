#!/usr/bin/env python3
"""Unit tests for tools/vj_locale_master_compactor.py."""

from __future__ import annotations

import json
import pathlib
import sys
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
TOOLS_DIR = REPO_ROOT / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import vj_locale_master_compactor as compactor  # noqa: E402


class TestLocaleMasterCompactor(unittest.TestCase):
    def _write_clean_locales(self, locales_dir: pathlib.Path, unsorted: bool = False) -> None:
        locales_dir.mkdir(parents=True, exist_ok=True)
        if unsorted:
            zh = {"entries": {"Z_KEY": {"text": "最后"}, "A_KEY": {"text": "开始"}}}
            en = {"entries": {"Z_KEY": {"text": "End"}, "A_KEY": {"text": "Start"}}}
            ja = {"entries": {"Z_KEY": {"text": "終わり"}, "A_KEY": {"text": "開始"}}}
        else:
            zh = {"entries": {"A_KEY": {"text": "开始"}, "Z_KEY": {"text": "最后"}}}
            en = {"entries": {"A_KEY": {"text": "Start"}, "Z_KEY": {"text": "End"}}}
            ja = {"entries": {"A_KEY": {"text": "開始"}, "Z_KEY": {"text": "終わり"}}}
        (locales_dir / "zh_CN.json").write_text(json.dumps(zh, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
        (locales_dir / "en_US.json").write_text(json.dumps(en, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
        (locales_dir / "ja_JP.json").write_text(json.dumps(ja, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")

    def test_dry_run_detects_unsorted_and_apply_sorts_and_exports(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            ldir = root / "locales"
            self._write_clean_locales(ldir, unsorted=True)

            dry = compactor.audit_and_compact(ldir, apply=False)
            self.assertTrue(dry["ok"])
            self.assertEqual(len(dry["files_needing_compaction"]), 3)
            self.assertIn("zh_CN.json", dry["diffs"])

            csv_out = root / "out" / "dict.csv"
            po_out = root / "out" / "zh_CN.po"
            applied = compactor.audit_and_compact(ldir, apply=True, export_csv=csv_out, export_po=po_out)
            self.assertTrue(applied["ok"])
            self.assertTrue(csv_out.is_file())
            self.assertTrue(po_out.is_file())
            self.assertIn("A_KEY", csv_out.read_text(encoding="utf-8"))
            self.assertIn('msgstr "开始"', po_out.read_text(encoding="utf-8"))

            # Re-running dry-run after apply reports zero files needing compaction
            clean = compactor.audit_and_compact(ldir, apply=False)
            self.assertTrue(clean["ok"])
            self.assertEqual(clean["files_needing_compaction"], [])

    def test_cross_patch_duplicate_and_percent_space_alpha_detected(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            ldir = root / "locales"
            pdir = root / "patches"
            pdir.mkdir()
            self._write_clean_locales(ldir, unsorted=False)

            (pdir / "p1.json").write_text(
                json.dumps({"NEW_KEY": {"zh_CN": "200% 伤害", "en_US": "200% for power"}}, ensure_ascii=False),
                encoding="utf-8",
            )
            (pdir / "p2.json").write_text(
                json.dumps({"NEW_KEY": {"zh_CN": "重复键", "en_US": "Duplicate"}}, ensure_ascii=False),
                encoding="utf-8",
            )

            rep = compactor.audit_and_compact(ldir, patches_dir=pdir, apply=False)
            self.assertFalse(rep["ok"])
            joined = "\n".join(rep["errors"])
            self.assertIn("Duplicate patch key 'NEW_KEY'", joined)
            self.assertIn("printf hazard", joined)

    def test_asymmetric_locale_keys_detected(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            ldir = pathlib.Path(td) / "locales"
            self._write_clean_locales(ldir, unsorted=False)
            en_data = json.loads((ldir / "en_US.json").read_text(encoding="utf-8"))
            del en_data["entries"]["Z_KEY"]
            (ldir / "en_US.json").write_text(json.dumps(en_data, indent=2) + "\n", encoding="utf-8")

            rep = compactor.audit_and_compact(ldir, apply=False)
            self.assertFalse(rep["ok"])
            self.assertTrue(any("missing symmetric key 'Z_KEY'" in e for e in rep["errors"]))

    def test_repo_locales_idempotent_dry_run_if_present(self) -> None:
        repo_locales = REPO_ROOT / "assets" / "locales"
        if repo_locales.is_dir() and (repo_locales / "zh_CN.json").is_file():
            rep = compactor.audit_and_compact(repo_locales, apply=False)
            self.assertEqual(rep["locales_scanned"], 3)


if __name__ == "__main__":
    unittest.main()

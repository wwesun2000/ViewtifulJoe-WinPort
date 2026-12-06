#!/usr/bin/env python3
"""Unit tests for tools/vj_locale_coverage_report.py."""

import json
import sys
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools"))
import vj_locale_coverage_report as reporter  # noqa: E402


class TestLocaleCoverageReport(unittest.TestCase):
    def test_synthetic_dictionaries_and_outputs(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            patches = root / "patches"
            patches.mkdir(parents=True, exist_ok=True)

            base_zh = {
                "entries": {
                    "NEW GAME": {"text": "NEW GAME", "palette": "DialogueWhite", "scope": "StylizedArtSkip"},
                    "DLG_INTRO_01": {"text": "红侠乔登场！", "palette": "HeroRed", "scope": "StoryDialogue"},
                }
            }
            (root / "zh_CN.json").write_text(json.dumps(base_zh, ensure_ascii=False), encoding="utf-8")

            patch_a = {
                "schema_version": 1,
                "patch_id": "test_patch",
                "game_id": "GVFJ08",
                "entries": {
                    "W3_S13_MULTI": {
                        "zh_CN": "第一页内容。<04>第二页内容！",
                        "en_US": "Page one.<04>Page two!",
                        "ja_JP": "ページ1。<04>ページ2！",
                        "palette": "VfxGold",
                        "page_tag": "04",
                        "scope": "StoryDialogue",
                    },
                    "W3_SHOP_ITEM": {
                        "zh_CN": "滑铲",
                        "en_US": "Sliding",
                        "ja_JP": "スライディング",
                        "palette": "SystemCyan",
                        "page_tag": "04",
                        "scope": "FunctionalMenu",
                    },
                },
            }
            (patches / "vj_patch_test.json").write_text(json.dumps(patch_a, ensure_ascii=False), encoding="utf-8")

            rep = reporter.analyze_locales(root)
            self.assertEqual(rep["total_unique_entries"], 4)
            self.assertEqual(rep["single_page_entries"], 3)
            self.assertEqual(rep["multi_page_entries"], 1)
            self.assertEqual(rep["total_pages"], 5)
            self.assertEqual(rep["stylized_art_skip_count"], 1)
            self.assertEqual(rep["prefix_counts"]["W3_S13_"], 1)
            self.assertEqual(rep["prefix_counts"]["W3_SHOP_"], 1)
            self.assertEqual(rep["palette_distribution"]["VfxGold"], 1)
            self.assertEqual(rep["overflow_entries"], [])

            json_out = root / "out" / "cov.json"
            md_out = root / "out" / "cov.md"
            rc = reporter.main(["--locales-dir", str(root), "--json-out", str(json_out), "--md-out", str(md_out)])
            self.assertEqual(rc, 0)
            self.assertTrue(json_out.is_file())
            self.assertTrue(md_out.is_file())
            self.assertIn("ComicPaletteToken Distribution", md_out.read_text(encoding="utf-8"))

    def test_live_assets_locales_if_present(self) -> None:
        live_dir = REPO_ROOT / "assets" / "locales"
        if not live_dir.is_dir():
            return
        rep = reporter.analyze_locales(live_dir)
        self.assertGreaterEqual(rep["total_unique_entries"], 0)
        self.assertEqual(rep["overflow_entries"], [])


if __name__ == "__main__":
    unittest.main()

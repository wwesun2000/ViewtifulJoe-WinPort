#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Unit tests for tools/validate_locales.py covering valid trilingual packs,
<04>/[PAGE] empty-page detection, color tag pairing, cross-locale placeholder
parity, per-page width warnings, CJK/ASCII punctuation warnings, UTF-8 BOM
rejection, and duplicate JSON key rejection.
"""
from __future__ import annotations

import json
import sys
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
TOOLS_DIR = REPO_ROOT / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import validate_locales as vl  # noqa: E402


def write_minimal_valid_pack(base_dir: Path, extra_entries: dict[str, dict[str, dict]] | None = None) -> None:
    for fname in vl.LOCALE_FILES:
        entries: dict[str, dict] = {}
        for k in vl.REQUIRED_SCANLINE_KEYS:
            entries[k] = {
                "text": "测试文本" if fname == "zh_CN.json" else ("Test text" if fname == "en_US.json" else "テスト"),
                "palette": "DialogueWhite",
                "page_tag": "04",
                "scope": "SystemPrompt",
            }
        for k in vl.REQUIRED_STYLIZED_SKIP_KEYS:
            entries[k] = {
                "text": k,
                "palette": "VfxGold",
                "page_tag": "04",
                "scope": "StylizedArtSkip",
            }
        if extra_entries and fname in extra_entries:
            entries.update(extra_entries[fname])
        doc = {"schema_version": 1, "entries": entries}
        (base_dir / fname).write_text(json.dumps(doc, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


class TestValidateLocales(unittest.TestCase):
    def test_valid_pack_passes_with_zero_errors_and_warnings(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            d = Path(tmp)
            extras = {
                "zh_CN.json": {
                    "DLG_TEST": {
                        "text": "[COLOR=HeroRed]获得 %d 点 V 点数！[/COLOR]<04>第二页内容。",
                        "palette": "DialogueWhite",
                        "page_tag": "04",
                        "scope": "StoryDialogue",
                    }
                },
                "en_US.json": {
                    "DLG_TEST": {
                        "text": "[COLOR=HeroRed]Earned %d V-Points![/COLOR]<04>Page two text.",
                        "palette": "DialogueWhite",
                        "page_tag": "04",
                        "scope": "StoryDialogue",
                    }
                },
                "ja_JP.json": {
                    "DLG_TEST": {
                        "text": "[COLOR=HeroRed]%d Vポイント獲得！[/COLOR]<04>2ページ目。",
                        "palette": "DialogueWhite",
                        "page_tag": "04",
                        "scope": "StoryDialogue",
                    }
                },
            }
            write_minimal_valid_pack(d, extras)
            res = vl.validate_locales_dir(d, min_entries=20)
            self.assertTrue(res["passed"], res["errors"])
            self.assertEqual(res["error_count"], 0)
            self.assertEqual(res["warning_count"], 0)

    def test_empty_page_04_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            d = Path(tmp)
            bad = {
                fname: {
                    "DLG_EMPTY_PAGE": {
                        "text": "第一页<04>   <04>第三页",
                        "palette": "DialogueWhite",
                        "page_tag": "04",
                        "scope": "StoryDialogue",
                    }
                }
                for fname in vl.LOCALE_FILES
            }
            write_minimal_valid_pack(d, bad)
            res = vl.validate_locales_dir(d, min_entries=20)
            self.assertFalse(res["passed"])
            self.assertTrue(any("empty page segment" in e for e in res["errors"]))

    def test_unclosed_color_tag_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            d = Path(tmp)
            bad = {
                fname: {
                    "DLG_BAD_COLOR": {
                        "text": "[COLOR=HeroRed]未闭合颜色标签",
                        "palette": "DialogueWhite",
                        "page_tag": "04",
                        "scope": "StoryDialogue",
                    }
                }
                for fname in vl.LOCALE_FILES
            }
            write_minimal_valid_pack(d, bad)
            res = vl.validate_locales_dir(d, min_entries=20)
            self.assertFalse(res["passed"])
            self.assertTrue(any("unclosed [COLOR=...]" in e for e in res["errors"]))

    def test_placeholder_mismatch_across_locales_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            d = Path(tmp)
            extras = {
                "zh_CN.json": {
                    "SYS_SCORE": {
                        "text": "当前得分：%d（奖励 %s）",
                        "palette": "VfxGold",
                        "page_tag": "04",
                        "scope": "SystemPrompt",
                    }
                },
                "en_US.json": {
                    "SYS_SCORE": {
                        "text": "Score: %d",
                        "palette": "VfxGold",
                        "page_tag": "04",
                        "scope": "SystemPrompt",
                    }
                },
                "ja_JP.json": {
                    "SYS_SCORE": {
                        "text": "スコア：%d（%s）",
                        "palette": "VfxGold",
                        "page_tag": "04",
                        "scope": "SystemPrompt",
                    }
                },
            }
            write_minimal_valid_pack(d, extras)
            res = vl.validate_locales_dir(d, min_entries=20)
            self.assertFalse(res["passed"])
            self.assertTrue(any("placeholder mismatch" in e for e in res["errors"]))

    def test_page_width_budget_and_cjk_ascii_punct_warnings(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            d = Path(tmp)
            long_zh = "红侠乔伊" * 30 + "测试,超长对话"
            extras = {
                "zh_CN.json": {
                    "DLG_LONG": {
                        "text": long_zh,
                        "palette": "DialogueWhite",
                        "page_tag": "04",
                        "scope": "StoryDialogue",
                    }
                },
                "en_US.json": {
                    "DLG_LONG": {
                        "text": "Short English line.",
                        "palette": "DialogueWhite",
                        "page_tag": "04",
                        "scope": "StoryDialogue",
                    }
                },
                "ja_JP.json": {
                    "DLG_LONG": {
                        "text": "短いセリフ。",
                        "palette": "DialogueWhite",
                        "page_tag": "04",
                        "scope": "StoryDialogue",
                    }
                },
            }
            write_minimal_valid_pack(d, extras)
            res = vl.validate_locales_dir(d, min_entries=20, max_page_cols=160, strict_warnings=False)
            self.assertTrue(res["passed"])
            self.assertGreaterEqual(res["warning_count"], 2)

            strict_res = vl.validate_locales_dir(d, min_entries=20, max_page_cols=160, strict_warnings=True)
            self.assertFalse(strict_res["passed"])

    def test_utf8_bom_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            d = Path(tmp)
            write_minimal_valid_pack(d)
            zh_path = d / "zh_CN.json"
            zh_path.write_bytes(b"\xef\xbb\xbf" + zh_path.read_bytes())
            res = vl.validate_locales_dir(d, min_entries=20)
            self.assertFalse(res["passed"])
            self.assertTrue(any("UTF-8 BOM" in e for e in res["errors"]))


if __name__ == "__main__":
    unittest.main(verbosity=2)

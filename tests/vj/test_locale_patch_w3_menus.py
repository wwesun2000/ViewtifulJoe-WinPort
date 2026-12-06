#!/usr/bin/env python3
"""Unit tests for assets/locales/patches/vj_patch_w3_menus_options_card.json."""

from __future__ import annotations

import json
import re
import unittest
from pathlib import Path

VALID_PALETTES = {"DialogueWhite", "HeroRed", "VfxGold", "AlertYellow", "SystemCyan"}
VALID_SCOPES = {"StoryDialogue", "FunctionalMenu", "SystemPrompt", "StylizedArtSkip"}
ALLOWED_PREFIXES = ('W3_MENU_', 'W3_OPT_', 'W3_CARD_', 'W3_SYS_')

CJK_RANGE = r"\u3040-\u30ff\u3400-\u9fff"
HALFWIDTH_IN_CJK_RE = re.compile(
    rf"(?:[{CJK_RANGE}][,?!;:](?![0-9])|(?<![A-Za-z0-9])[,?!;:][{CJK_RANGE}])"
)
SAFE_ASCII_RE = re.compile(
    r"(?:VIEWTIFUL!|AWESOME!|COOL!|AMAZING!|GOOD!|K\.O\.!|4:3|16:9|21:9|<04>)"
)


def display_cols(text: str) -> int:
    return sum(2 if ord(ch) > 0x7F else 1 for ch in text)


def find_repo_root() -> Path:
    here = Path(__file__).resolve()
    for parent in [here.parent, *here.parents]:
        if (parent / "assets/locales/patches/vj_patch_w3_menus_options_card.json").is_file():
            return parent
    raise FileNotFoundError("Could not locate assets/locales/patches/vj_patch_w3_menus_options_card.json from " + str(here))


class TestLocalePatchW3Menus(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.repo_root = find_repo_root()
        cls.json_path = cls.repo_root / "assets/locales/patches/vj_patch_w3_menus_options_card.json"
        raw_bytes = cls.json_path.read_bytes()
        if raw_bytes.startswith(b"\xef\xbb\xbf"):
            raise AssertionError("JSON file must be UTF-8 without BOM")
        cls.data = json.loads(raw_bytes.decode("utf-8"))

    def test_top_level_schema_and_count(self) -> None:
        self.assertEqual(self.data.get("schema_version"), 1)
        self.assertEqual(self.data.get("game_id"), "GVFJ08")
        self.assertIsInstance(self.data.get("patch_id"), str)
        self.assertTrue(self.data["patch_id"].strip())
        entries = self.data.get("entries")
        self.assertIsInstance(entries, dict)
        self.assertEqual(len(entries), 96)
        self.assertEqual(self.data.get("entry_count"), 96)

    def test_entries_symmetry_enums_and_width(self) -> None:
        entries = self.data["entries"]
        for key, val in entries.items():
            self.assertTrue(
                any(key.startswith(p) for p in ALLOWED_PREFIXES),
                f"Key {key} does not start with any of {ALLOWED_PREFIXES}",
            )
            self.assertIn(val.get("palette"), VALID_PALETTES, f"Invalid palette on {key}")
            self.assertIn(val.get("scope"), VALID_SCOPES, f"Invalid scope on {key}")
            self.assertEqual(val.get("page_tag"), "04", f"Invalid page_tag on {key}")
            for lang in ("zh_CN", "en_US", "ja_JP"):
                text = val.get(lang)
                self.assertIsInstance(text, str, f"Missing {lang} on {key}")
                self.assertTrue(text.strip(), f"Empty {lang} on {key}")
                for seg in text.split("<04>"):
                    self.assertLessEqual(
                        display_cols(seg),
                        160,
                        f"Page width overflow on {key} [{lang}]",
                    )
                if lang in ("zh_CN", "ja_JP"):
                    cleaned = SAFE_ASCII_RE.sub("", text)
                    self.assertIsNone(
                        HALFWIDTH_IN_CJK_RE.search(cleaned),
                        f"Half-width punctuation adjacent to CJK on {key} [{lang}]: {text}",
                    )

    def test_base_locale_merge_compatibility(self) -> None:
        base_zh = self.repo_root / "assets" / "locales" / "zh_CN.json"
        if not base_zh.is_file():
            return
        base_data = json.loads(base_zh.read_text(encoding="utf-8"))
        base_entries = base_data.get("entries", base_data)
        merged = dict(base_entries)
        for key, val in self.data["entries"].items():
            if key in base_entries:
                existing = base_entries[key]
                existing_txt = existing.get("text", existing.get("zh_CN")) if isinstance(existing, dict) else existing
                self.assertEqual(existing_txt, val["zh_CN"], f"Merged mismatch for {key}")
            merged[key] = val
        for key in self.data["entries"]:
            merged_val = merged[key]
            text = merged_val.get("text", merged_val.get("zh_CN")) if isinstance(merged_val, dict) else merged_val
            self.assertIsInstance(text, str)
            self.assertTrue(text.strip())


if __name__ == "__main__":
    unittest.main()

#!/usr/bin/env python3
"""Unit tests for Wave 3 Delta Patch W3-G (Diagnostics, Card Errors & Launcher Tooltips)."""

import json
import os
import re
import unittest

REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
PATCH_PATH = os.path.join(
    REPO_ROOT, "assets", "locales", "patches", "vj_patch_w3_errors_help_labels.json"
)
BASE_ZH_PATH = os.path.join(REPO_ROOT, "assets", "locales", "zh_CN.json")

VALID_PALETTES = {"DialogueWhite", "HeroRed", "VfxGold", "AlertYellow", "SystemCyan"}
VALID_SCOPES = {"StoryDialogue", "FunctionalMenu", "SystemPrompt", "StylizedArtSkip"}
FORBIDDEN_TERMS = (
    (re.compile(r"\b(?:vfx|Vfx|V\.F\.X\.?)\b"), ("zh_CN", "en_US", "ja_JP")),
    (re.compile(r"\b(?:Viewtifull|Veautiful|Beautifull)\b", re.IGNORECASE), ("zh_CN", "en_US", "ja_JP")),
    (re.compile(r"(?:蓝船长|蓝色队长)"), ("zh_CN",)),
    (re.compile(r"(?:西尔维亚|席尔薇娅|希尔薇亚)"), ("zh_CN",)),
    (re.compile(r"\bCapt\.\s*Blue\b", re.IGNORECASE), ("en_US",)),
    (re.compile(r"\b6\s*Majin\b", re.IGNORECASE), ("en_US",)),
)
CJK_RANGE = r"\u3040-\u30ff\u3400-\u9fff"
HALFWIDTH_CJK_RE = re.compile(
    rf"(?:[{CJK_RANGE}][,?!;:](?![0-9])|(?<![A-Za-z0-9])[,?!;:][{CJK_RANGE}])"
)
SAFE_ASCII_RE = re.compile(r"(?:VIEWTIFUL!|AWESOME!|COOL!|AMAZING!|GOOD!|K\.O\.!|4:3|16:9|21:9|<04>)")


def display_cols(text: str) -> int:
    return sum(2 if ord(ch) > 0x7F else 1 for ch in text)


class TestLocalePatchW3Errors(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        with open(PATCH_PATH, "rb") as f:
            cls.raw_bytes = f.read()
        cls.data = json.loads(cls.raw_bytes.decode("utf-8"))

    def test_utf8_no_bom_and_header(self) -> None:
        self.assertFalse(self.raw_bytes.startswith(b"\xef\xbb\xbf"))
        self.assertEqual(self.data.get("schema_version"), 1)
        self.assertEqual(self.data.get("game_id"), "GVFJ08")
        self.assertEqual(self.data.get("patch_id"), "vj_w3_errors_help_labels_v1")
        entries = self.data.get("entries", {})
        self.assertEqual(len(entries), 80)
        self.assertEqual(self.data.get("entry_count"), 80)

    def test_prefix_symmetry_and_glossary(self) -> None:
        entries = self.data["entries"]
        for key, val in entries.items():
            self.assertTrue(
                key.startswith("W3_ERR_") or key.startswith("W3_HELP_"),
                f"Unexpected prefix: {key}",
            )
            self.assertIn(val.get("palette"), VALID_PALETTES, key)
            self.assertIn(val.get("scope"), VALID_SCOPES, key)
            self.assertEqual(val.get("page_tag"), "04", key)
            for lang in ("zh_CN", "en_US", "ja_JP"):
                txt = val.get(lang, "")
                self.assertIsInstance(txt, str, f"{key}.{lang}")
                self.assertTrue(txt.strip(), f"Empty text: {key}.{lang}")
                for page in txt.split("<04>"):
                    self.assertLessEqual(display_cols(page), 160, f"Overflow: {key}.{lang}")
                for pat, langs in FORBIDDEN_TERMS:
                    if lang in langs:
                        self.assertIsNone(pat.search(txt), f"Glossary violation: {key}.{lang}")
                if lang in ("zh_CN", "ja_JP"):
                    scrubbed = SAFE_ASCII_RE.sub("", txt)
                    self.assertIsNone(HALFWIDTH_CJK_RE.search(scrubbed), f"Halfwidth punct: {key}.{lang}")

    def test_base_locale_merge_compatibility(self) -> None:
        if not os.path.exists(BASE_ZH_PATH):
            return
        with open(BASE_ZH_PATH, "r", encoding="utf-8") as f:
            base_data = json.load(f)
        base_entries = base_data.get("entries", base_data)
        for key, val in self.data["entries"].items():
            if key in base_entries:
                existing = base_entries[key]
                existing_txt = existing["text"] if isinstance(existing, dict) else existing
                self.assertEqual(existing_txt, val["zh_CN"])


if __name__ == "__main__":
    unittest.main()

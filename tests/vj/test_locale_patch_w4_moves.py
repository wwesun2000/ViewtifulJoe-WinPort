#!/usr/bin/env python3
"""Unit tests for Wave 4 trilingual locale patch (W4_MOVE_)."""

from __future__ import annotations

import json
import re
import unittest
from pathlib import Path

EXPECTED_COUNT = 96
EXPECTED_PREFIX = "W4_MOVE_"
EXPECTED_PATCH_ID = "vj_w4_enemies_moves_encyclopedia_v1"
PATCH_REL_PATH = Path("assets/locales/patches/vj_patch_w4_enemies_moves_encyclopedia.json")
BASE_ZH_REL_PATH = Path("assets/locales/zh_CN.json")

VALID_PALETTES = {"DialogueWhite", "HeroRed", "VfxGold", "AlertYellow", "SystemCyan"}
VALID_SCOPES = {"StoryDialogue", "FunctionalMenu", "SystemPrompt", "StylizedArtSkip"}
PRINTF_HAZARD_RE = re.compile(r"%\s+[A-Za-z]")
CJK_RANGE = r"\u3040-\u30ff\u3400-\u9fff"
HALFWIDTH_CJK_RE = re.compile(
    rf"(?:[{CJK_RANGE}][,?!;:](?![0-9])|(?<![A-Za-z0-9])[,?!;:][{CJK_RANGE}])"
)
SAFE_ASCII_RE = re.compile(r"(?:VIEWTIFUL!|AWESOME!|COOL!|AMAZING!|GOOD!|K\.O\.!|4:3|16:9|21:9|<04>)")
GLOSSARY_FORBIDDEN = (
    (re.compile(r"\b(?:vfx|Vfx|V\.F\.X\.?)\b"), {"zh_CN", "en_US", "ja_JP"}),
    (re.compile(r"\b(?:Viewtifull|Veautiful|Beautifull)\b", re.IGNORECASE), {"zh_CN", "en_US", "ja_JP"}),
    (re.compile(r"\b(?:mach\s+speed|MACH\s+speed|Mach\s+speed)\b"), {"zh_CN", "en_US"}),
    (re.compile(r"(?:蓝船长|蓝色队长)"), {"zh_CN"}),
    (re.compile(r"(?:西尔维亚|席尔薇娅|希尔薇亚)"), {"zh_CN"}),
    (re.compile(r"\bCapt\.\s*Blue\b", re.IGNORECASE), {"en_US"}),
    (re.compile(r"\b6\s*Majin\b", re.IGNORECASE), {"en_US"}),
)


def find_repo_root() -> Path:
    here = Path(__file__).resolve()
    for parent in [here.parent, *here.parents]:
        if (parent / PATCH_REL_PATH).is_file():
            return parent
    return Path.cwd()


def display_cols(text: str) -> int:
    return sum(2 if ord(ch) > 0x7F else 1 for ch in text)


class TestLocalePatchW4Move(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.repo_root = find_repo_root()
        cls.patch_path = cls.repo_root / PATCH_REL_PATH
        raw = cls.patch_path.read_bytes()
        cls.raw_bytes = raw
        cls.data = json.loads(raw.decode("utf-8"))

    def test_utf8_no_bom_and_schema(self) -> None:
        self.assertFalse(self.raw_bytes.startswith(b"\xef\xbb\xbf"))
        self.assertEqual(self.data.get("schema_version"), 1)
        self.assertEqual(self.data.get("game_id"), "GVFJ08")
        self.assertEqual(self.data.get("patch_id"), EXPECTED_PATCH_ID)
        self.assertEqual(self.data.get("entry_count"), EXPECTED_COUNT)
        self.assertIsInstance(self.data.get("entries"), dict)
        self.assertEqual(len(self.data["entries"]), EXPECTED_COUNT)

    def test_key_prefix_and_symmetry(self) -> None:
        for key, val in self.data["entries"].items():
            self.assertTrue(key.startswith(EXPECTED_PREFIX), f"Bad prefix: {key}")
            for lang in ("zh_CN", "en_US", "ja_JP"):
                self.assertIn(lang, val, f"Missing {lang} in {key}")
                self.assertIsInstance(val[lang], str)
                self.assertTrue(val[lang].strip(), f"Empty {lang} in {key}")
            self.assertIn(val.get("palette"), VALID_PALETTES, f"Bad palette in {key}")
            self.assertEqual(val.get("page_tag"), "04", f"Bad page_tag in {key}")
            self.assertIn(val.get("scope"), VALID_SCOPES, f"Bad scope in {key}")

    def test_page_col_limits_and_printf_safety(self) -> None:
        for key, val in self.data["entries"].items():
            for lang in ("zh_CN", "en_US", "ja_JP"):
                txt = val[lang]
                self.assertIsNone(
                    PRINTF_HAZARD_RE.search(txt),
                    f"Accidental printf pattern in {key}.{lang}: {txt}",
                )
                for idx, page in enumerate(txt.split("<04>")):
                    self.assertLessEqual(
                        display_cols(page),
                        160,
                        f"Page {idx} overflow in {key}.{lang}",
                    )

    def test_glossary_and_cjk_punctuation(self) -> None:
        for key, val in self.data["entries"].items():
            for lang in ("zh_CN", "en_US", "ja_JP"):
                txt = val[lang]
                for pat, langs in GLOSSARY_FORBIDDEN:
                    if lang in langs:
                        self.assertIsNone(pat.search(txt), f"Glossary rule violation in {key}.{lang}")
                if lang in ("zh_CN", "ja_JP"):
                    scrubbed = SAFE_ASCII_RE.sub("", txt)
                    self.assertIsNone(
                        HALFWIDTH_CJK_RE.search(scrubbed),
                        f"Halfwidth punctuation near CJK in {key}.{lang}: {txt}",
                    )

    def test_base_locale_merge_compatibility(self) -> None:
        base_path = self.repo_root / BASE_ZH_REL_PATH
        if not base_path.is_file():
            return
        base_data = json.loads(base_path.read_text(encoding="utf-8"))
        base_entries = base_data.get("entries", base_data)
        for key, val in self.data["entries"].items():
            if key in base_entries:
                existing = base_entries[key]
                existing_txt = existing["text"] if isinstance(existing, dict) and "text" in existing else existing
                self.assertEqual(existing_txt, val["zh_CN"])


if __name__ == "__main__":
    unittest.main()

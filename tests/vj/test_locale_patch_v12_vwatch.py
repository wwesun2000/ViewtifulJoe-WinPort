#!/usr/bin/env python3
"""Idempotent unit tests for assets/locales/patches/vj_patch_v12_vwatch_combat_ui.json."""
from __future__ import annotations

import json
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PATCH_PATH = ROOT / "assets" / "locales" / "patches" / "vj_patch_v12_vwatch_combat_ui.json"

VALID_PALETTES = {"DialogueWhite", "HeroRed", "VfxGold", "AlertYellow", "SystemCyan"}
VALID_SCOPES = {"StoryDialogue", "FunctionalMenu", "SystemPrompt", "StylizedArtSkip"}
HEX_FALLBACK_RE = re.compile(r"^(?:sprite:)?0[xX][0-9A-Fa-f]+$")
PRINTF_ARTIFACT_RE = re.compile(r"%\s+[a-zA-Z]")
CJK_RANGE = r"\u3040-\u30ff\u3400-\u9fff"
HALFWIDTH_IN_CJK_RE = re.compile(
    rf"(?:[{CJK_RANGE}][,?!;:](?![0-9])|(?<![A-Za-z0-9])[,?!;:][{CJK_RANGE}])"
)
SAFE_ASCII_RE = re.compile(r"(?:VIEWTIFUL!|AWESOME!|COOL!|AMAZING!|GOOD!|K\.O\.!|4:3|16:9|21:9|<04>)")

GLOSSARY_FORBIDDEN = (
    (re.compile(r"\b(?:vfx|Vfx|V\.F\.X\.?)\b"), {"zh_CN", "en_US", "ja_JP"}, "Use uppercase VFX"),
    (re.compile(r"\b(?:Viewtifull|Veautiful|Beautifull)\b", re.IGNORECASE), {"zh_CN", "en_US", "ja_JP"}, "Misspelled Viewtiful"),
    (re.compile(r"\b(?:mach\s+speed|MACH\s+speed|Mach\s+speed)\b"), {"zh_CN", "en_US"}, "Use canonical Mach Speed"),
    (re.compile(r"(?:蓝船长|蓝色队长)"), {"zh_CN"}, "Use canonical 蓝队长"),
    (re.compile(r"(?:西尔维亚|席尔薇娅|希尔薇亚)"), {"zh_CN"}, "Use canonical 希尔维娅"),
    (re.compile(r"\bCapt\.\s*Blue\b", re.IGNORECASE), {"en_US"}, "Use canonical Captain Blue"),
    (re.compile(r"\b6\s*Majin\b", re.IGNORECASE), {"en_US"}, "Use canonical Six Majin"),
)


def _display_cols(text: str) -> int:
    return sum(2 if ord(ch) > 0x7F else 1 for ch in text)


class TestLocalePatchV12VWatch(unittest.TestCase):
    def setUp(self) -> None:
        self.data = json.loads(PATCH_PATH.read_text(encoding="utf-8"))

    def test_schema_and_exact_80_key_symmetry(self) -> None:
        self.assertEqual(self.data.get("schema_version"), "1.1.0")
        self.assertEqual(self.data.get("patch_id"), "vj_patch_v12_vwatch_combat_ui")
        entries = self.data.get("entries", {})
        self.assertIsInstance(entries, dict)
        self.assertEqual(len(entries), 80)

        zh_keys = {k for k, v in entries.items() if isinstance(v.get("zh_CN"), str) and v["zh_CN"].strip()}
        en_keys = {k for k, v in entries.items() if isinstance(v.get("en_US"), str) and v["en_US"].strip()}
        ja_keys = {k for k, v in entries.items() if isinstance(v.get("ja_JP"), str) and v["ja_JP"].strip()}
        self.assertEqual(len(zh_keys), 80)
        self.assertEqual(zh_keys, en_keys)
        self.assertEqual(zh_keys, ja_keys)

    def test_glossary_punctuation_and_pagination_compliance(self) -> None:
        entries = self.data["entries"]
        for key, item in entries.items():
            self.assertIn(item["palette"], VALID_PALETTES, msg=key)
            self.assertIn(item["scope"], VALID_SCOPES, msg=key)
            self.assertEqual(item["page_tag"], "04", msg=key)
            for lang in ("zh_CN", "en_US", "ja_JP"):
                txt = item[lang]
                self.assertFalse(HEX_FALLBACK_RE.match(txt.strip()), msg=f"{key}:{lang} hex fallback")
                self.assertIsNone(PRINTF_ARTIFACT_RE.search(txt), msg=f"{key}:{lang} printf artifact")
                for page in txt.split("<04>"):
                    self.assertLessEqual(_display_cols(page), 160, msg=f"{key}:{lang} page overflow")
                for rx, langs, reason in GLOSSARY_FORBIDDEN:
                    if lang in langs:
                        self.assertIsNone(rx.search(txt), msg=f"{key}:{lang} glossary violation: {reason}")
                if lang in ("zh_CN", "ja_JP"):
                    sanitized = SAFE_ASCII_RE.sub("", txt)
                    self.assertIsNone(HALFWIDTH_IN_CJK_RE.search(sanitized), msg=f"{key}:{lang} halfwidth punctuation in CJK: {txt}")

    def test_patch_matches_all_three_merged_dictionaries(self) -> None:
        for lang in ("zh_CN", "en_US", "ja_JP"):
            locale = json.loads((PATCH_PATH.parents[1] / f"{lang}.json").read_text(encoding="utf-8"))
            for key, item in self.data["entries"].items():
                expected = {"text": item[lang], **{k: item[k] for k in ("palette", "page_tag", "scope")}}
                self.assertEqual(locale["entries"].get(key), expected, msg=f"{lang}:{key}")


if __name__ == "__main__":
    unittest.main()

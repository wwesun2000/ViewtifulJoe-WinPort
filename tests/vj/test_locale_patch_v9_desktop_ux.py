#!/usr/bin/env python3
"""Idempotent validation tests for assets/locales/patches/vj_patch_v9_desktop_ux_credits.json."""
from __future__ import annotations

import json
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PATCH_PATH = ROOT / "assets" / "locales" / "patches" / "vj_patch_v9_desktop_ux_credits.json"

VALID_PALETTES = {
    "DialogueWhite",
    "HeroRed",
    "VfxGold",
    "AlertYellow",
    "SystemCyan",
    "OutlineBlack",
    "ShadowDark",
}
VALID_SCOPES = {"StoryDialogue", "FunctionalMenu", "SystemPrompt"}
PRINTF_TRAP_RE = re.compile(r"%\s+[A-Za-z]")
HALFWIDTH_ADJ_CJK_RE = re.compile(r"[\u4e00-\u9fff\u3040-\u30ff][,.!?;:()]|[,.!?;:()][\u4e00-\u9fff\u3040-\u30ff]")


def _display_cols(text: str) -> int:
    cols = 0
    for ch in text:
        cols += 2 if ord(ch) > 0x7F else 1
    return cols


class TestLocalePatchV9DesktopUx(unittest.TestCase):
    def test_schema_hygiene_and_60_symmetric_entries(self) -> None:
        raw = PATCH_PATH.read_bytes()
        self.assertFalse(raw.startswith(b"\xef\xbb\xbf"), "UTF-8 BOM forbidden")
        data = json.loads(raw.decode("utf-8"))

        self.assertEqual(data.get("schema_version"), "1.1.0")
        self.assertEqual(data.get("patch_id"), "vj_patch_v9_desktop_ux_credits")
        entries = data.get("entries")
        self.assertIsInstance(entries, dict)
        self.assertEqual(len(entries), 60)

        captain_blue_canonical_seen = False
        for key, val in entries.items():
            self.assertTrue(key.startswith("VJV9_UX_"), f"Key must use VJV9_UX_ prefix: {key}")
            self.assertIn(val["palette"], VALID_PALETTES)
            self.assertEqual(val["page_tag"], "04")
            self.assertIn(val["scope"], VALID_SCOPES)
            for lang in ("zh_CN", "en_US", "ja_JP"):
                txt = val[lang]
                self.assertIsInstance(txt, str)
                self.assertTrue(txt.strip())
                self.assertNotIn("蓝色队长", txt, "Must use canonical term 蓝队长")
                if "蓝队长" in txt:
                    captain_blue_canonical_seen = True
                self.assertIsNone(PRINTF_TRAP_RE.search(txt), f"Printf trap in {key}.{lang}")
                self.assertIsNone(HALFWIDTH_ADJ_CJK_RE.search(txt), f"Halfwidth punct adjacent to CJK in {key}.{lang}")
                for page in txt.split("<04>"):
                    self.assertLessEqual(_display_cols(page), 160, f"Page exceeds 160 cols in {key}.{lang}")
        self.assertTrue(captain_blue_canonical_seen)

    def test_idempotent_with_merged_locales_if_present(self) -> None:
        """Passes both before and after scripts/merge_locale_patch.py runs."""
        data = json.loads(PATCH_PATH.read_text(encoding="utf-8"))
        entries = data["entries"]
        for lang in ("zh_CN", "en_US", "ja_JP"):
            locale_file = ROOT / "assets" / "locales" / f"{lang}.json"
            if not locale_file.is_file():
                continue
            merged = json.loads(locale_file.read_text(encoding="utf-8"))
            # If already merged, verify values match cleanly; if unmerged, still passes
            present_keys = [k for k in entries if k in merged]
            if present_keys:
                for k in present_keys:
                    if isinstance(merged[k], str):
                        self.assertEqual(merged[k], entries[k][lang])


if __name__ == "__main__":
    unittest.main()

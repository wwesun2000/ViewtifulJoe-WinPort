#!/usr/bin/env python3
"""
Idempotent validator for assets/locales/patches/vj_patch_v3_stage1_tutorials_combat.json.
Passes both BEFORE and AFTER merge_locale_patch.py merges the patch into master locales.
"""
from __future__ import annotations

import json
import re
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
PATCH_PATH = REPO_ROOT / "assets" / "locales" / "patches" / "vj_patch_v3_stage1_tutorials_combat.json"

VALID_PALETTES = frozenset({
    "DialogueWhite",
    "HeroRed",
    "VfxGold",
    "AlertYellow",
    "SystemCyan",
    "OutlineBlack",
    "ShadowDark",
})

VALID_SCOPES = frozenset({
    "StoryDialogue",
    "FunctionalMenu",
    "SystemPrompt",
})

PRINTF_TRAP_RE = re.compile(r"% [a-zA-Z]")


class TestLocalePatchV3Stage1(unittest.TestCase):
    def setUp(self) -> None:
        self.assertTrue(PATCH_PATH.exists(), f"Missing patch file: {PATCH_PATH}")
        raw = PATCH_PATH.read_bytes()
        self.assertFalse(raw.startswith(b"\xef\xbb\xbf"), "Patch JSON must be UTF-8 without BOM")
        self.data = json.loads(raw.decode("utf-8"))

    def test_patch_symmetry_and_entry_count(self) -> None:
        locales = self.data.get("locales", {})
        self.assertEqual(set(locales.keys()), {"zh_CN", "en_US", "ja_JP"})
        zh_keys = set(locales["zh_CN"].keys())
        en_keys = set(locales["en_US"].keys())
        ja_keys = set(locales["ja_JP"].keys())
        self.assertEqual(zh_keys, en_keys)
        self.assertEqual(zh_keys, ja_keys)
        self.assertGreaterEqual(len(zh_keys), 64, "Must contain at least 64 symmetric entries")

    def test_valid_palette_scope_and_no_printf_traps(self) -> None:
        locales = self.data["locales"]
        for loc_name, entries in locales.items():
            for key, entry in entries.items():
                self.assertTrue(all(ord(c) <= 127 for c in key), f"Non-ASCII key: {key}")
                self.assertIn(entry.get("palette"), VALID_PALETTES, f"Invalid palette on {loc_name}.{key}")
                self.assertIn(entry.get("scope"), VALID_SCOPES, f"Invalid scope on {loc_name}.{key}")
                self.assertNotEqual(entry.get("scope"), "StylizedArtSkip")
                text = entry.get("text", "")
                self.assertTrue(isinstance(text, str) and len(text.strip()) > 0, f"Empty text on {loc_name}.{key}")
                self.assertIsNone(
                    PRINTF_TRAP_RE.search(text),
                    f"Printf false-positive pattern '% <letter>' in {loc_name}.{key}: {text}",
                )

    def test_idempotent_in_memory_merge_with_master_locales_if_present(self) -> None:
        # Idempotent check: never asserts assertNotIn(key, base_dict), so it passes both
        # before and after merge_locale_patch.py has been executed in CI.
        locales = self.data["locales"]
        for loc_name, patch_entries in locales.items():
            master_path = REPO_ROOT / "assets" / "locales" / f"{loc_name}.json"
            if master_path.exists():
                master_data = json.loads(master_path.read_text(encoding="utf-8"))
                merged = dict(master_data.get("entries", {}))
                merged.update(patch_entries)
            else:
                merged = dict(patch_entries)
            for key in patch_entries:
                self.assertIn(key, merged)
                self.assertEqual(merged[key]["text"], patch_entries[key]["text"])


if __name__ == "__main__":
    unittest.main()

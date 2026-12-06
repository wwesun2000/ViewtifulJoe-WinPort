#!/usr/bin/env python3
"""Unit tests for assets/ui/vj_launcher_shortcut_map.json (DEC-004 static UI compliance)."""

from __future__ import annotations

import json
import re
import unittest
from pathlib import Path
from typing import Any

REPO_ROOT = Path(__file__).resolve().parents[2]
SHORTCUT_MAP_PATH = REPO_ROOT / "assets" / "ui" / "vj_launcher_shortcut_map.json"
THEME_TOKENS_PATH = REPO_ROOT / "assets" / "ui" / "vj_launcher_theme_comic_tokens.json"

REQUIRED_LOCALES = ("zh_CN", "en_US", "ja_JP")
BANNED_MOTION_TOKENS = (
    "settimer",
    "killtimer",
    "wm_timer",
    "animatewindow",
    "alphablend",
    "timesetevent",
    "easing",
    "keyframe",
    "animation_ms",
    "transition_ms",
    "timer_ms",
)
PRINTF_SPACE_RE = re.compile(r"%\s+[A-Za-z]")


def _collect_all_keys_and_strings(node: Any) -> tuple[list[str], list[str]]:
    keys: list[str] = []
    strings: list[str] = []
    if isinstance(node, dict):
        for k, v in node.items():
            keys.append(str(k))
            ck, cs = _collect_all_keys_and_strings(v)
            keys.extend(ck)
            strings.extend(cs)
    elif isinstance(node, list):
        for item in node:
            ck, cs = _collect_all_keys_and_strings(item)
            keys.extend(ck)
            strings.extend(cs)
    elif isinstance(node, str):
        strings.append(node)
    return keys, strings


class TestLauncherShortcutMap(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.raw_bytes = SHORTCUT_MAP_PATH.read_bytes()
        cls.data = json.loads(cls.raw_bytes.decode("utf-8"))

    def test_utf8_no_bom_and_top_level_schema(self) -> None:
        self.assertFalse(self.raw_bytes.startswith(b"\xef\xbb\xbf"), "JSON must be UTF-8 without BOM")
        self.assertEqual(self.data.get("decision_policy"), "DEC-004_ZERO_MOTION_STATIC_ONLY")
        self.assertIs(self.data.get("motion_enabled"), False)
        self.assertIs(self.data.get("zero_motion_enforced"), True)
        self.assertIsInstance(self.data.get("shortcuts"), list)
        self.assertIsInstance(self.data.get("focus_navigation"), list)
        self.assertIsInstance(self.data.get("accessibility"), dict)

    def test_required_core_shortcuts_and_navigation_present(self) -> None:
        combos = {item["combo"] for item in self.data["shortcuts"]}
        for required in ("Ctrl+S", "F5", "Esc", "Enter", "Space"):
            self.assertIn(required, combos, f"Missing core shortcut: {required}")

        nav_combos = {item["combo"] for item in self.data["focus_navigation"]}
        for required in ("Tab", "Shift+Tab", "Up", "Down", "Left", "Right", "Home", "End"):
            self.assertIn(required, nav_combos, f"Missing focus navigation key: {required}")

    def test_zero_duplicate_ids_or_key_bindings(self) -> None:
        all_entries = list(self.data["shortcuts"]) + list(self.data["focus_navigation"])
        seen_ids: set[str] = set()
        seen_bindings: set[tuple[tuple[str, ...], str]] = set()
        for entry in all_entries:
            eid = entry["id"]
            self.assertNotIn(eid, seen_ids, f"Duplicate entry id: {eid}")
            seen_ids.add(eid)

            mods = tuple(sorted(m.lower() for m in entry["modifiers"]))
            key_norm = entry["key"].upper()
            binding = (mods, key_norm)
            self.assertNotIn(binding, seen_bindings, f"Duplicate shortcut binding: {entry['combo']}")
            seen_bindings.add(binding)

            self.assertRegex(entry["vk_code"], r"^0x[0-9A-Fa-f]{2}$")

    def test_zero_timer_or_animation_keys_dec004(self) -> None:
        keys, strings = _collect_all_keys_and_strings(self.data)
        for token in BANNED_MOTION_TOKENS:
            for k in keys:
                self.assertNotIn(token, k.lower(), f"DEC-004 banned motion key token '{token}' in '{k}'")
            for s in strings:
                self.assertNotIn(token, s.lower(), f"DEC-004 banned motion value token '{token}' in '{s}'")

    def test_trilingual_descriptions_and_no_printf_hazards(self) -> None:
        all_entries = list(self.data["shortcuts"]) + list(self.data["focus_navigation"])
        self.assertGreaterEqual(len(all_entries), 14)
        for entry in all_entries:
            desc = entry.get("description")
            self.assertIsInstance(desc, dict)
            for loc in REQUIRED_LOCALES:
                text = desc.get(loc, "")
                self.assertIsInstance(text, str)
                self.assertTrue(text.strip(), f"Empty {loc} description for {entry['id']}")
                self.assertIsNone(
                    PRINTF_SPACE_RE.search(text),
                    f"Printf space hazard in {entry['id']}.{loc}: {text}",
                )

    def test_alignment_with_comic_theme_tokens_if_present(self) -> None:
        if not THEME_TOKENS_PATH.is_file():
            return
        tokens = json.loads(THEME_TOKENS_PATH.read_text(encoding="utf-8"))
        self.assertEqual(self.data["canvas"]["width"], tokens["canvas"]["width"])
        self.assertEqual(self.data["canvas"]["height"], tokens["canvas"]["height"])
        self.assertIn(self.data["accessibility"]["high_contrast_theme_id"], tokens["themes"])


if __name__ == "__main__":
    unittest.main()

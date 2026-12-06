#!/usr/bin/env python3
"""Unit tests for assets/l10n/vj_vfx_subtitle_cues_ep1_3.json."""

from __future__ import annotations

import json
import unittest
from collections import defaultdict
from pathlib import Path

MANIFEST_REL_PATH = Path("assets/l10n/vj_vfx_subtitle_cues_ep1_3.json")
VALID_PALETTES = {"DialogueWhite", "HeroRed", "VfxGold", "AlertYellow", "SystemCyan"}


def find_repo_root() -> Path:
    here = Path(__file__).resolve()
    for parent in [here.parent, *here.parents]:
        if (parent / MANIFEST_REL_PATH).is_file():
            return parent
    return Path.cwd()


class TestVfxSubtitleCuesEp13(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.path = find_repo_root() / MANIFEST_REL_PATH
        cls.raw = cls.path.read_bytes()
        cls.data = json.loads(cls.raw.decode("utf-8"))

    def test_schema_and_minimum_count(self) -> None:
        self.assertFalse(self.raw.startswith(b"\xef\xbb\xbf"))
        self.assertEqual(self.data.get("schema_version"), 1)
        self.assertEqual(self.data.get("game_id"), "GVFJ08")
        cues = self.data.get("cues", [])
        self.assertGreaterEqual(len(cues), 36)
        self.assertEqual(self.data.get("cue_count"), len(cues))

    def test_episodes_fields_and_monotonic_non_overlapping(self) -> None:
        by_scene = defaultdict(list)
        episodes_seen = set()
        for cue in self.data["cues"]:
            ep = cue["episode"]
            self.assertIn(ep, (1, 2, 3))
            episodes_seen.add(ep)
            self.assertIsInstance(cue["scene_tag"], str)
            self.assertTrue(cue["scene_tag"].strip())
            self.assertIsInstance(cue["start_frame"], int)
            self.assertIsInstance(cue["end_frame"], int)
            self.assertLess(cue["start_frame"], cue["end_frame"])
            self.assertIn(cue["palette"], VALID_PALETTES)
            self.assertIsInstance(cue["speaker"], str)
            self.assertTrue(cue["speaker"].strip())
            self.assertIsInstance(cue["locale_key"], str)
            self.assertTrue(cue["locale_key"].startswith(f"W4_EP{ep}_"))
            self.assertIsInstance(cue["force_43_safe_box"], bool)
            by_scene[cue["scene_tag"]].append(cue)

        self.assertEqual(episodes_seen, {1, 2, 3})
        for scene, scues in by_scene.items():
            prev_end = -1
            for c in scues:
                self.assertGreaterEqual(
                    c["start_frame"],
                    prev_end,
                    f"Overlapping or unsorted cues in {scene}: {c}",
                )
                prev_end = c["end_frame"]


if __name__ == "__main__":
    unittest.main()

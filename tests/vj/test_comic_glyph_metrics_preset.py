#!/usr/bin/env python3
"""Unit tests for assets/l10n/vj_comic_glyph_metrics_preset.json."""

from __future__ import annotations

import json
import unittest
from pathlib import Path

PRESET_REL_PATH = Path("assets/l10n/vj_comic_glyph_metrics_preset.json")
EXPECTED_PALETTE = {
    "DialogueWhite": "#FFFDF8FF",
    "HeroRed":       "#E62117FF",
    "VfxGold":       "#FFD21EFF",
    "AlertYellow":   "#FFE94AFF",
    "SystemCyan":    "#4CE8FFFF",
    "OutlineBlack":  "#101014FF",
    "ShadowDark":    "#000000D9",
}
EXPECTED_LOCALES = ("zh_CN", "en_US", "ja_JP")


def find_repo_root() -> Path:
    here = Path(__file__).resolve()
    for parent in [here.parent, *here.parents]:
        if (parent / PRESET_REL_PATH).is_file():
            return parent
    return Path.cwd()


class TestComicGlyphMetricsPreset(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.path = find_repo_root() / PRESET_REL_PATH
        cls.raw = cls.path.read_bytes()
        cls.data = json.loads(cls.raw.decode("utf-8"))

    def test_utf8_no_bom_and_schema(self) -> None:
        self.assertFalse(self.raw.startswith(b"\xef\xbb\xbf"))
        self.assertEqual(self.data.get("schema_version"), 1)
        self.assertEqual(self.data.get("game_id"), "GVFJ08")
        self.assertEqual(self.data.get("palette_tokens"), EXPECTED_PALETTE)

    def test_six_scale_tiers_and_three_locales(self) -> None:
        tiers = self.data.get("scale_tiers", {})
        self.assertEqual(len(tiers), 6)
        prev_px = {loc: 0 for loc in EXPECTED_LOCALES}
        for scale in range(1, 7):
            key = f"{scale}x"
            self.assertIn(key, tiers)
            t = tiers[key]
            self.assertEqual(t["internal_scale"], scale)
            self.assertEqual(t["efb_width"], 640 * scale)
            self.assertEqual(t["efb_height"], 528 * scale)
            self.assertIn(t["atlas_page_size_px"], (1024, 2048, 4096))
            locs = t["locales"]
            for loc in EXPECTED_LOCALES:
                self.assertIn(loc, locs)
                m = locs[loc]
                self.assertGreater(m["pixel_height"], prev_px[loc])
                prev_px[loc] = m["pixel_height"]
                self.assertGreater(m["ink_outline_px"], 0)
                self.assertGreater(m["shadow_offset_x_px"], 0)
                self.assertGreater(m["shadow_offset_y_px"], 0)
                # Ensure stroke never swallows glyph interior and padding clears outline + shadow
                self.assertLess(m["ink_outline_px"] * 2, m["pixel_height"])
                self.assertGreaterEqual(
                    m["cell_padding_px"],
                    m["ink_outline_px"] + max(m["shadow_offset_x_px"], m["shadow_offset_y_px"]),
                )
                self.assertGreaterEqual(m["line_height_multiplier"], 1.15)
                self.assertLessEqual(m["line_height_multiplier"], 1.50)
                self.assertEqual(m["outline_token"], "OutlineBlack")
                self.assertEqual(m["shadow_token"], "ShadowDark")


if __name__ == "__main__":
    unittest.main()

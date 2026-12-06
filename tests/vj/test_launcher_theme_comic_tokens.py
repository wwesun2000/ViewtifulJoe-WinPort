import json
import re
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
THEME_PATH = REPO_ROOT / "assets" / "ui" / "vj_launcher_theme_comic_tokens.json"

RGBA_HEX_RE = re.compile(r"^#[0-9A-F]{8}$")
FORBIDDEN_MOTION_KEYS = (
    "duration_ms",
    "easing",
    "timer",
    "animation",
    "transition",
    "keyframe",
    "settimer",
    "killtimer",
    "wm_timer",
    "animatewindow",
    "alphablend",
    "timesetevent",
)


def _srgb_channel(byte_val: int) -> float:
    c = byte_val / 255.0
    return c / 12.92 if c <= 0.03928 else ((c + 0.055) / 1.055) ** 2.4


def _relative_luminance(rgba_hex: str) -> float:
    r = int(rgba_hex[1:3], 16)
    g = int(rgba_hex[3:5], 16)
    b = int(rgba_hex[5:7], 16)
    return 0.2126 * _srgb_channel(r) + 0.7152 * _srgb_channel(g) + 0.0722 * _srgb_channel(b)


def _contrast_ratio(fg_hex: str, bg_hex: str) -> float:
    l1 = _relative_luminance(fg_hex)
    l2 = _relative_luminance(bg_hex)
    lighter = max(l1, l2)
    darker = min(l1, l2)
    return (lighter + 0.05) / (darker + 0.05)


def _walk_keys(obj):
    if isinstance(obj, dict):
        for k, v in obj.items():
            yield k
            yield from _walk_keys(v)
    elif isinstance(obj, list):
        for item in obj:
            yield from _walk_keys(item)


class TestLauncherThemeComicTokens(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        raw = THEME_PATH.read_bytes()
        if raw.startswith(b"\xef\xbb\xbf"):
            raise AssertionError("JSON file must be UTF-8 without BOM")
        cls.data = json.loads(raw.decode("utf-8"))

    def test_dec004_zero_motion_enforced(self):
        self.assertIs(self.data.get("motion_enabled"), False)
        self.assertIs(self.data.get("zero_motion_enforced"), True)
        self.assertEqual(self.data.get("decision_policy"), "DEC-004_ZERO_MOTION_STATIC_ONLY")
        for key in _walk_keys(self.data):
            low = key.lower()
            for banned in FORBIDDEN_MOTION_KEYS:
                self.assertNotIn(
                    banned,
                    low,
                    f"Forbidden motion/animation key detected under DEC-004: {key}",
                )

    def test_valid_rgba_hex_and_wcag_contrast(self):
        themes = self.data["themes"]
        self.assertIn("comic_crimson_gold_cyan", themes)
        self.assertIn("high_contrast_comic", themes)

        for theme_name, theme in themes.items():
            for swatch_name, hex_val in theme["swatches"].items():
                self.assertRegex(
                    hex_val,
                    RGBA_HEX_RE,
                    f"{theme_name}.swatches.{swatch_name} invalid RGBA hex: {hex_val}",
                )
            min_ratio = 7.0 if theme_name == "high_contrast_comic" else 4.5
            for state_name, state in theme["interaction_states"].items():
                for field in ("bg", "border", "text"):
                    self.assertRegex(
                        state[field],
                        RGBA_HEX_RE,
                        f"{theme_name}.interaction_states.{state_name}.{field} invalid RGBA hex",
                    )
                ratio = _contrast_ratio(state["text"], state["bg"])
                self.assertGreaterEqual(
                    ratio,
                    min_ratio,
                    f"{theme_name}.{state_name} WCAG contrast {ratio:.2f} < {min_ratio}",
                )

    def test_thick_ink_borders_and_static_coordinates(self):
        borders = self.data["ink_borders"]
        self.assertGreaterEqual(borders["default_border_px"], 2)
        self.assertGreaterEqual(borders["panel_border_px"], 2)
        self.assertGreaterEqual(borders["primary_cta_border_px"], 3)
        self.assertGreaterEqual(borders["hard_shadow_offset_px"], 2)

        canvas_w = self.data["canvas"]["width"]
        canvas_h = self.data["canvas"]["height"]
        layout = self.data["static_layout"]
        self.assertGreaterEqual(len(layout["zones"]), 3)
        self.assertGreaterEqual(len(layout["panels"]), 2)
        self.assertGreaterEqual(len(layout["controls"]), 20)

        for group in ("zones", "panels", "controls"):
            for item in layout[group]:
                self.assertGreaterEqual(item["x"], 0)
                self.assertGreaterEqual(item["y"], 0)
                self.assertGreater(item["w"], 0)
                self.assertGreater(item["h"], 0)
                self.assertLessEqual(item["x"] + item["w"], canvas_w)
                self.assertLessEqual(item["y"] + item["h"], canvas_h)


if __name__ == "__main__":
    unittest.main()

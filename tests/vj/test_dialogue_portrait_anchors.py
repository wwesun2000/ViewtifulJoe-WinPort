"""Unit tests for assets/l10n/vj_dialogue_portrait_anchors.json.

Verifies UTF-8 (no BOM), schema completeness across all 9 required speakers
and all 3 aspect ratios (4:3, 16:9, 21:9), strict containment within safe
bounds, and zero portrait/speech-box overlap (including exclusion padding).
"""

import json
import pathlib
import unittest


EXPECTED_SPEAKERS = (
    "joe",
    "silvia",
    "captain_blue",
    "charles_iii",
    "hulk_davidson",
    "gran_bruce",
    "another_joe",
    "fire_leo",
    "king_blue",
)

EXPECTED_ASPECTS = ("4:3", "16:9", "21:9")


def rects_overlap(a: dict, b: dict) -> bool:
    ax0, ay0 = float(a["x"]), float(a["y"])
    ax1, ay1 = ax0 + float(a["width"]), ay0 + float(a["height"])
    bx0, by0 = float(b["x"]), float(b["y"])
    bx1, by1 = bx0 + float(b["width"]), by0 + float(b["height"])
    return (ax0 < bx1) and (ax1 > bx0) and (ay0 < by1) and (ay1 > by0)


def inflate_rect(rect: dict, pad: float) -> dict:
    return {
        "x": float(rect["x"]) - pad,
        "y": float(rect["y"]) - pad,
        "width": float(rect["width"]) + 2.0 * pad,
        "height": float(rect["height"]) + 2.0 * pad,
    }


def rect_within_bounds(rect: dict, bounds: dict) -> bool:
    rx0, ry0 = float(rect["x"]), float(rect["y"])
    rx1, ry1 = rx0 + float(rect["width"]), ry0 + float(rect["height"])
    bx0, by0 = float(bounds["x"]), float(bounds["y"])
    bx1, by1 = bx0 + float(bounds["width"]), by0 + float(bounds["height"])
    return (rx0 >= bx0) and (ry0 >= by0) and (rx1 <= bx1) and (ry1 <= by1)


class DialoguePortraitAnchorsTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        repo_root = pathlib.Path(__file__).resolve().parents[2]
        cls.asset_path = repo_root / "assets" / "l10n" / "vj_dialogue_portrait_anchors.json"
        cls.raw_bytes = cls.asset_path.read_bytes()
        cls.data = json.loads(cls.raw_bytes.decode("utf-8"))

    def test_utf8_no_bom_and_top_level_metadata(self) -> None:
        self.assertFalse(self.raw_bytes.startswith(b"\xef\xbb\xbf"), "JSON must be UTF-8 without BOM")
        self.assertEqual(self.data.get("schema_version"), 1)
        self.assertEqual(self.data.get("game_id"), "GVFJ08")
        self.assertEqual(float(self.data.get("logical_canvas_height", 0.0)), 480.0)
        self.assertEqual(self.data.get("speaker_count"), len(EXPECTED_SPEAKERS))

    def test_all_three_aspect_safe_bounds_valid(self) -> None:
        safe_bounds = self.data["aspect_safe_bounds"]
        for aspect in EXPECTED_ASPECTS:
            self.assertIn(aspect, safe_bounds)
            sb = safe_bounds[aspect]
            self.assertEqual(float(sb["canvas_h"]), 480.0)
            self.assertAlmostEqual(
                float(sb["x"]) + float(sb["width"]) + float(sb["margin_right"]),
                float(sb["canvas_w"]),
                places=3,
            )
            self.assertAlmostEqual(
                float(sb["y"]) + float(sb["height"]) + float(sb["margin_bottom"]),
                float(sb["canvas_h"]),
                places=3,
            )

    def test_all_nine_speakers_present_with_trilingual_names(self) -> None:
        speakers = self.data["speakers"]
        self.assertEqual(len(speakers), len(EXPECTED_SPEAKERS))
        for key in EXPECTED_SPEAKERS:
            self.assertIn(key, speakers)
            entry = speakers[key]
            self.assertTrue(entry["display_name_en"])
            self.assertTrue(entry["display_name_zh"])
            self.assertTrue(entry["display_name_ja"])
            self.assertIn(entry["default_side"], ("Left", "Right"))

    def test_zero_overlap_and_safe_zone_containment_across_all_aspects(self) -> None:
        safe_bounds = self.data["aspect_safe_bounds"]
        speakers = self.data["speakers"]
        for speaker_key in EXPECTED_SPEAKERS:
            anchors = speakers[speaker_key]["anchors"]
            for aspect in EXPECTED_ASPECTS:
                self.assertIn(aspect, anchors, f"{speaker_key} missing aspect {aspect}")
                sb = safe_bounds[aspect]
                cfg = anchors[aspect]

                left_ex = cfg["left_portrait_exclusion"]
                right_ex = cfg["right_portrait_exclusion"]
                box_left = cfg["speech_box_when_left"]
                box_right = cfg["speech_box_when_right"]

                self.assertEqual(left_ex["side"], "Left")
                self.assertEqual(right_ex["side"], "Right")
                self.assertGreaterEqual(float(left_ex["padding_px"]), 12.0)
                self.assertGreaterEqual(float(right_ex["padding_px"]), 12.0)

                # Portraits and speech boxes must sit strictly inside the aspect safe bounds.
                self.assertTrue(
                    rect_within_bounds(left_ex["rect"], sb),
                    f"{speaker_key} {aspect} left portrait exceeds safe bounds",
                )
                self.assertTrue(
                    rect_within_bounds(right_ex["rect"], sb),
                    f"{speaker_key} {aspect} right portrait exceeds safe bounds",
                )
                self.assertTrue(
                    rect_within_bounds(box_left, sb),
                    f"{speaker_key} {aspect} speech_box_when_left exceeds safe bounds",
                )
                self.assertTrue(
                    rect_within_bounds(box_right, sb),
                    f"{speaker_key} {aspect} speech_box_when_right exceeds safe bounds",
                )

                # Speech boxes must have zero overlap with padded portrait exclusion zones.
                padded_left = inflate_rect(left_ex["rect"], float(left_ex["padding_px"]))
                padded_right = inflate_rect(right_ex["rect"], float(right_ex["padding_px"]))
                self.assertFalse(
                    rects_overlap(box_left, padded_left),
                    f"{speaker_key} {aspect} speech_box_when_left overlaps padded left portrait",
                )
                self.assertFalse(
                    rects_overlap(box_right, padded_right),
                    f"{speaker_key} {aspect} speech_box_when_right overlaps padded right portrait",
                )

                # Speech boxes must remain wide/tall enough for multi-line CJK subtitles.
                self.assertGreaterEqual(float(box_left["width"]), 400.0)
                self.assertGreaterEqual(float(box_right["width"]), 400.0)
                self.assertGreaterEqual(float(box_left["height"]), 110.0)
                self.assertGreaterEqual(float(box_right["height"]), 110.0)


if __name__ == "__main__":
    unittest.main()

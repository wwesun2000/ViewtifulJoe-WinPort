#!/usr/bin/env python3
"""Unit tests for assets/l10n/vj_comic_speech_tail_presets.json."""
from __future__ import annotations

import json
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
PRESET_PATH = REPO_ROOT / "assets" / "l10n" / "vj_comic_speech_tail_presets.json"

REQUIRED_SPEAKERS = ("Joe", "Silvia", "CaptainBlue", "Narrator", "SixMajin")
REQUIRED_ASPECTS = ("16:9", "21:9")
VALID_PALETTE_TOKENS = {
    "DialogueWhite",
    "HeroRed",
    "VfxGold",
    "AlertYellow",
    "SystemCyan",
    "OutlineBlack",
    "ShadowDark",
}
VALID_BUBBLE_KINDS = {"SpeechBubble", "NarratorBox", "BossIntroBanner"}
VALID_PORTRAIT_SIDES = {"None", "Left", "Right"}
VALID_TAIL_DIRS = {"None", "BottomLeft", "BottomRight", "TopLeft", "TopRight"}


def rects_overlap(a: dict, b: dict) -> bool:
    return (
        a["x"] < b["x"] + b["width"]
        and a["x"] + a["width"] > b["x"]
        and a["y"] < b["y"] + b["height"]
        and a["y"] + a["height"] > b["y"]
    )


def test_comic_speech_tail_presets() -> None:
    raw = PRESET_PATH.read_bytes()
    assert not raw.startswith(b"\xef\xbb\xbf"), "UTF-8 BOM is forbidden"
    doc = json.loads(raw.decode("utf-8"))

    assert doc["schema_version"] == 1
    assert doc["game_id"] == "GVFJ08"
    assert doc["logical_canvas_height_px"] == 480.0

    canvases = doc["aspect_canvases"]
    for asp in REQUIRED_ASPECTS:
        assert asp in canvases, f"Missing aspect canvas {asp}"
        assert canvases[asp]["canvas_w"] > 0 and canvases[asp]["canvas_h"] == 480.0

    speakers = doc["speakers"]
    assert set(REQUIRED_SPEAKERS).issubset(set(speakers.keys())), "Missing required speaker presets"

    for sp_name in REQUIRED_SPEAKERS:
        sp = speakers[sp_name]
        assert sp["bubble_kind"] in VALID_BUBBLE_KINDS
        assert sp["portrait_side"] in VALID_PORTRAIT_SIDES
        assert sp["tail_direction"] in VALID_TAIL_DIRS
        assert sp["palette_token"] in VALID_PALETTE_TOKENS
        assert sp["text_palette_token"] in VALID_PALETTE_TOKENS
        assert sp["outline_token"] == "OutlineBlack"
        assert sp["shadow_token"] == "ShadowDark"
        assert sp["max_lines"] >= 1

        pad = sp["padding"]
        assert pad["pad_x_px"] > 0.0
        assert pad["pad_y_px"] > 0.0
        assert pad["portrait_padding_px"] > 0.0

        for lang in ("zh_CN", "en_US", "ja_JP"):
            assert sp["display_name"][lang].strip(), f"Empty display_name.{lang} for {sp_name}"

        anchors = sp["aspect_anchors"]
        for asp in REQUIRED_ASPECTS:
            assert asp in anchors, f"Missing {asp} anchor for {sp_name}"
            cfg = anchors[asp]
            cw = canvases[asp]["canvas_w"]
            ch = canvases[asp]["canvas_h"]
            m = cfg["safe_margins"]
            assert m["left"] > 0.0 and m["right"] > 0.0 and m["top"] > 0.0 and m["bottom"] > 0.0
            assert m["left"] + m["right"] < cw
            assert m["top"] + m["bottom"] < ch

            brect = cfg["bubble_rect"]
            assert brect["width"] > 0.0 and brect["height"] > 0.0
            assert brect["x"] >= m["left"], f"{sp_name} {asp} bubble violates left margin"
            assert brect["x"] + brect["width"] <= cw - m["right"], f"{sp_name} {asp} bubble violates right margin"
            assert brect["y"] >= m["top"], f"{sp_name} {asp} bubble violates top margin"
            assert brect["y"] + brect["height"] <= ch - m["bottom"], f"{sp_name} {asp} bubble violates bottom margin"

            prect = cfg["portrait_rect"]
            if sp["portrait_side"] == "None":
                assert prect is None
            else:
                assert isinstance(prect, dict)
                assert prect["width"] > 0.0 and prect["height"] > 0.0
                assert prect["x"] >= m["left"] and prect["x"] + prect["width"] <= cw - m["right"]
                assert prect["y"] >= m["top"] and prect["y"] + prect["height"] <= ch - m["bottom"]
                assert not rects_overlap(brect, prect), f"{sp_name} {asp} bubble overlaps portrait!"

    print(f"test_comic_speech_tail_presets: PASS ({len(REQUIRED_SPEAKERS)} speakers x {len(REQUIRED_ASPECTS)} aspects verified)")


if __name__ == "__main__":
    test_comic_speech_tail_presets()

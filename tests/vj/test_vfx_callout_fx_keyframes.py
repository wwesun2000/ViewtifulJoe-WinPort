#!/usr/bin/env python3
"""Unit tests for assets/l10n/vj_vfx_callout_fx_keyframes.json (work72)."""

import json
import pathlib
import sys

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
ASSET_PATH = REPO_ROOT / "assets" / "l10n" / "vj_vfx_callout_fx_keyframes.json"

REQUIRED_LABELS = {
    "VIEWTIFUL!",
    "AWESOME!",
    "COOL!",
    "AMAZING!",
    "GOOD!",
    "HENSHIN!",
}

FORBIDDEN_MOTION_TOKENS = (
    "SetTimer",
    "KillTimer",
    "WM_TIMER",
    "AnimateWindow",
    "AlphaBlend",
    "timeSetEvent",
)


def main() -> int:
    raw = ASSET_PATH.read_bytes()
    assert not raw.startswith(b"\xef\xbb\xbf"), "JSON must be UTF-8 without BOM"

    text = raw.decode("utf-8")
    for tok in FORBIDDEN_MOTION_TOKENS:
        assert tok not in text, f"DEC-004 violation: forbidden token {tok}"

    data = json.loads(text)
    assert data["schema_version"] == 1
    assert data["game_id"] == "GVFJ08"
    assert data["dec_004_static"] is True
    assert data["motion_mode"] == "static_non_animated"
    assert data["dec_022_policy"] == "StylizedArtSkip"

    safe_frames = data["safe_frames"]
    for aspect in ("4:3", "16:9", "21:9"):
        assert aspect in safe_frames, f"Missing safe frame {aspect}"
        sf = safe_frames[aspect]
        assert sf["safe_x_min"] < sf["safe_x_max"] <= sf["canvas_width"]
        assert sf["safe_y_min"] < sf["safe_y_max"] <= sf["canvas_height"]

    callouts = data["callouts"]
    assert data["callout_count"] == len(callouts) == 6

    seen_labels = set()
    seen_ids = set()
    for item in callouts:
        cid = item["callout_id"]
        assert cid not in seen_ids, f"Duplicate callout_id: {cid}"
        seen_ids.add(cid)

        label_en = item["label_en_US"]
        seen_labels.add(label_en)
        assert item["label_zh_CN"], f"Empty zh_CN label for {cid}"
        assert item["label_ja_JP"], f"Empty ja_JP label for {cid}"
        assert item["scope"] == "StylizedArtSkip", f"DEC-022 scope mismatch on {cid}"
        assert item["stroke_weight_multiplier"] >= 1.0
        assert item["scale_hint"] >= 1.0

        anchor = item["anchor_norm"]
        assert 0.0 <= anchor["x"] <= 1.0
        assert 0.0 <= anchor["y"] <= 1.0

        bounds = item["static_bounds"]
        for aspect in ("4:3", "16:9", "21:9"):
            b = bounds[aspect]
            sf = safe_frames[aspect]
            assert b["width"] > 0 and b["height"] > 0
            assert b["x"] >= sf["safe_x_min"], f"{cid} {aspect} left overflow"
            assert b["y"] >= sf["safe_y_min"], f"{cid} {aspect} top overflow"
            assert b["x"] + b["width"] <= sf["safe_x_max"], f"{cid} {aspect} right overflow"
            assert b["y"] + b["height"] <= sf["safe_y_max"], f"{cid} {aspect} bottom overflow"

        # Verify 16:9 and 21:9 boxes sit strictly inside the centered 4:3 corridor
        b169 = bounds["16:9"]
        assert b169["x"] >= 160 and (b169["x"] + b169["width"]) <= 1120
        b219 = bounds["21:9"]
        assert b219["x"] >= 560 and (b219["x"] + b219["width"]) <= 2000

    assert seen_labels == REQUIRED_LABELS, f"Expected {REQUIRED_LABELS}, got {seen_labels}"
    print("test_vfx_callout_fx_keyframes: ALL ASSERTIONS PASSED (6 callouts x 3 aspect ratios).")
    return 0


if __name__ == "__main__":
    sys.exit(main())

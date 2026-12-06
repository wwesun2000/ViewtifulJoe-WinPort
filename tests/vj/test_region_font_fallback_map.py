#!/usr/bin/env python3
"""Unit tests for assets/l10n/vj_region_font_fallback_map.json."""
from __future__ import annotations

import json
import re
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
MAP_PATH = REPO_ROOT / "assets" / "l10n" / "vj_region_font_fallback_map.json"

REQUIRED_LOCALES = ("zh_CN", "en_US", "ja_JP")
REQUIRED_RANGES = ("BasicLatin", "CjkUnified", "Hiragana", "Katakana", "ComicPunctuation")
HEX_RE = re.compile(r"^0x[0-9A-Fa-f]{4,6}$")


def test_region_font_fallback_map() -> None:
    raw = MAP_PATH.read_bytes()
    assert not raw.startswith(b"\xef\xbb\xbf"), "UTF-8 BOM is forbidden"
    doc = json.loads(raw.decode("utf-8"))

    assert doc["schema_version"] == 1
    assert doc["game_id"] == "GVFJ08"
    assert doc["map_id"] == "vj_region_font_fallback_map_v1"

    atlas = doc["atlas_defaults"]
    assert atlas["atlas_width"] in (1024, 2048)
    assert atlas["atlas_height"] in (1024, 2048)
    assert atlas["outline_px"] >= 1

    ranges = doc["unicode_ranges"]
    assert set(REQUIRED_RANGES).issubset(set(ranges.keys())), "Missing required Unicode ranges"

    parsed_intervals = []
    for rname, rval in ranges.items():
        s_hex = rval["start_hex"]
        e_hex = rval["end_hex"]
        assert HEX_RE.match(s_hex), f"Invalid start_hex on {rname}: {s_hex}"
        assert HEX_RE.match(e_hex), f"Invalid end_hex on {rname}: {e_hex}"
        start_cp = int(s_hex, 16)
        end_cp = int(e_hex, 16)
        assert 0 <= start_cp <= end_cp <= 0x10FFFF, f"Invalid codepoint span on {rname}"
        parsed_intervals.append((start_cp, end_cp, rname))

    # Verify ranges are strictly ordered and non-overlapping
    for i in range(1, len(parsed_intervals)):
        prev_start, prev_end, prev_name = parsed_intervals[i - 1]
        curr_start, curr_end, curr_name = parsed_intervals[i]
        assert prev_end < curr_start, f"Unicode ranges out of order or overlapping: {prev_name} vs {curr_name}"

    locales = doc["locales"]
    assert set(locales.keys()) == set(REQUIRED_LOCALES), f"Expected exact 3 locales, got {list(locales.keys())}"

    for loc in REQUIRED_LOCALES:
        entry = locales[loc]
        primary = entry["primary_faces"]
        fallback = entry["fallback_faces"]
        assert isinstance(primary, list) and len(primary) >= 2, f"{loc} needs >=2 primary_faces"
        assert isinstance(fallback, list) and len(fallback) >= 2, f"{loc} needs >=2 fallback_faces"
        assert all(isinstance(f, str) and f.strip() for f in primary), f"Empty primary face in {loc}"
        assert all(isinstance(f, str) and f.strip() for f in fallback), f"Empty fallback face in {loc}"
        assert len(set(primary)) == len(primary), f"Duplicate primary face in {loc}"
        assert len(set(fallback)) == len(fallback), f"Duplicate fallback face in {loc}"
        assert entry["font_weight"] >= 700, f"{loc} comic font weight should be bold (>=700)"
        rp = entry["range_priority"]
        assert isinstance(rp, list) and len(rp) >= 3
        for rname in rp:
            assert rname in ranges, f"Unknown range '{rname}' referenced in {loc}.range_priority"

    print(f"test_region_font_fallback_map: PASS ({len(REQUIRED_LOCALES)} locales, {len(ranges)} Unicode ranges verified)")


if __name__ == "__main__":
    test_region_font_fallback_map()

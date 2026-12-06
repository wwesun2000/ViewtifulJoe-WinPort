#!/usr/bin/env python3
"""Idempotent verification suite for assets/locales/patches/vj_patch_w6_03_ep2_castle_halls.json (W6_EP2A_, 112 entries)."""

import json
import os
import re
import sys

REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
PATCH_PATH = os.path.join(REPO_ROOT, "assets/locales/patches/vj_patch_w6_03_ep2_castle_halls.json")
BASE_ZH_PATH = os.path.join(REPO_ROOT, "assets", "locales", "zh_CN.json")
LINT_TOOL_DIR = os.path.join(REPO_ROOT, "tools")

EXPECTED_PREFIX = "W6_EP2A_"
EXPECTED_COUNT = 112
MAX_PAGE_COLS = 160
PCT_ALPHA_RE = re.compile(r"%\s+[A-Za-z]")


def display_cols(text: str) -> int:
    return sum(2 if ord(ch) > 0x7F else 1 for ch in text)


def main() -> int:
    # 1. UTF-8 without BOM check
    with open(PATCH_PATH, "rb") as f:
        raw = f.read()
    assert not raw.startswith(b"\xef\xbb\xbf"), "UTF-8 BOM is forbidden"

    patch_data = json.loads(raw.decode("utf-8"))
    assert patch_data.get("schema_version") == 1, "schema_version must be 1"
    assert patch_data.get("game_id") == "GVFJ08", "game_id must be GVFJ08"
    assert patch_data.get("patch_id") == "vj_patch_w6_03_ep2_castle_halls", "unexpected patch_id"

    entries = patch_data.get("entries")
    assert isinstance(entries, dict), "entries must be a dict"
    assert len(entries) == EXPECTED_COUNT, f"Expected {EXPECTED_COUNT} entries, got {len(entries)}"

    # 2. Load base zh_CN.json for idempotent post-merge & zero-collision validation
    with open(BASE_ZH_PATH, "r", encoding="utf-8") as f:
        base_data = json.load(f)
    base_entries = base_data.get("entries", base_data)

    # 3. Validate every entry: prefix, 3 locales, 160-col <04> budget, zero '% <alpha>', idempotency
    valid_palettes = {"DialogueWhite", "HeroRed", "VfxGold", "AlertYellow", "SystemCyan"}
    valid_scopes = {"StoryDialogue", "FunctionalMenu", "SystemPrompt", "StylizedArtSkip"}

    for key, val in entries.items():
        assert key.startswith(EXPECTED_PREFIX), f"Key {key} missing prefix {EXPECTED_PREFIX}"
        assert isinstance(val, dict), f"Entry {key} must be dict"
        assert val.get("palette") in valid_palettes, f"Invalid palette on {key}"
        assert val.get("scope") in valid_scopes, f"Invalid scope on {key}"
        assert val.get("page_tag") == "04", f"page_tag must be '04' on {key}"

        for lang in ("zh_CN", "en_US", "ja_JP"):
            txt = val.get(lang)
            assert isinstance(txt, str) and txt.strip(), f"Empty {lang} text on {key}"
            assert not PCT_ALPHA_RE.search(txt), f"Forbidden '% <alpha>' in {key}.{lang}: {txt}"
            for page_idx, page in enumerate(txt.split("<04>")):
                cols = display_cols(page)
                assert cols <= MAX_PAGE_COLS, f"{key}.{lang} page {page_idx} exceeds 160 cols ({cols})"

        # Idempotent post-merge check against base zh_CN.json
        if key in base_entries:
            existing = base_entries[key]
            existing_txt = existing.get("text") if isinstance(existing, dict) else existing
            assert existing_txt == val["zh_CN"], f"Collision mismatch for {key}"

    # 4. Run official glossary & CJK punctuation linter
    if LINT_TOOL_DIR not in sys.path:
        sys.path.insert(0, LINT_TOOL_DIR)
    import vj_locale_glossary_lint as linter

    cnt, issues = linter.lint_locale_file(PATCH_PATH, base_keys=None, max_page_cols=MAX_PAGE_COLS)
    assert cnt == EXPECTED_COUNT, f"Linter counted {cnt} entries, expected {EXPECTED_COUNT}"
    errors = [i for i in issues if i.severity == "ERROR"]
    assert not errors, f"Glossary linter errors: {errors}"

    print(f"PASS: {os.path.basename(PATCH_PATH)} ({cnt} entries, 0 lint errors)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

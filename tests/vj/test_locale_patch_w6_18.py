#!/usr/bin/env python3
"""Unit tests for Wave 6 trilingual locale patch assets/locales/patches/vj_patch_w6_18_launcher_tooltips.json."""
from __future__ import annotations

import json
import re
import sys
import unicodedata
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
PATCH_PATH = REPO_ROOT / "assets/locales/patches/vj_patch_w6_18_launcher_tooltips.json"
BASE_ZH_PATH = REPO_ROOT / "assets/locales/zh_CN.json"
TOOLS_DIR = REPO_ROOT / "tools"

if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import vj_locale_glossary_lint as glossary_lint
import validate_locales


EXPECTED_COUNT = 112
EXPECTED_PREFIX = "W6_LNCH_"
MAX_PAGE_COLS = 160
VALID_PALETTES = {"DialogueWhite", "HeroRed", "VfxGold", "AlertYellow", "SystemCyan"}
VALID_SCOPES = {"StoryDialogue", "FunctionalMenu", "SystemPrompt", "StylizedArtSkip"}
PERCENT_ALPHA_RE = re.compile(r"%\s+[A-Za-z]")


def display_cols_ea(text: str) -> int:
    return sum(2 if unicodedata.east_asian_width(ch) in ("F", "W") else 1 for ch in text if ch not in ("\r", "\n"))


def test_patch_schema_and_encoding() -> None:
    raw = PATCH_PATH.read_bytes()
    assert not raw.startswith(b"\xef\xbb\xbf"), "Patch file must be UTF-8 without BOM"

    errors: list[str] = []
    doc = validate_locales.load_json_no_duplicates(raw.decode("utf-8"), PATCH_PATH.name, errors)
    assert not errors, f"Duplicate JSON keys found: {errors}"
    assert doc.get("schema_version") == 1
    assert doc.get("game_id") == "GVFJ08"
    assert doc.get("patch_id") == "vj_patch_w6_18_launcher_tooltips"

    entries = doc.get("entries")
    assert isinstance(entries, dict)
    assert len(entries) == EXPECTED_COUNT, f"Expected {EXPECTED_COUNT} entries, got {len(entries)}"


def test_patch_entries_budget_and_placeholders() -> None:
    doc = json.loads(PATCH_PATH.read_text(encoding="utf-8"))
    entries = doc["entries"]

    for key, val in entries.items():
        assert key.startswith(EXPECTED_PREFIX), f"Key '{key}' must start with '{EXPECTED_PREFIX}'"
        assert val.get("palette") in VALID_PALETTES, f"Invalid palette on {key}"
        assert val.get("page_tag") == "04", f"page_tag must be '04' on {key}"
        assert val.get("scope") in VALID_SCOPES, f"Invalid scope on {key}"

        ph_zh = validate_locales.extract_placeholders(val["zh_CN"])
        ph_en = validate_locales.extract_placeholders(val["en_US"])
        ph_ja = validate_locales.extract_placeholders(val["ja_JP"])
        assert ph_zh == ph_en == ph_ja, f"Placeholder mismatch on {key}: {ph_zh} / {ph_en} / {ph_ja}"

        for lang in ("zh_CN", "en_US", "ja_JP"):
            txt = val[lang]
            assert isinstance(txt, str) and txt.strip(), f"Empty text on {key}.{lang}"
            assert not PERCENT_ALPHA_RE.search(txt), f"Forbidden '% <alpha>' in {key}.{lang}: {txt}"
            for seg in txt.split("<04>"):
                assert glossary_lint.display_cols(seg) <= MAX_PAGE_COLS, f"Page overflow (>160 cols) on {key}.{lang}"
                assert display_cols_ea(seg) <= MAX_PAGE_COLS, f"EA width overflow (>160 cols) on {key}.{lang}"


def test_glossary_lint_zero_errors() -> None:
    cnt, issues = glossary_lint.lint_locale_file(str(PATCH_PATH), seen_patch_keys={}, max_page_cols=MAX_PAGE_COLS)
    assert cnt == EXPECTED_COUNT
    assert not issues, f"Glossary lint issues: {issues}"


def test_idempotent_base_locale_compatibility() -> None:
    doc = json.loads(PATCH_PATH.read_text(encoding="utf-8"))
    base_doc = json.loads(BASE_ZH_PATH.read_text(encoding="utf-8"))
    base_entries = base_doc.get("entries", base_doc)
    assert len(base_entries) >= 4708

    for key, val in doc["entries"].items():
        if key in base_entries:
            existing = base_entries[key]
            existing_txt = existing.get("text") if isinstance(existing, dict) else existing
            assert existing_txt == val["zh_CN"], f"Post-merge mismatch on existing key {key}"


def main() -> int:
    test_patch_schema_and_encoding()
    test_patch_entries_budget_and_placeholders()
    test_glossary_lint_zero_errors()
    test_idempotent_base_locale_compatibility()
    print(f"PASS: {PATCH_PATH.name} ({EXPECTED_COUNT} entries, prefix {EXPECTED_PREFIX}, 0 lint errors)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

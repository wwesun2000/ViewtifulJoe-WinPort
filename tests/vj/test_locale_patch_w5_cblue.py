#!/usr/bin/env python3
"""Unit tests for Wave 5 Captain Blue story/theater/trivia trilingual patch (W5_CBLUE_)."""
from __future__ import annotations

import json
import re
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
PATCH_PATH = REPO_ROOT / "assets" / "locales" / "patches" / "vj_patch_w5_captain_blue_story.json"
BASE_ZH_PATH = REPO_ROOT / "assets" / "locales" / "zh_CN.json"
TOOLS_DIR = REPO_ROOT / "tools"

EXPECTED_COUNT = 112
EXPECTED_PREFIX = "W5_CBLUE_"
VALID_PALETTES = {"DialogueWhite", "HeroRed", "VfxGold", "AlertYellow", "SystemCyan"}
VALID_SCOPES = {"StoryDialogue", "FunctionalMenu", "SystemPrompt", "StylizedArtSkip"}
PRINTF_SPACE_RE = re.compile(r"%\s+[A-Za-z]")


def display_cols(text: str) -> int:
    return sum(2 if ord(ch) > 0x7F else 1 for ch in text)


def test_patch_w5_cblue() -> None:
    raw = PATCH_PATH.read_bytes()
    assert not raw.startswith(b"\xef\xbb\xbf"), "UTF-8 BOM is forbidden"
    doc = json.loads(raw.decode("utf-8"))

    assert doc["schema_version"] == 1
    assert doc["game_id"] == "GVFJ08"
    assert doc["patch_id"] == "vj_w5_captain_blue_story_v1"
    entries = doc["entries"]
    assert isinstance(entries, dict)
    assert len(entries) == EXPECTED_COUNT, f"Expected {EXPECTED_COUNT} entries, got {len(entries)}"
    assert doc.get("entry_count") == EXPECTED_COUNT

    # Idempotent post-merge base compatibility check
    base_entries: dict = {}
    if BASE_ZH_PATH.is_file():
        base_doc = json.loads(BASE_ZH_PATH.read_text(encoding="utf-8"))
        base_entries = base_doc.get("entries", base_doc)

    # Import glossary linter if available
    lint_text_value = None
    if (TOOLS_DIR / "vj_locale_glossary_lint.py").is_file():
        sys.path.insert(0, str(TOOLS_DIR))
        import vj_locale_glossary_lint  # type: ignore

        lint_text_value = vj_locale_glossary_lint.lint_text_value

    for key, val in entries.items():
        assert key.startswith(EXPECTED_PREFIX), f"Key '{key}' missing prefix {EXPECTED_PREFIX}"
        assert val["palette"] in VALID_PALETTES, f"Invalid palette on {key}: {val['palette']}"
        assert val["scope"] in VALID_SCOPES, f"Invalid scope on {key}: {val['scope']}"
        assert val["page_tag"] == "04", f"Unexpected page_tag on {key}"

        if key in base_entries:
            existing = base_entries[key]
            existing_txt = existing["text"] if isinstance(existing, dict) and "text" in existing else existing
            assert existing_txt == val["zh_CN"], f"Base collision mismatch for {key}"

        for lang in ("zh_CN", "en_US", "ja_JP"):
            txt = val[lang]
            assert isinstance(txt, str) and txt.strip(), f"Empty {lang} on {key}"
            assert not PRINTF_SPACE_RE.search(txt), f"Forbidden '% <alpha>' on {key}.{lang}: {txt}"
            for page in txt.split("<04>"):
                cols = display_cols(page)
                assert cols <= 160, f"Page overflow on {key}.{lang}: {cols} > 160"
            if lint_text_value is not None:
                issues = lint_text_value(str(PATCH_PATH), key, lang, txt, 160)
                errors = [i for i in issues if i.severity == "ERROR"]
                assert not errors, f"Glossary lint errors on {key}.{lang}: {errors}"

    print(f"test_locale_patch_w5_cblue: PASS ({len(entries)} entries verified)")


if __name__ == "__main__":
    test_patch_w5_cblue()

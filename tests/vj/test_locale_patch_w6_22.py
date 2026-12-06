#!/usr/bin/env python3
"""Unit tests for vj_patch_w6_22_hd_modding_ui.json (W6_MODS_* trilingual patch)."""

from __future__ import annotations

import collections
import json
import pathlib
import re
import sys

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools"))

import vj_locale_glossary_lint as glossary_lint  # noqa: E402
import validate_locales as val_loc  # noqa: E402

PATCH_PATH = REPO_ROOT / "assets" / "locales" / "patches" / "vj_patch_w6_22_hd_modding_ui.json"
BASE_ZH_PATH = REPO_ROOT / "assets" / "locales" / "zh_CN.json"
EXPECTED_COUNT = 112
EXPECTED_PREFIX = "W6_MODS_"
PERCENT_ALPHA_RE = re.compile(r"%\s+[A-Za-z]")


def main() -> int:
    raw = PATCH_PATH.read_bytes()
    assert not raw.startswith(b"\xef\xbb\xbf"), "Patch must be UTF-8 without BOM"

    data = json.loads(raw.decode("utf-8"))
    assert data.get("schema_version") == 1, "schema_version must be 1"
    assert data.get("game_id") == "GVFJ08", "game_id must be GVFJ08"
    assert data.get("patch_id") == "vj_patch_w6_22_hd_modding_ui", "patch_id mismatch"

    entries = data.get("entries")
    assert isinstance(entries, dict), "entries must be a dict"
    assert len(entries) == EXPECTED_COUNT, f"Expected {EXPECTED_COUNT} entries, got {len(entries)}"

    base_doc = json.loads(BASE_ZH_PATH.read_text(encoding="utf-8"))
    base_entries = base_doc.get("entries", {})
    assert isinstance(base_entries, dict) and len(base_entries) > 0

    for key, val in entries.items():
        assert key.startswith(EXPECTED_PREFIX), f"Key {key} missing prefix {EXPECTED_PREFIX}"
        assert isinstance(val, dict), f"Entry {key} must be an object"
        assert val.get("page_tag") == "04", f"Entry {key} page_tag must be '04'"
        assert val.get("palette") in glossary_lint.VALID_PALETTES, f"Invalid palette on {key}"
        assert val.get("scope") in glossary_lint.VALID_SCOPES, f"Invalid scope on {key}"

        # Idempotent post-merge base compatibility check
        if key in base_entries:
            existing_txt = base_entries[key].get("text")
            assert existing_txt == val["zh_CN"], (
                f"Post-merge mismatch for {key}: base={existing_txt!r} != patch={val['zh_CN']!r}"
            )

        placeholders = {}
        for lang in ("zh_CN", "en_US", "ja_JP"):
            txt = val.get(lang)
            assert isinstance(txt, str) and txt.strip(), f"Empty {lang} text for {key}"
            assert not PERCENT_ALPHA_RE.search(txt), f"Forbidden '% <alpha>' sequence in {key}.{lang}: {txt}"
            for page_idx, page in enumerate(txt.split("<04>")):
                cols = glossary_lint.display_cols(page)
                assert cols <= 160, f"{key}.{lang} page {page_idx} exceeds 160 cols ({cols})"
            issues = glossary_lint.lint_text_value(str(PATCH_PATH), key, lang, txt, max_page_cols=160)
            assert not issues, f"Glossary lint issues on {key}.{lang}: {issues}"
            placeholders[lang] = val_loc.extract_placeholders(txt)

        assert placeholders["zh_CN"] == placeholders["en_US"] == placeholders["ja_JP"], (
            f"Placeholder mismatch on {key}: {placeholders}"
        )

    # Full file lint check (non-base duplicate check if not yet merged)
    base_keys_set = set(base_entries.keys())
    already_merged = all(k in base_keys_set for k in entries.keys())
    checked_cnt, file_issues = glossary_lint.lint_locale_file(
        str(PATCH_PATH),
        base_keys=None if already_merged else base_keys_set,
        max_page_cols=160,
    )
    assert checked_cnt == EXPECTED_COUNT
    assert not file_issues, f"lint_locale_file reported issues: {file_issues}"

    print(f"PASS: {PATCH_PATH.name} ({checked_cnt} entries verified, 0 errors)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

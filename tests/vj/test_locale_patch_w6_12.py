#!/usr/bin/env python3
"""Unit tests for vj_patch_w6_12_sweet_kids_adult trilingual localization patch."""
from __future__ import annotations

import collections
import json
import re
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
PATCH_PATH = REPO_ROOT / "assets/locales/patches/vj_patch_w6_12_sweet_kids_adult.json"
BASE_ZH_PATH = REPO_ROOT / "assets/locales/zh_CN.json"
TOOLS_DIR = REPO_ROOT / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import vj_locale_glossary_lint as glossary_lint  # noqa: E402

EXPECTED_PATCH_ID = "vj_patch_w6_12_sweet_kids_adult"
EXPECTED_PREFIX = "W6_DIFF_"
EXPECTED_COUNT = 112
MAX_PAGE_COLS = 160
PCT_ALPHA_RE = re.compile(r"%\s+[A-Za-z]")
PLACEHOLDER_RE = re.compile(
    r"(?<!%)%(?:\d+\$)?[-+#0 ]*(?:\d+)?(?:\.\d+)?(?:hh|h|ll|l|z)?[diuoxXfFeEgGsc]|\{[0-9A-Za-z_]+\}"
)


def _load_json_no_dups(path: Path) -> dict:
    raw = path.read_bytes()
    assert not raw.startswith(b"\xef\xbb\xbf"), f"UTF-8 BOM forbidden in {path}"
    seen = []

    def _hook(pairs):
        out = {}
        for k, v in pairs:
            assert k not in out, f"Duplicate JSON key: {k}"
            out[k] = v
        seen.append(len(out))
        return out

    return json.loads(raw.decode("utf-8"), object_pairs_hook=_hook)


def test_patch_schema_and_count() -> None:
    doc = _load_json_no_dups(PATCH_PATH)
    assert doc.get("schema_version") == 1
    assert doc.get("patch_id") == EXPECTED_PATCH_ID
    assert doc.get("game_id") == "GVFJ08"
    entries = doc.get("entries")
    assert isinstance(entries, dict)
    assert len(entries) == EXPECTED_COUNT, f"Expected {EXPECTED_COUNT}, got {len(entries)}"

    for key, val in entries.items():
        assert key.startswith(EXPECTED_PREFIX), f"Invalid key prefix: {key}"
        assert isinstance(val, dict)
        assert val.get("page_tag") == "04"
        assert val.get("palette") in glossary_lint.VALID_PALETTES
        assert val.get("scope") in glossary_lint.VALID_SCOPES
        ph_sets = []
        for lang in ("zh_CN", "en_US", "ja_JP"):
            txt = val.get(lang)
            assert isinstance(txt, str) and txt.strip(), f"Empty {lang} in {key}"
            assert not PCT_ALPHA_RE.search(txt), f"Printf hazard '% <alpha>' in {key}.{lang}"
            for page in txt.split("<04>"):
                cols = glossary_lint.display_cols(page)
                assert cols <= MAX_PAGE_COLS, f"{key}.{lang} page cols {cols} > {MAX_PAGE_COLS}"
            ph_sets.append(collections.Counter(PLACEHOLDER_RE.findall(txt)))
        assert ph_sets[0] == ph_sets[1] == ph_sets[2], f"Placeholder mismatch in {key}"


def test_glossary_lint_clean() -> None:
    cnt, issues = glossary_lint.lint_locale_file(str(PATCH_PATH), max_page_cols=MAX_PAGE_COLS)
    assert cnt == EXPECTED_COUNT
    errors = [i for i in issues if i.severity == "ERROR"]
    assert not errors, f"Glossary lint errors: {errors[:5]}"


def test_idempotent_base_compatibility() -> None:
    doc = _load_json_no_dups(PATCH_PATH)
    entries = doc["entries"]
    if not BASE_ZH_PATH.is_file():
        return
    base_doc = _load_json_no_dups(BASE_ZH_PATH)
    base_entries = base_doc.get("entries", base_doc)
    assert isinstance(base_entries, dict) and len(base_entries) >= 4708
    for key, val in entries.items():
        if key in base_entries:
            existing = base_entries[key]
            existing_txt = existing["text"] if isinstance(existing, dict) else existing
            assert existing_txt == val["zh_CN"], f"Post-merge mismatch for {key}"


def main() -> int:
    test_patch_schema_and_count()
    test_glossary_lint_clean()
    test_idempotent_base_compatibility()
    print(f"{EXPECTED_PATCH_ID}: all assertions passed (count={EXPECTED_COUNT}).")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

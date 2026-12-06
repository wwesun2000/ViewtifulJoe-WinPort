#!/usr/bin/env python3
"""Unit tests for vj_patch_w6_08_ep7_orbital_finale.json (W6_EP7A_, 112 trilingual entries)."""
from __future__ import annotations

import json
import re
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools"))

import vj_locale_glossary_lint as glossary_lint  # noqa: E402

PATCH_PATH = REPO_ROOT / "assets" / "locales" / "patches" / "vj_patch_w6_08_ep7_orbital_finale.json"
BASE_ZH_PATH = REPO_ROOT / "assets" / "locales" / "zh_CN.json"
EXPECTED_PREFIX = "W6_EP7A_"
EXPECTED_COUNT = 112
PCT_ALPHA_RE = re.compile(r"%\s+[A-Za-z]")


def test_patch_integrity() -> None:
    raw = PATCH_PATH.read_bytes()
    assert not raw.startswith(b"\xef\xbb\xbf"), "UTF-8 BOM is forbidden"

    data = json.loads(raw.decode("utf-8"))
    assert data["schema_version"] == 1
    assert data["game_id"] == "GVFJ08"
    assert data["patch_id"] == "vj_patch_w6_08_ep7_orbital_finale"

    entries = data["entries"]
    assert isinstance(entries, dict)
    assert len(entries) == EXPECTED_COUNT, f"Expected {EXPECTED_COUNT}, got {len(entries)}"

    base_doc = json.loads(BASE_ZH_PATH.read_text(encoding="utf-8"))
    base_entries = base_doc.get("entries", base_doc)

    for key, val in entries.items():
        assert key.startswith(EXPECTED_PREFIX), f"Invalid prefix on key {key}"
        assert val.get("page_tag") == "04"
        assert val.get("palette") in glossary_lint.VALID_PALETTES
        assert val.get("scope") in glossary_lint.VALID_SCOPES

        # Idempotent post-merge base compatibility check
        if key in base_entries:
            existing = base_entries[key]
            existing_txt = existing["text"] if isinstance(existing, dict) else existing
            assert existing_txt == val["zh_CN"], f"Post-merge mismatch on {key}"

        for lang in ("zh_CN", "en_US", "ja_JP"):
            txt = val[lang]
            assert isinstance(txt, str) and txt.strip(), f"Empty text on {key}.{lang}"
            assert not PCT_ALPHA_RE.search(txt), f"Forbidden % <alpha> in {key}.{lang}: {txt}"
            for page in txt.split("<04>"):
                cols = glossary_lint.display_cols(page)
                assert cols <= 160, f"Page width {cols} > 160 in {key}.{lang}"

    cnt, issues = glossary_lint.lint_locale_file(str(PATCH_PATH), max_page_cols=160)
    assert cnt == EXPECTED_COUNT
    errors = [i for i in issues if i.severity == "ERROR"]
    assert not errors, f"Glossary lint errors: {errors}"


if __name__ == "__main__":
    test_patch_integrity()
    print(f"test_locale_patch_w6_08.py: ALL CHECKS PASSED (count={EXPECTED_COUNT}, prefix={EXPECTED_PREFIX})")

#!/usr/bin/env python3
"""Validation test for Wave 5 trilingual localization patch (W5_EP3S_*)."""
from __future__ import annotations

import collections
import json
import re
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
PATCH_PATH = REPO_ROOT / "assets" / "locales" / "patches" / "vj_patch_w5_ep3_full_script.json"
BASE_ZH_PATH = REPO_ROOT / "assets" / "locales" / "zh_CN.json"
TOOLS_DIR = REPO_ROOT / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import vj_locale_glossary_lint as glossary_lint  # noqa: E402

PLACEHOLDER_RE = re.compile(
    r"(?<!%)%(?:\d+\$)?[-+#0 ]*(?:\d+)?(?:\.\d+)?(?:hh|h|ll|l|z)?[diuoxXfFeEgGsc]|\{[0-9A-Za-z_]+\}"
)
PERCENT_SPACE_ALPHA_RE = re.compile(r"%\s+[A-Za-z]")


def main() -> int:
    raw = PATCH_PATH.read_bytes()
    assert not raw.startswith(b"\xef\xbb\xbf"), "UTF-8 BOM is forbidden"
    doc = json.loads(raw.decode("utf-8"))

    assert doc.get("schema_version") == 1, "schema_version must be 1"
    assert doc.get("game_id") == "GVFJ08", "game_id must be GVFJ08"
    entries = doc.get("entries")
    assert isinstance(entries, dict), "entries must be a dict"
    assert len(entries) == 112, f"Expected exactly 112 entries, got {len(entries)}"
    assert doc.get("entry_count") == 112, "entry_count metadata must equal 112"

    base_entries = {}
    if BASE_ZH_PATH.is_file():
        base_doc = json.loads(BASE_ZH_PATH.read_text(encoding="utf-8"))
        base_entries = base_doc.get("entries", base_doc)

    for key, val in entries.items():
        assert key.startswith("W5_EP3S_"), f"Key {key} does not start with W5_EP3S_"
        assert val.get("page_tag") == "04", f"Key {key} must use page_tag '04'"
        assert val.get("palette") in glossary_lint.VALID_PALETTES, f"Invalid palette on {key}"
        assert val.get("scope") in glossary_lint.VALID_SCOPES, f"Invalid scope on {key}"

        ph_zh = collections.Counter(PLACEHOLDER_RE.findall(val["zh_CN"]))
        ph_en = collections.Counter(PLACEHOLDER_RE.findall(val["en_US"]))
        ph_ja = collections.Counter(PLACEHOLDER_RE.findall(val["ja_JP"]))
        assert ph_zh == ph_en == ph_ja, f"Placeholder mismatch on {key}"

        for lang in ("zh_CN", "en_US", "ja_JP"):
            txt = val[lang]
            assert not PERCENT_SPACE_ALPHA_RE.search(txt), f"Printf-like '% <alpha>' in {key}.{lang}"
            for page in txt.split("<04>"):
                cols = glossary_lint.display_cols(page)
                assert cols <= 160, f"{key}.{lang} exceeds 160 cols ({cols})"

        # Idempotent post-merge base compatibility check
        if key in base_entries:
            existing = base_entries[key]
            existing_txt = existing.get("text", existing) if isinstance(existing, dict) else existing
            assert existing_txt == val["zh_CN"], f"Post-merge mismatch for {key}"

    cnt, issues = glossary_lint.lint_locale_file(str(PATCH_PATH), max_page_cols=160)
    errors = [i for i in issues if i.severity == "ERROR"]
    assert cnt == 112, f"Linter counted {cnt} entries instead of 112"
    assert not errors, f"Glossary lint errors: {errors}"

    print(f"PASS: {PATCH_PATH.name} (112 entries, 0 lint errors, idempotent base check ok)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

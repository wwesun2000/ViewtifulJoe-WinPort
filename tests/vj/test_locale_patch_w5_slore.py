#!/usr/bin/env python3
"""Unit tests for assets/locales/patches/vj_patch_w5_shop_items_deep_lore.json (W5_SLORE_, 112 entries)."""
from __future__ import annotations

import collections
import json
import re
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
PATCH_PATH = REPO_ROOT / "assets/locales/patches/vj_patch_w5_shop_items_deep_lore.json"
BASE_ZH_PATH = REPO_ROOT / "assets/locales/zh_CN.json"
TOOLS_DIR = REPO_ROOT / "tools"

PLACEHOLDER_RE = re.compile(
    r"(?<!%)%(?:\d+\$)?[-+#0 ]*(?:\d+)?(?:\.\d+)?(?:hh|h|ll|l|z)?[diuoxXfFeEgGsc]|\{[0-9A-Za-z_]+\}"
)
BAD_PERCENT_SPACE_RE = re.compile(r"%\s+[A-Za-z]")


def display_cols(text: str) -> int:
    return sum(2 if ord(ch) > 0x7F else 1 for ch in text)


def load_no_dup(raw_text: str) -> dict:
    def _hook(pairs):
        out = {}
        for k, v in pairs:
            assert k not in out, f"Duplicate JSON key: {k}"
            out[k] = v
        return out
    return json.loads(raw_text, object_pairs_hook=_hook)


def test_patch_schema_and_entries() -> None:
    assert PATCH_PATH.is_file(), f"Missing patch file: {PATCH_PATH}"
    raw_bytes = PATCH_PATH.read_bytes()
    assert not raw_bytes.startswith(b"\xef\xbb\xbf"), "UTF-8 BOM is forbidden"
    doc = load_no_dup(raw_bytes.decode("utf-8"))

    assert doc.get("schema_version") == 1
    assert doc.get("game_id") == "GVFJ08"
    assert doc.get("patch_id") == "vj_w5_shop_items_deep_lore_v1"
    assert doc.get("entry_count") == 112

    entries = doc.get("entries")
    assert isinstance(entries, dict)
    assert len(entries) == 112, f"Expected 112 entries, got {len(entries)}"

    valid_palettes = {"DialogueWhite", "HeroRed", "VfxGold", "AlertYellow", "SystemCyan"}
    valid_scopes = {"StoryDialogue", "FunctionalMenu", "SystemPrompt", "StylizedArtSkip"}

    for key, val in entries.items():
        assert key.startswith("W5_SLORE_"), f"Key {key} does not start with W5_SLORE_"
        assert isinstance(val, dict)
        assert val.get("palette") in valid_palettes, f"Invalid palette on {key}"
        assert val.get("page_tag") == "04", f"Invalid page_tag on {key}"
        assert val.get("scope") in valid_scopes, f"Invalid scope on {key}"

        ph_ref = None
        for lang in ("zh_CN", "en_US", "ja_JP"):
            txt = val.get(lang)
            assert isinstance(txt, str) and txt.strip(), f"Empty {lang} text on {key}"
            assert not BAD_PERCENT_SPACE_RE.search(txt), f"Forbidden '% <alpha>' in {key}.{lang}: {txt}"
            for page_idx, page in enumerate(txt.split("<04>")):
                assert page.strip(), f"Empty <04> page in {key}.{lang}"
                cols = display_cols(page)
                assert cols <= 160, f"Page {page_idx} overflow ({cols} > 160) in {key}.{lang}"
            ph = collections.Counter(PLACEHOLDER_RE.findall(txt))
            if ph_ref is None:
                ph_ref = ph
            else:
                assert ph == ph_ref, f"Placeholder mismatch in {key}.{lang}: {ph} != {ph_ref}"


def test_glossary_lint_clean() -> None:
    if str(TOOLS_DIR) not in sys.path:
        sys.path.insert(0, str(TOOLS_DIR))
    import vj_locale_glossary_lint as glossary_lint  # type: ignore

    cnt, issues = glossary_lint.lint_locale_file(str(PATCH_PATH), max_page_cols=160)
    assert cnt == 112
    errors = [i for i in issues if i.severity == "ERROR"]
    assert not errors, f"Glossary lint errors: {errors[:5]}"


def test_idempotent_base_compatibility() -> None:
    if not BASE_ZH_PATH.is_file():
        return
    base_doc = json.loads(BASE_ZH_PATH.read_text(encoding="utf-8"))
    base_entries = base_doc.get("entries", base_doc)
    patch_doc = json.loads(PATCH_PATH.read_text(encoding="utf-8"))
    for key, val in patch_doc["entries"].items():
        if key in base_entries:
            existing = base_entries[key]
            existing_txt = existing["text"] if isinstance(existing, dict) else existing
            assert existing_txt == val["zh_CN"], f"Post-merge mismatch for {key}"


def main() -> int:
    test_patch_schema_and_entries()
    test_glossary_lint_clean()
    test_idempotent_base_compatibility()
    print("test_locale_patch_w5_slore PASSED (112 entries verified)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

#!/usr/bin/env python3
"""Unit tests for assets/locales/patches/vj_patch_w5_sys_core_prompts.json (W5_SYS_* trilingual patch)."""
from __future__ import annotations

import json
import re
from pathlib import Path
import sys

REPO_ROOT = Path(__file__).resolve().parents[2]
PATCH_PATH = REPO_ROOT / "assets/locales/patches/vj_patch_w5_sys_core_prompts.json"
BASE_ZH_PATH = REPO_ROOT / "assets/locales/zh_CN.json"
LINT_TOOL_PATH = REPO_ROOT / "tools/vj_locale_glossary_lint.py"

VALID_PALETTES = {"DialogueWhite", "HeroRed", "VfxGold", "AlertYellow", "SystemCyan"}
VALID_SCOPES = {"StoryDialogue", "FunctionalMenu", "SystemPrompt", "StylizedArtSkip"}
PRINTF_SPACE_ALPHA_RE = re.compile(r"%\s+[A-Za-z]")


def display_cols(text: str) -> int:
    return sum(2 if ord(ch) > 0x7F else 1 for ch in text)


def run_tests() -> None:
    raw = PATCH_PATH.read_bytes()
    assert not raw.startswith(b"\xef\xbb\xbf"), "UTF-8 BOM is forbidden"

    def _no_dup_hook(pairs: list[tuple[str, object]]) -> dict:
        out: dict = {}
        for k, v in pairs:
            assert k not in out, f"Duplicate JSON key: {k}"
            out[k] = v
        return out

    data = json.loads(raw.decode("utf-8"), object_pairs_hook=_no_dup_hook)
    assert data.get("schema_version") == 1
    assert data.get("patch_id") == "vj_w5_sys_core_prompts_v1"
    assert data.get("game_id") == "GVFJ08"

    entries = data.get("entries")
    assert isinstance(entries, dict)
    assert len(entries) == 112, f"Expected 112 entries, got {len(entries)}"
    assert data.get("entry_count") == 112

    base_entries: dict = {}
    if BASE_ZH_PATH.exists():
        base_raw = json.loads(BASE_ZH_PATH.read_text(encoding="utf-8"))
        base_entries = base_raw.get("entries", base_raw) if isinstance(base_raw, dict) else {}

    for key, val in entries.items():
        assert key.startswith("W5_SYS_"), f"Key {key} missing required prefix W5_SYS_"
        assert isinstance(val, dict)
        assert val.get("palette") in VALID_PALETTES, f"Invalid palette on {key}"
        assert val.get("scope") in VALID_SCOPES, f"Invalid scope on {key}"
        assert val.get("page_tag") == "04", f"Invalid page_tag on {key}"

        for lang in ("zh_CN", "en_US", "ja_JP"):
            txt = val.get(lang)
            assert isinstance(txt, str) and txt.strip(), f"Empty {lang} text on {key}"
            assert not PRINTF_SPACE_ALPHA_RE.search(txt), f"Printf '% <alpha>' hazard on {key}.{lang}: {txt}"
            for idx, page in enumerate(txt.split("<04>")):
                cols = display_cols(page)
                assert cols <= 160, f"Page {idx} overflow ({cols} > 160) on {key}.{lang}"

        # Idempotent post-merge compatibility check against base zh_CN.json
        if key in base_entries:
            existing = base_entries[key]
            existing_txt = existing.get("text", existing.get("zh_CN")) if isinstance(existing, dict) else existing
            assert existing_txt == val["zh_CN"], f"Collision mismatch on {key}"

    if LINT_TOOL_PATH.exists():
        sys.path.insert(0, str(LINT_TOOL_PATH.parent))
        import vj_locale_glossary_lint as lint_mod

        count, issues = lint_mod.lint_locale_file(str(PATCH_PATH), max_page_cols=160)
        errors = [i for i in issues if i.severity == "ERROR"]
        assert count == 112, f"Lint count mismatch: {count}"
        assert not errors, f"Glossary lint errors: {errors}"

    print(f"{PATCH_PATH.name}: 112 entries verified, 0 errors")


if __name__ == "__main__":
    run_tests()

#!/usr/bin/env python3
"""Unit tests for Wave 6 trilingual locale patch W6_THTR_ (Movieland Cinema & Blue Castle prologue)."""

from __future__ import annotations

import json
import re
import sys
import unicodedata
from pathlib import Path

EXPECTED_COUNT = 112
EXPECTED_PREFIX = "W6_THTR_"
MAX_PAGE_COLS = 160
VALID_PALETTES = {"DialogueWhite", "HeroRed", "VfxGold", "AlertYellow", "SystemCyan"}
VALID_SCOPES = {"StoryDialogue", "FunctionalMenu", "SystemPrompt", "StylizedArtSkip"}
PCT_SPACE_ALPHA_RE = re.compile(r"%\s+[A-Za-z]")
HALFWIDTH_CJK_RE = re.compile(
    r"(?:[\u3040-\u30ff\u3400-\u9fff][,?!;:](?![0-9])|(?<![A-Za-z0-9])[,?!;:][\u3040-\u30ff\u3400-\u9fff])"
)
SAFE_ASCII_RE = re.compile(r"(?:VIEWTIFUL!|AWESOME!|COOL!|AMAZING!|GOOD!|K\.O\.!|4:3|16:9|21:9|<04>)")


def find_repo_root() -> Path:
    cur = Path(__file__).resolve().parent
    for _ in range(6):
        if (cur / "assets" / "locales" / "patches" / "vj_patch_w6_01_theater_intro.json").is_file():
            return cur
        cur = cur.parent
    return Path.cwd()


def display_cols(text: str) -> int:
    return sum(2 if ord(ch) > 0x7F else 1 for ch in text)


def east_asian_cols(text: str) -> int:
    total = 0
    for ch in text:
        if ch in ("\r", "\n"):
            continue
        total += 2 if unicodedata.east_asian_width(ch) in ("F", "W") else 1
    return total


def load_json_no_duplicates(raw_text: str) -> dict:
    def _hook(pairs: list[tuple[str, object]]) -> dict:
        out: dict = {}
        for k, v in pairs:
            assert k not in out, f"Duplicate JSON key detected: {k}"
            out[k] = v
        return out

    return json.loads(raw_text, object_pairs_hook=_hook)


def main() -> int:
    root = find_repo_root()
    patch_path = root / "assets" / "locales" / "patches" / "vj_patch_w6_01_theater_intro.json"
    base_zh_path = root / "assets" / "locales" / "zh_CN.json"
    tools_dir = root / "tools"

    assert patch_path.is_file(), f"Missing patch file: {patch_path}"

    raw_bytes = patch_path.read_bytes()
    assert not raw_bytes.startswith(b"\xef\xbb\xbf"), "UTF-8 BOM is forbidden"
    doc = load_json_no_duplicates(raw_bytes.decode("utf-8"))

    assert doc.get("schema_version") == 1, "schema_version must be 1"
    assert doc.get("game_id") == "GVFJ08", "game_id must be GVFJ08"
    assert doc.get("patch_id") == "vj_patch_w6_01_theater_intro"

    entries = doc.get("entries")
    assert isinstance(entries, dict), "entries must be a JSON object"
    assert len(entries) == EXPECTED_COUNT, f"Expected {EXPECTED_COUNT} entries, got {len(entries)}"

    # Optional idempotent base zh_CN.json check (works both pre-merge and post-merge!)
    base_entries: dict = {}
    if base_zh_path.is_file():
        base_doc = json.loads(base_zh_path.read_text(encoding="utf-8"))
        base_entries = base_doc.get("entries", base_doc)
        assert isinstance(base_entries, dict)

    assertions_run = 0
    for key, val in entries.items():
        assert isinstance(key, str) and key.startswith(EXPECTED_PREFIX), f"Invalid key prefix: {key}"
        assert isinstance(val, dict), f"Entry {key} must be an object"
        assert val.get("palette") in VALID_PALETTES, f"Invalid palette on {key}: {val.get('palette')}"
        assert val.get("scope") in VALID_SCOPES, f"Invalid scope on {key}: {val.get('scope')}"
        assert val.get("page_tag") == "04", f"page_tag must be '04' on {key}"

        for lang in ("zh_CN", "en_US", "ja_JP"):
            txt = val.get(lang)
            assert isinstance(txt, str) and txt.strip(), f"Missing/empty {lang} on {key}"
            assert PCT_SPACE_ALPHA_RE.search(txt) is None, f"Forbidden '% <alpha>' in {key}.{lang}: {txt}"
            for page_idx, page in enumerate(txt.split("<04>")):
                assert page.strip(), f"Empty <04> page #{page_idx} on {key}.{lang}"
                assert display_cols(page) <= MAX_PAGE_COLS, f"Page overflow on {key}.{lang}#{page_idx}"
                assert east_asian_cols(page) <= MAX_PAGE_COLS, f"East-Asian width overflow on {key}.{lang}#{page_idx}"
            if lang in ("zh_CN", "ja_JP"):
                scrubbed = SAFE_ASCII_RE.sub("", txt)
                assert HALFWIDTH_CJK_RE.search(scrubbed) is None, f"Half-width punct near CJK in {key}.{lang}: {txt}"

        # Idempotent post-merge base compatibility check
        if key in base_entries:
            existing = base_entries[key]
            existing_txt = existing.get("text") if isinstance(existing, dict) else existing
            assert existing_txt == val["zh_CN"], f"Post-merge mismatch for {key}"

        assertions_run += 1

    # Run repo's glossary linter when tools/vj_locale_glossary_lint.py is available
    if (tools_dir / "vj_locale_glossary_lint.py").is_file():
        sys.path.insert(0, str(tools_dir))
        import vj_locale_glossary_lint as glinter  # type: ignore

        lint_count, issues = glinter.lint_locale_file(str(patch_path), max_page_cols=MAX_PAGE_COLS)
        assert lint_count == EXPECTED_COUNT, f"Linter count mismatch: {lint_count}"
        assert len(issues) == 0, f"Glossary linter reported issues: {issues[:5]}"

    print(f"test_locale_patch_w6_01: {assertions_run} entries verified, 0 failures.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

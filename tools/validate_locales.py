#!/usr/bin/env python3
"""
Standalone validator for Viewtiful Joe WinPort trilingual localization dictionaries.
Verifies:
  1. Strict UTF-8 encoding without BOM for zh_CN.json, en_US.json, ja_JP.json.
  2. Zero duplicate JSON keys at any level.
  3. All palette tokens match vj::l10n::ComicPaletteToken and all scopes match vj::l10n::OverlayScope.
  4. Zero empty or whitespace-only translations, and non-empty <04>/[PAGE] page segments.
  5. Balanced [COLOR=...] / [/COLOR] and <C1..C4> / </C1..C4> control tags and zero raw C0 bytes.
  6. Cross-locale placeholder parity (%d, %u, %s, %f, {name}, etc.) across all 3 locales.
  7. Per-page display-column budget warnings (CJK=2 cols, ASCII=1 col) & CJK/ASCII punctuation checks.
  8. Symmetric key sets across all three locales, >= min_entries (default 150),
     and preservation of required full-width Shift-JIS scanline keys & StylizedArtSkip keys.
"""
from __future__ import annotations

import argparse
import collections
import json
import re
import sys
import unicodedata
from pathlib import Path

VALID_PALETTES = {
    "DialogueWhite",
    "HeroRed",
    "VfxGold",
    "AlertYellow",
    "SystemCyan",
    "OutlineBlack",
    "ShadowDark",
}

VALID_SCOPES = {
    "StoryDialogue",
    "FunctionalMenu",
    "SystemPrompt",
    "StylizedArtSkip",
}

REQUIRED_SCANLINE_KEYS = [
    "プログレッシブモードで表示しますか？",
    "　＜はい＞　　いいえ　",
    "　　はい　　＜いいえ＞",
    "画面表示モードはプログレッシブモードにセットされました。",
    "画面表示モードはインターレースモードにセットされました。",
    "Ａボタンを押してください。",
    "Ｎｏｗ　Ｌｏａｄｉｎｇ．．．",
]

REQUIRED_STYLIZED_SKIP_KEYS = [
    "NEW GAME",
    "LOAD GAME",
    "OPTION",
    "OPTIONS",
    "VIEW MOVIE",
    "SWEET",
    "SWEET MODE",
    "KIDS",
    "ADULT",
    "V-RATED",
    "@-RATED",
    "ULTRA V-RATED",
    "HENSHIN-A-GO-GO, BABY!",
]

LOCALE_FILES = ("zh_CN.json", "en_US.json", "ja_JP.json")

RAW_C0_RE = re.compile(r"[\x00-\x08\x0b\x0c\x0e-\x1f]")
PLACEHOLDER_RE = re.compile(
    r"(?<!%)%(?:\d+\$)?[-+#0 ]*(?:\d+)?(?:\.\d+)?(?:hh|h|ll|l|z)?[diuoxXfFeEgGsc]|\{[0-9A-Za-z_]+\}"
)
BRACKET_TAG_RE = re.compile(r"\[([^\]]+)\]")
ANGLE_TAG_RE = re.compile(r"<([/]?[0-9A-Za-z]{1,4})>")
CJK_ASCII_PUNCT_RE = re.compile(r"[\u3040-\u30ff\u4e00-\u9fff][,?!;](?:[\u3040-\u30ff\u4e00-\u9fff]|$)")


def load_json_no_duplicates(raw_text: str, filename: str, errors: list[str]) -> dict:
    def _pairs_hook(pairs: list[tuple[str, object]]) -> dict:
        out: dict = {}
        for k, v in pairs:
            if k in out:
                errors.append(f"{filename}: duplicate JSON key '{k}'")
            out[k] = v
        return out

    data = json.loads(raw_text, object_pairs_hook=_pairs_hook)
    if not isinstance(data, dict):
        errors.append(f"{filename}: root JSON value must be an object")
        return {}
    return data


def display_cols(text: str) -> int:
    cols = 0
    for ch in text:
        if ch in ("\r", "\n"):
            continue
        ea = unicodedata.east_asian_width(ch)
        cols += 2 if ea in ("F", "W") else 1
    return cols


def strip_markup_for_width(text: str) -> str:
    s = BRACKET_TAG_RE.sub("", text)
    s = ANGLE_TAG_RE.sub("", s)
    return s


def extract_placeholders(text: str) -> collections.Counter[str]:
    return collections.Counter(PLACEHOLDER_RE.findall(text))


def check_control_tags_and_pages(
    fname: str,
    key: str,
    text: str,
    page_tag: str,
    max_page_cols: int,
    errors: list[str],
    warnings: list[str],
) -> None:
    if RAW_C0_RE.search(text):
        errors.append(f"{fname}: entry '{key}' contains raw C0 control byte(s)")

    # Check balanced [COLOR=...] / [/COLOR]
    color_depth = 0
    for m in BRACKET_TAG_RE.finditer(text):
        tag = m.group(1).strip()
        up = tag.upper()
        if up.startswith("COLOR="):
            color_depth += 1
        elif up == "/COLOR":
            if color_depth == 0:
                errors.append(f"{fname}: entry '{key}' has unmatched [/COLOR] tag")
            else:
                color_depth -= 1
    if color_depth > 0:
        errors.append(f"{fname}: entry '{key}' has {color_depth} unclosed [COLOR=...] tag(s)")

    # Check balanced <C1..C4> / </C1..C4> (if any closing </C...> is used, balance must hold)
    angle_depth = 0
    for m in ANGLE_TAG_RE.finditer(text):
        up = m.group(1).upper()
        if up in ("C1", "C2", "C3", "C4"):
            angle_depth += 1
        elif up == "C0":
            angle_depth = 0
        elif up in ("/C", "/C0", "/C1", "/C2", "/C3", "/C4"):
            if angle_depth == 0:
                errors.append(f"{fname}: entry '{key}' has unmatched <{up}> closing tag")
            else:
                angle_depth -= 1

    # Split into pages by <page_tag> and [PAGE] and ensure zero empty/whitespace-only pages
    page_sep = re.compile(rf"<{re.escape(page_tag)}>|\[PAGE\]", re.IGNORECASE)
    pages = page_sep.split(text)
    for idx, page_raw in enumerate(pages):
        visible = strip_markup_for_width(page_raw).replace("\u3000", "").strip()
        if not visible:
            errors.append(f"{fname}: entry '{key}' has empty page segment #{idx} around <{page_tag}>/[PAGE]")
            continue
        cols = display_cols(strip_markup_for_width(page_raw))
        if max_page_cols > 0 and cols > max_page_cols:
            warnings.append(
                f"{fname}: entry '{key}' page #{idx} width {cols} cols exceeds budget {max_page_cols}"
            )


def validate_locales_dir(
    locales_dir: Path,
    min_entries: int = 150,
    max_page_cols: int = 160,
    strict_warnings: bool = False,
) -> dict:
    errors: list[str] = []
    warnings: list[str] = []
    counts: dict[str, int] = {}
    key_sets: dict[str, set[str]] = {}
    placeholder_map: dict[str, dict[str, collections.Counter[str]]] = {}

    for fname in LOCALE_FILES:
        path = locales_dir / fname
        if not path.is_file():
            errors.append(f"Missing locale file: {path.as_posix()}")
            continue

        raw_bytes = path.read_bytes()
        if raw_bytes.startswith(b"\xef\xbb\xbf"):
            errors.append(f"{fname}: UTF-8 BOM detected (must be UTF-8 without BOM)")

        try:
            raw_text = raw_bytes.decode("utf-8")
        except UnicodeDecodeError as exc:
            errors.append(f"{fname}: invalid UTF-8 ({exc})")
            continue

        try:
            doc = load_json_no_duplicates(raw_text, fname, errors)
        except json.JSONDecodeError as exc:
            errors.append(f"{fname}: JSON parse error ({exc})")
            continue

        entries = doc.get("entries")
        if not isinstance(entries, dict):
            errors.append(f"{fname}: missing or non-object 'entries' field")
            continue

        counts[fname] = len(entries)
        key_sets[fname] = set(entries.keys())
        placeholder_map[fname] = {}

        if len(entries) < min_entries:
            errors.append(f"{fname}: entry count {len(entries)} < required minimum {min_entries}")

        for req_key in REQUIRED_SCANLINE_KEYS:
            if req_key not in entries:
                errors.append(f"{fname}: missing required Shift-JIS scanline key '{req_key}'")

        for art_key in REQUIRED_STYLIZED_SKIP_KEYS:
            if art_key not in entries:
                errors.append(f"{fname}: missing required StylizedArtSkip key '{art_key}'")
            else:
                scope_val = entries[art_key].get("scope") if isinstance(entries[art_key], dict) else None
                if scope_val != "StylizedArtSkip":
                    errors.append(
                        f"{fname}: key '{art_key}' must have scope 'StylizedArtSkip', got '{scope_val}'"
                    )

        for key, item in entries.items():
            if not isinstance(key, str) or not key:
                errors.append(f"{fname}: empty entry key")
                continue
            if not isinstance(item, dict):
                errors.append(f"{fname}: entry '{key}' must be an object")
                continue
            text = item.get("text")
            if not isinstance(text, str) or not text.strip():
                errors.append(f"{fname}: entry '{key}' has empty or missing 'text'")
                continue
            palette = item.get("palette")
            if palette not in VALID_PALETTES:
                errors.append(f"{fname}: entry '{key}' has invalid palette '{palette}'")
            scope = item.get("scope")
            if scope not in VALID_SCOPES:
                errors.append(f"{fname}: entry '{key}' has invalid scope '{scope}'")
            page_tag = item.get("page_tag")
            if not isinstance(page_tag, str) or not page_tag.strip():
                errors.append(f"{fname}: entry '{key}' has empty or missing 'page_tag'")
                page_tag = "04"

            check_control_tags_and_pages(fname, key, text, page_tag, max_page_cols, errors, warnings)
            placeholder_map[fname][key] = extract_placeholders(text)

            if fname in ("zh_CN.json", "ja_JP.json") and scope == "StoryDialogue":
                if CJK_ASCII_PUNCT_RE.search(strip_markup_for_width(text)):
                    warnings.append(
                        f"{fname}: entry '{key}' has ASCII punctuation directly adjacent to CJK characters"
                    )

    if len(key_sets) == len(LOCALE_FILES):
        union_keys = set().union(*key_sets.values())
        for fname, kset in key_sets.items():
            missing = sorted(union_keys - kset)
            if missing:
                errors.append(
                    f"{fname}: missing {len(missing)} key(s) present in sibling locales: {missing[:5]}"
                )

        # Cross-locale placeholder parity check
        common_keys = set.intersection(*key_sets.values())
        for key in sorted(common_keys):
            ref_ph = placeholder_map[LOCALE_FILES[0]].get(key, collections.Counter())
            for other in LOCALE_FILES[1:]:
                other_ph = placeholder_map[other].get(key, collections.Counter())
                if other_ph != ref_ph:
                    errors.append(
                        f"{other}: entry '{key}' placeholder mismatch vs {LOCALE_FILES[0]} "
                        f"({dict(other_ph)} != {dict(ref_ph)})"
                    )

    if strict_warnings and warnings:
        errors.extend([f"[strict-warning] {w}" for w in warnings])

    return {
        "locales_dir": str(locales_dir),
        "passed": len(errors) == 0,
        "min_entries": min_entries,
        "max_page_cols": max_page_cols,
        "counts": counts,
        "error_count": len(errors),
        "warning_count": len(warnings),
        "errors": errors,
        "warnings": warnings,
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Validate Viewtiful Joe WinPort UTF-8 locale dictionaries"
    )
    parser.add_argument(
        "locales_dir",
        nargs="?",
        default="assets/locales",
        help="Path to directory containing zh_CN.json, en_US.json, ja_JP.json",
    )
    parser.add_argument(
        "--min-entries",
        type=int,
        default=150,
        help="Minimum required entries per locale file (default: 150)",
    )
    parser.add_argument(
        "--max-page-cols",
        type=int,
        default=160,
        help="Soft display-column budget per dialogue page (default: 160; 0 disables)",
    )
    parser.add_argument(
        "--strict-warnings",
        action="store_true",
        help="Promote width and punctuation warnings to validation errors",
    )
    args = parser.parse_args(argv)

    result = validate_locales_dir(
        Path(args.locales_dir).resolve(),
        min_entries=args.min_entries,
        max_page_cols=args.max_page_cols,
        strict_warnings=args.strict_warnings,
    )
    print(json.dumps(result, ensure_ascii=False, indent=2))
    return 0 if result["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())

#!/usr/bin/env python3
"""Static glossary consistency and CJK punctuation linter for Viewtiful Joe locales."""

from __future__ import annotations

import argparse
import dataclasses
import glob
import json
import os
import re
import sys
from typing import Dict, List, Optional, Sequence, Set, Tuple

VALID_PALETTES: Set[str] = {
    "DialogueWhite",
    "HeroRed",
    "VfxGold",
    "AlertYellow",
    "SystemCyan",
}

VALID_SCOPES: Set[str] = {
    "StoryDialogue",
    "FunctionalMenu",
    "SystemPrompt",
    "StylizedArtSkip",
}

# Canonical Viewtiful Joe glossary rules: (forbidden_regex, canonical_term, languages, message)
GLOSSARY_RULES: Sequence[Tuple[re.Pattern[str], str, Set[str], str]] = (
    (
        re.compile(r"\b(?:vfx|Vfx|V\.F\.X\.?)\b"),
        "VFX",
        {"zh_CN", "en_US", "ja_JP"},
        "Use uppercase 'VFX' consistently.",
    ),
    (
        re.compile(r"\b(?:Viewtifull|Veautiful|Beautifull)\b", re.IGNORECASE),
        "Viewtiful",
        {"zh_CN", "en_US", "ja_JP"},
        "Misspelled 'Viewtiful'.",
    ),
    (
        re.compile(r"\b(?:mach\s+speed|MACH\s+speed|Mach\s+speed)\b"),
        "Mach Speed",
        {"zh_CN", "en_US"},
        "Use 'Mach Speed' (or all-caps 'MACH SPEED' in HUD tags).",
    ),
    (
        re.compile(r"(?:蓝船长|蓝色队长)"),
        "蓝队长",
        {"zh_CN"},
        "Use canonical Chinese term '蓝队长' for Captain Blue.",
    ),
    (
        re.compile(r"(?:西尔维亚|席尔薇娅|希尔薇亚)"),
        "希尔维娅",
        {"zh_CN"},
        "Use canonical Chinese term '希尔维娅' for Silvia/Sylvia.",
    ),
    (
        re.compile(r"\bCapt\.\s*Blue\b", re.IGNORECASE),
        "Captain Blue",
        {"en_US"},
        "Use full canonical name 'Captain Blue'.",
    ),
    (
        re.compile(r"\b6\s*Majin\b", re.IGNORECASE),
        "Six Majin",
        {"en_US"},
        "Use canonical spelling 'Six Majin'.",
    ),
)

# Detects half-width ASCII punctuation immediately adjacent to CJK characters
CJK_RANGE = r"\u3040-\u30ff\u3400-\u9fff"
HALFWIDTH_IN_CJK_RE = re.compile(
    rf"(?:[{CJK_RANGE}][,?!;:](?![0-9])|(?<![A-Za-z0-9])[,?!;:][{CJK_RANGE}])"
)
# Whitelisted English arcade callouts / aspect ratios / tags that may legitimately contain ASCII punctuation
SAFE_ASCII_SUBSTRINGS_RE = re.compile(
    r"(?:VIEWTIFUL!|AWESOME!|COOL!|AMAZING!|GOOD!|K\.O\.!|4:3|16:9|21:9|<04>)"
)


@dataclasses.dataclass
class LintIssue:
    severity: str  # "ERROR" or "WARN"
    code: str
    file_path: str
    key: str
    lang: str
    message: str


def display_cols(text: str) -> int:
    return sum(2 if ord(ch) > 0x7F else 1 for ch in text)


def lint_text_value(
    file_path: str,
    key: str,
    lang: str,
    text: str,
    max_page_cols: int = 160,
) -> List[LintIssue]:
    issues: List[LintIssue] = []
    if not isinstance(text, str) or not text.strip():
        issues.append(LintIssue("ERROR", "EMPTY_TEXT", file_path, key, lang, "Text value is empty."))
        return issues

    # 1. Page width limit (<04> split)
    for page_idx, page in enumerate(text.split("<04>")):
        cols = display_cols(page)
        if cols > max_page_cols:
            issues.append(
                LintIssue(
                    "ERROR",
                    "PAGE_OVERFLOW",
                    file_path,
                    key,
                    lang,
                    f"Page {page_idx} has {cols} display cols (limit {max_page_cols}).",
                )
            )

    # 2. Glossary consistency checks
    for pattern, canonical, langs, msg in GLOSSARY_RULES:
        if lang in langs and pattern.search(text):
            issues.append(
                LintIssue(
                    "ERROR",
                    "GLOSSARY_MISMATCH",
                    file_path,
                    key,
                    lang,
                    f"{msg} (expected '{canonical}')",
                )
            )

    # 3. Half-width ASCII punctuation directly adjacent to CJK characters
    if lang in ("zh_CN", "ja_JP"):
        scrubbed = SAFE_ASCII_SUBSTRINGS_RE.sub("", text)
        m = HALFWIDTH_IN_CJK_RE.search(scrubbed)
        if m:
            issues.append(
                LintIssue(
                    "ERROR",
                    "HALFWIDTH_CJK_PUNCT",
                    file_path,
                    key,
                    lang,
                    f"Half-width ASCII punctuation near CJK character: '{m.group(0)}'",
                )
            )

    return issues


def _infer_lang_from_filename(file_path: str) -> str:
    stem = os.path.splitext(os.path.basename(file_path))[0]
    if stem in ("zh_CN", "en_US", "ja_JP"):
        return stem
    return "zh_CN"


def lint_locale_file(
    file_path: str,
    seen_patch_keys: Optional[Dict[str, str]] = None,
    base_keys: Optional[Set[str]] = None,
    max_page_cols: int = 160,
) -> Tuple[int, List[LintIssue]]:
    issues: List[LintIssue] = []
    try:
        with open(file_path, "rb") as f:
            raw = f.read()
    except OSError as exc:
        return 0, [LintIssue("ERROR", "IO_ERROR", file_path, "*", "*", str(exc))]

    if raw.startswith(b"\xef\xbb\xbf"):
        issues.append(LintIssue("ERROR", "UTF8_BOM", file_path, "*", "*", "UTF-8 BOM is forbidden."))
        raw = raw[3:]

    try:
        data = json.loads(raw.decode("utf-8"))
    except (UnicodeDecodeError, json.JSONDecodeError) as exc:
        return 0, [LintIssue("ERROR", "INVALID_JSON", file_path, "*", "*", str(exc))]

    if not isinstance(data, dict):
        return 0, [LintIssue("ERROR", "INVALID_SCHEMA", file_path, "*", "*", "Top-level JSON must be object.")]

    is_patch = "patch_id" in data and ("entries" in data or "locales" in data)
    if "patch_id" in data and not isinstance(data.get("entries"), dict) and isinstance(data.get("locales"), dict):
        loc_map = data["locales"]
        zh_entries = loc_map.get("zh_CN", {}) if isinstance(loc_map.get("zh_CN"), dict) else {}
        entries = {}
        for k, zh_val in zh_entries.items():
            if not isinstance(zh_val, dict):
                continue
            item = {
                "palette": zh_val.get("palette"),
                "scope": zh_val.get("scope"),
            }
            for lang in ("zh_CN", "en_US", "ja_JP"):
                l_dict = loc_map.get(lang, {})
                if isinstance(l_dict, dict) and isinstance(l_dict.get(k), dict) and "text" in l_dict[k]:
                    item[lang] = l_dict[k]["text"]
            entries[k] = item
    else:
        entries = data.get("entries", data) if isinstance(data.get("entries"), dict) else data
    entry_count = 0

    for key, val in entries.items():
        if not isinstance(val, dict):
            continue
        entry_count += 1

        palette = val.get("palette")
        if palette is not None and palette not in VALID_PALETTES:
            issues.append(
                LintIssue("ERROR", "INVALID_PALETTE", file_path, key, "*", f"Unknown palette '{palette}'.")
            )

        scope = val.get("scope")
        if scope is not None and scope not in VALID_SCOPES:
            issues.append(
                LintIssue("ERROR", "INVALID_SCOPE", file_path, key, "*", f"Unknown scope '{scope}'.")
            )

        if is_patch:
            if base_keys is not None and key in base_keys:
                issues.append(
                    LintIssue("ERROR", "DUPLICATE_BASE_KEY", file_path, key, "*", "Patch key duplicates base locale.")
                )
            if seen_patch_keys is not None:
                if key in seen_patch_keys:
                    issues.append(
                        LintIssue(
                            "ERROR",
                            "DUPLICATE_PATCH_KEY",
                            file_path,
                            key,
                            "*",
                            f"Duplicate patch key already defined in {seen_patch_keys[key]}.",
                        )
                    )
                else:
                    seen_patch_keys[key] = os.path.basename(file_path)

            for lang in ("zh_CN", "en_US", "ja_JP"):
                if lang not in val:
                    issues.append(
                        LintIssue("ERROR", "MISSING_LANG", file_path, key, lang, f"Missing '{lang}' translation.")
                    )
                else:
                    issues.extend(lint_text_value(file_path, key, lang, val[lang], max_page_cols))
        else:
            lang = _infer_lang_from_filename(file_path)
            if "text" in val:
                issues.extend(lint_text_value(file_path, key, lang, val["text"], max_page_cols))
            else:
                for l_key in ("zh_CN", "en_US", "ja_JP"):
                    if l_key in val:
                        issues.extend(lint_text_value(file_path, key, l_key, val[l_key], max_page_cols))

    return entry_count, issues


def lint_directories(
    locales_dir: Optional[str] = None,
    patches_dir: Optional[str] = None,
    max_page_cols: int = 160,
) -> Dict[str, object]:
    total_entries = 0
    all_issues: List[LintIssue] = []
    base_keys: Set[str] = set()
    scanned_files: List[str] = []

    if locales_dir and os.path.isdir(locales_dir):
        for path in sorted(glob.glob(os.path.join(locales_dir, "*.json"))):
            scanned_files.append(path)
            cnt, file_issues = lint_locale_file(path, max_page_cols=max_page_cols)
            total_entries += cnt
            all_issues.extend(file_issues)
            try:
                with open(path, "r", encoding="utf-8") as f:
                    d = json.load(f)
                entries = d.get("entries", d) if isinstance(d.get("entries"), dict) else d
                if isinstance(entries, dict):
                    base_keys.update(entries.keys())
            except Exception:
                pass

    seen_patch_keys: Dict[str, str] = {}
    if patches_dir and os.path.isdir(patches_dir):
        for path in sorted(glob.glob(os.path.join(patches_dir, "*.json"))):
            scanned_files.append(path)
            cnt, file_issues = lint_locale_file(
                path,
                seen_patch_keys=seen_patch_keys,
                base_keys=base_keys,
                max_page_cols=max_page_cols,
            )
            total_entries += cnt
            all_issues.extend(file_issues)

    error_count = sum(1 for i in all_issues if i.severity == "ERROR")
    warn_count = sum(1 for i in all_issues if i.severity == "WARN")
    return {
        "files_scanned": len(scanned_files),
        "entries_checked": total_entries,
        "error_count": error_count,
        "warning_count": warn_count,
        "issues": [dataclasses.asdict(i) for i in all_issues],
    }


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = argparse.ArgumentParser(description="Viewtiful Joe locale glossary & CJK punctuation linter")
    parser.add_argument("--locales-dir", default="assets/locales", help="Base locale JSON directory")
    parser.add_argument("--patches-dir", default="assets/locales/patches", help="Delta patch JSON directory")
    parser.add_argument("--max-page-cols", type=int, default=160, help="Max display columns per <04> page")
    parser.add_argument("--json-report", default="", help="Optional path to write JSON lint report")
    args = parser.parse_args(argv)

    summary = lint_directories(args.locales_dir, args.patches_dir, args.max_page_cols)
    if args.json_report:
        with open(args.json_report, "w", encoding="utf-8") as f:
            json.dump(summary, f, ensure_ascii=False, indent=2)
            f.write("\n")

    print(
        f"vj_locale_glossary_lint: files={summary['files_scanned']} "
        f"entries={summary['entries_checked']} errors={summary['error_count']} "
        f"warnings={summary['warning_count']}"
    )
    for issue in summary["issues"]:
        print(f"  [{issue['severity']}] {issue['code']} {issue['key']}.{issue['lang']}: {issue['message']}")
    return 0 if summary["error_count"] == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())

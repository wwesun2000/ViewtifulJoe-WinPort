#!/usr/bin/env python3
"""Trilingual Diff Bundle Exporter & Reviewed CSV/JSON Importer for Viewtiful Joe WinPort.

Supports:
  1. Exporting selected key-prefix subsets or asymmetric missing keys across
     assets/locales/{zh_CN,en_US,ja_JP}.json into reviewable UTF-8 (no BOM) CSV or JSON.
  2. Re-importing reviewed CSV or JSON bundles back into trilingual locale files
     (or a delta patch JSON) while strictly enforcing:
     - <04> pagination segment width <= 160 display columns (CJK=2, ASCII=1)
     - Zero accidental printf sequences like '% f' (percent + whitespace + conversion letter)
     - Non-empty translations, valid palette/scope tokens, and zero raw C0 control bytes.
"""

from __future__ import annotations

import argparse
import csv
import json
import pathlib
import re
import sys
from typing import Any, Dict, Iterable, List, Optional, Sequence, Set, Tuple

LOCALES: Tuple[str, ...] = ("zh_CN", "en_US", "ja_JP")
VALID_PALETTES: Set[str] = {
    "DialogueWhite",
    "HeroRed",
    "VfxGold",
    "AlertYellow",
    "SystemCyan",
    "OutlineBlack",
    "ShadowDark",
}
VALID_SCOPES: Set[str] = {
    "StoryDialogue",
    "FunctionalMenu",
    "SystemPrompt",
    "StylizedArtSkip",
}
CSV_COLUMNS: Tuple[str, ...] = (
    "key",
    "palette",
    "scope",
    "page_tag",
    "zh_CN",
    "en_US",
    "ja_JP",
    "status",
)

RAW_C0_RE = re.compile(r"[\x00-\x08\x0b\x0c\x0e-\x1f]")
ACCIDENTAL_PRINTF_RE = re.compile(r"%\s+[diuoxXfFeEgGsc]")
CONTROL_CODE_RE = re.compile(r"<(?!04>)[0-9A-Fa-f]{2}>")


def display_cols(text: str) -> int:
    return sum(2 if ord(ch) > 0x7F else 1 for ch in text)


def validate_entry_fields(
    key: str,
    entry: Dict[str, Any],
    *,
    max_page_cols: int = 160,
    require_all_locales: bool = True,
) -> List[str]:
    errors: List[str] = []
    if not isinstance(key, str) or not key.strip():
        return ["Entry key must be a non-empty string."]

    palette = str(entry.get("palette", "DialogueWhite"))
    scope = str(entry.get("scope", "StoryDialogue"))
    page_tag = str(entry.get("page_tag", "04"))

    if palette not in VALID_PALETTES:
        errors.append(f"{key}: invalid palette '{palette}'")
    if scope not in VALID_SCOPES:
        errors.append(f"{key}: invalid scope '{scope}'")
    if not page_tag.strip():
        errors.append(f"{key}: empty page_tag")

    for loc in LOCALES:
        val = entry.get(loc, "")
        if not isinstance(val, str) or not val.strip():
            if require_all_locales:
                errors.append(f"{key} ({loc}): missing or empty translation")
            continue
        if RAW_C0_RE.search(val):
            errors.append(f"{key} ({loc}): contains raw C0 control byte")
        if CONTROL_CODE_RE.search(val):
            errors.append(f"{key} ({loc}): contains leaked hex control code")
        if ACCIDENTAL_PRINTF_RE.search(val):
            errors.append(
                f"{key} ({loc}): contains accidental printf sequence ('% <letter>'); "
                "use 'percent' instead"
            )
        pages = val.split("<04>")
        for idx, page in enumerate(pages):
            if not page.strip():
                errors.append(f"{key} ({loc}): empty <04> page segment at index {idx}")
            cols = display_cols(page)
            if cols > max_page_cols:
                errors.append(
                    f"{key} ({loc}): <04> page {idx} has {cols} display cols (limit {max_page_cols})"
                )

    return errors


def load_locale_bundle(locales_dir: pathlib.Path) -> Dict[str, Dict[str, Any]]:
    docs: Dict[str, Dict[str, Any]] = {}
    for loc in LOCALES:
        path = locales_dir / f"{loc}.json"
        if not path.is_file():
            raise FileNotFoundError(f"Missing locale file: {path}")
        raw = path.read_bytes()
        if raw.startswith(b"\xef\xbb\xbf"):
            raise ValueError(f"Locale file has forbidden UTF-8 BOM: {path}")
        data = json.loads(raw.decode("utf-8"))
        if not isinstance(data, dict) or not isinstance(data.get("entries"), dict):
            raise ValueError(f"Locale file {path} missing 'entries' object")
        docs[loc] = data
    return docs


def extract_diff_rows(
    docs: Dict[str, Dict[str, Any]],
    *,
    prefixes: Optional[Sequence[str]] = None,
    asymmetric_only: bool = False,
) -> List[Dict[str, str]]:
    all_keys: Set[str] = set()
    for loc in LOCALES:
        all_keys.update(docs[loc]["entries"].keys())

    norm_prefixes = [p for p in (prefixes or []) if p]
    rows: List[Dict[str, str]] = []

    for key in sorted(all_keys):
        if norm_prefixes and not any(key.startswith(p) for p in norm_prefixes):
            continue

        present = {loc: key in docs[loc]["entries"] for loc in LOCALES}
        is_asymmetric = not all(present.values())
        if asymmetric_only and not is_asymmetric:
            continue

        meta_src: Dict[str, Any] = {}
        for loc in LOCALES:
            if present[loc] and isinstance(docs[loc]["entries"][key], dict):
                meta_src = docs[loc]["entries"][key]
                break

        row = {
            "key": key,
            "palette": str(meta_src.get("palette", "DialogueWhite")),
            "scope": str(meta_src.get("scope", "StoryDialogue")),
            "page_tag": str(meta_src.get("page_tag", "04")),
            "zh_CN": str(docs["zh_CN"]["entries"].get(key, {}).get("text", "")),
            "en_US": str(docs["en_US"]["entries"].get(key, {}).get("text", "")),
            "ja_JP": str(docs["ja_JP"]["entries"].get(key, {}).get("text", "")),
            "status": "asymmetric_missing" if is_asymmetric else "symmetric",
        }
        rows.append(row)

    return rows


def export_bundle(
    locales_dir: pathlib.Path,
    output_path: pathlib.Path,
    *,
    fmt: str = "json",
    prefixes: Optional[Sequence[str]] = None,
    asymmetric_only: bool = False,
) -> Dict[str, Any]:
    docs = load_locale_bundle(locales_dir)
    rows = extract_diff_rows(docs, prefixes=prefixes, asymmetric_only=asymmetric_only)
    output_path.parent.mkdir(parents=True, exist_ok=True)

    if fmt == "csv":
        with output_path.open("w", encoding="utf-8", newline="") as f:
            writer = csv.DictWriter(f, fieldnames=list(CSV_COLUMNS))
            writer.writeheader()
            writer.writerows(rows)
    elif fmt == "json":
        payload = {
            "schema_version": "1.0.0",
            "prefixes": list(prefixes or []),
            "asymmetric_only": asymmetric_only,
            "count": len(rows),
            "entries": {
                r["key"]: {
                    "palette": r["palette"],
                    "scope": r["scope"],
                    "page_tag": r["page_tag"],
                    "zh_CN": r["zh_CN"],
                    "en_US": r["en_US"],
                    "ja_JP": r["ja_JP"],
                }
                for r in rows
            },
        }
        output_path.write_text(
            json.dumps(payload, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
        )
    else:
        raise ValueError(f"Unsupported export format '{fmt}'; use 'csv' or 'json'.")

    return {"exported_count": len(rows), "format": fmt, "output_path": str(output_path)}


def load_reviewed_bundle(input_path: pathlib.Path) -> Dict[str, Dict[str, str]]:
    raw = input_path.read_bytes()
    if raw.startswith(b"\xef\xbb\xbf"):
        raise ValueError(f"Reviewed bundle has forbidden UTF-8 BOM: {input_path}")
    text = raw.decode("utf-8")

    suffix = input_path.suffix.lower()
    entries: Dict[str, Dict[str, str]] = {}
    if suffix == ".csv":
        reader = csv.DictReader(text.splitlines())
        for row in reader:
            key = (row.get("key") or "").strip()
            if not key:
                continue
            entries[key] = {
                "palette": (row.get("palette") or "DialogueWhite").strip(),
                "scope": (row.get("scope") or "StoryDialogue").strip(),
                "page_tag": (row.get("page_tag") or "04").strip(),
                "zh_CN": row.get("zh_CN") or "",
                "en_US": row.get("en_US") or "",
                "ja_JP": row.get("ja_JP") or "",
            }
    elif suffix == ".json":
        data = json.loads(text)
        raw_entries = data.get("entries")
        if not isinstance(raw_entries, dict):
            raise ValueError(f"Reviewed JSON {input_path} missing 'entries' object")
        for key, val in raw_entries.items():
            if not isinstance(val, dict):
                raise ValueError(f"Reviewed JSON entry '{key}' must be an object")
            entries[key] = {
                "palette": str(val.get("palette", "DialogueWhite")),
                "scope": str(val.get("scope", "StoryDialogue")),
                "page_tag": str(val.get("page_tag", "04")),
                "zh_CN": str(val.get("zh_CN", "")),
                "en_US": str(val.get("en_US", "")),
                "ja_JP": str(val.get("ja_JP", "")),
            }
    else:
        raise ValueError(f"Unsupported reviewed bundle extension '{suffix}'; expected .csv or .json")
    return entries


def import_reviewed_bundle(
    input_path: pathlib.Path,
    locales_dir: pathlib.Path,
    *,
    max_page_cols: int = 160,
    dry_run: bool = False,
) -> Dict[str, Any]:
    reviewed = load_reviewed_bundle(input_path)
    if not reviewed:
        raise ValueError("Reviewed bundle contains zero entries.")

    all_errors: List[str] = []
    for key, item in reviewed.items():
        all_errors.extend(
            validate_entry_fields(key, item, max_page_cols=max_page_cols, require_all_locales=True)
        )
    if all_errors:
        raise ValueError("Validation failed:\n  " + "\n  ".join(all_errors[:25]))

    docs = load_locale_bundle(locales_dir)
    stats: Dict[str, Dict[str, int]] = {}
    for loc in LOCALES:
        entries = docs[loc]["entries"]
        added = 0
        updated = 0
        for key, item in reviewed.items():
            rec = {
                "text": item[loc],
                "palette": item["palette"],
                "page_tag": item["page_tag"],
                "scope": item["scope"],
            }
            if key in entries:
                updated += 1
            else:
                added += 1
            entries[key] = rec
        if not dry_run:
            target = locales_dir / f"{loc}.json"
            target.write_text(
                json.dumps(docs[loc], ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
            )
        stats[loc] = {"added": added, "updated": updated, "total": len(entries)}

    return {
        "imported_keys": len(reviewed),
        "dry_run": dry_run,
        "locales": stats,
    }


def build_arg_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Export and re-import reviewed Viewtiful Joe trilingual locale diff bundles."
    )
    sub = parser.add_subparsers(dest="command", required=True)

    p_exp = sub.add_parser("export", help="Export selected prefix or asymmetric keys to CSV/JSON.")
    p_exp.add_argument("--locales-dir", type=pathlib.Path, default=pathlib.Path("assets/locales"))
    p_exp.add_argument("--out", type=pathlib.Path, required=True)
    p_exp.add_argument("--format", choices=("csv", "json"), default="json")
    p_exp.add_argument("--prefix", action="append", default=[])
    p_exp.add_argument("--asymmetric-only", action="store_true")

    p_imp = sub.add_parser("import", help="Validate and re-import reviewed CSV/JSON into locales.")
    p_imp.add_argument("--locales-dir", type=pathlib.Path, default=pathlib.Path("assets/locales"))
    p_imp.add_argument("--in", dest="input_path", type=pathlib.Path, required=True)
    p_imp.add_argument("--max-page-cols", type=int, default=160)
    p_imp.add_argument("--dry-run", action="store_true")

    return parser


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = build_arg_parser()
    args = parser.parse_args(argv)
    try:
        if args.command == "export":
            res = export_bundle(
                args.locales_dir,
                args.out,
                fmt=args.format,
                prefixes=args.prefix,
                asymmetric_only=args.asymmetric_only,
            )
            print(json.dumps(res, ensure_ascii=False, indent=2))
            return 0
        if args.command == "import":
            res = import_reviewed_bundle(
                args.input_path,
                args.locales_dir,
                max_page_cols=args.max_page_cols,
                dry_run=args.dry_run,
            )
            print(json.dumps(res, ensure_ascii=False, indent=2))
            return 0
    except (OSError, ValueError, json.JSONDecodeError) as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

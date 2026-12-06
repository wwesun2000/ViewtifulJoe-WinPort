#!/usr/bin/env python3
"""Master Trilingual Locale Dictionary Compactor, Sorter, Dedup & CSV/PO Exporter.

Audits and compacts `assets/locales/*.json` (zh_CN, en_US, ja_JP) and `patches/*.json`:
  - Strict UTF-8 without BOM verification.
  - Duplicate JSON key detection within files and across patch overlays.
  - Trilingual key-set symmetry verification across zh_CN / en_US / ja_JP.
  - Printf hazard scan (`%` followed by whitespace + letter, e.g. `200% for`).
  - Alphabetical deterministic key sorting with `--dry-run` unified diff preview or `--apply`.
  - Optional CSV (`--export-csv`) and Gettext PO (`--export-po`) export.
"""

from __future__ import annotations

import argparse
import csv
import difflib
import json
import pathlib
import re
from typing import Any, Dict, List, Optional, Sequence, Set, Tuple

LOCALE_FILES: Tuple[str, ...] = ("zh_CN.json", "en_US.json", "ja_JP.json")
PERCENT_SPACE_ALPHA_RE = re.compile(r"%\s+[A-Za-z]")


def load_json_strict(path: pathlib.Path, errors: List[str]) -> Dict[str, Any]:
    raw = path.read_bytes()
    if raw.startswith(b"\xef\xbb\xbf"):
        errors.append(f"{path.name}: UTF-8 BOM detected (must be UTF-8 without BOM)")
        raw = raw[3:]

    def _pairs_hook(pairs: List[Tuple[str, Any]]) -> Dict[str, Any]:
        out: Dict[str, Any] = {}
        for k, v in pairs:
            if k in out:
                errors.append(f"{path.name}: duplicate JSON key '{k}'")
            out[k] = v
        return out

    try:
        parsed = json.loads(raw.decode("utf-8"), object_pairs_hook=_pairs_hook)
    except (UnicodeDecodeError, json.JSONDecodeError) as exc:
        errors.append(f"{path.name}: malformed JSON ({exc})")
        return {}
    if not isinstance(parsed, dict):
        errors.append(f"{path.name}: root must be a JSON object")
        return {}
    return parsed


def extract_entries_map(data: Dict[str, Any]) -> Tuple[Dict[str, Any], bool]:
    if "entries" in data and isinstance(data["entries"], dict):
        return data["entries"], True
    return data, False


def extract_entry_text(val: Any) -> str:
    if isinstance(val, str):
        return val
    if isinstance(val, dict):
        for k in ("text", "zh_CN", "en_US", "ja_JP"):
            if isinstance(val.get(k), str):
                return val[k]
    return ""


def sort_locale_object(data: Dict[str, Any]) -> Dict[str, Any]:
    if "entries" in data and isinstance(data["entries"], dict):
        out: Dict[str, Any] = {}
        for k in sorted(data.keys()):
            if k == "entries":
                out["entries"] = {ek: data["entries"][ek] for ek in sorted(data["entries"].keys())}
            else:
                out[k] = data[k]
        return out
    return {k: data[k] for k in sorted(data.keys())}


def audit_and_compact(
    locales_dir: pathlib.Path,
    patches_dir: Optional[pathlib.Path] = None,
    apply: bool = False,
    export_csv: Optional[pathlib.Path] = None,
    export_po: Optional[pathlib.Path] = None,
) -> Dict[str, Any]:
    errors: List[str] = []
    warnings: List[str] = []
    diffs: Dict[str, str] = {}
    locale_maps: Dict[str, Dict[str, Any]] = {}
    locale_entries: Dict[str, Dict[str, Any]] = {}
    files_changed: List[str] = []

    for fname in LOCALE_FILES:
        fpath = locales_dir / fname
        if not fpath.is_file():
            errors.append(f"Missing locale file: {fname}")
            continue
        original_text = fpath.read_text(encoding="utf-8", errors="replace")
        data = load_json_strict(fpath, errors)
        locale_maps[fname] = data
        entries, _ = extract_entries_map(data)
        locale_entries[fname] = entries

        for k, v in entries.items():
            txt = extract_entry_text(v)
            if PERCENT_SPACE_ALPHA_RE.search(txt):
                errors.append(f"{fname}: entry '{k}' contains printf hazard '% <alpha>'")

        sorted_obj = sort_locale_object(data)
        compacted_text = json.dumps(sorted_obj, ensure_ascii=False, indent=2) + "\n"
        if compacted_text != original_text:
            diff_lines = list(
                difflib.unified_diff(
                    original_text.splitlines(keepends=True),
                    compacted_text.splitlines(keepends=True),
                    fromfile=f"a/{fname}",
                    tofile=f"b/{fname}",
                )
            )
            diffs[fname] = "".join(diff_lines)
            files_changed.append(fname)
            if apply:
                fpath.write_text(compacted_text, encoding="utf-8")

    # Symmetry check across present locales
    if len(locale_entries) >= 2:
        all_keys: Set[str] = set()
        for emap in locale_entries.values():
            all_keys.update(emap.keys())
        for fname, emap in locale_entries.items():
            missing = sorted(all_keys - set(emap.keys()))
            for mk in missing:
                errors.append(f"{fname}: missing symmetric key '{mk}'")

    # Cross-patch duplicate key detection
    patch_key_owners: Dict[str, str] = {}
    patches_scanned = 0
    if patches_dir is not None and patches_dir.is_dir():
        for pfile in sorted(patches_dir.glob("*.json")):
            patches_scanned += 1
            pdata = load_json_strict(pfile, errors)
            pentries, _ = extract_entries_map(pdata)
            for pk, pv in pentries.items():
                if pk in patch_key_owners:
                    errors.append(
                        f"Duplicate patch key '{pk}' in '{pfile.name}' (already defined in '{patch_key_owners[pk]}')"
                    )
                else:
                    patch_key_owners[pk] = pfile.name
                if isinstance(pv, dict):
                    for lang_k in ("zh_CN", "en_US", "ja_JP"):
                        lval = pv.get(lang_k)
                        if isinstance(lval, str) and PERCENT_SPACE_ALPHA_RE.search(lval):
                            errors.append(
                                f"{pfile.name}: entry '{pk}' ({lang_k}) contains printf hazard '% <alpha>'"
                            )
                elif isinstance(pv, str) and PERCENT_SPACE_ALPHA_RE.search(pv):
                    errors.append(f"{pfile.name}: entry '{pk}' contains printf hazard '% <alpha>'")

    # Optional CSV export
    if export_csv is not None and locale_entries:
        export_csv.parent.mkdir(parents=True, exist_ok=True)
        all_sorted_keys = sorted(set().union(*(m.keys() for m in locale_entries.values())))
        with export_csv.open("w", encoding="utf-8", newline="") as f:
            writer = csv.writer(f)
            writer.writerow(["key", "zh_CN", "en_US", "ja_JP"])
            for k in all_sorted_keys:
                writer.writerow(
                    [
                        k,
                        extract_entry_text(locale_entries.get("zh_CN.json", {}).get(k, "")),
                        extract_entry_text(locale_entries.get("en_US.json", {}).get(k, "")),
                        extract_entry_text(locale_entries.get("ja_JP.json", {}).get(k, "")),
                    ]
                )

    # Optional Gettext PO export (en_US -> zh_CN)
    if export_po is not None and locale_entries:
        export_po.parent.mkdir(parents=True, exist_ok=True)
        all_sorted_keys = sorted(set().union(*(m.keys() for m in locale_entries.values())))
        po_lines = ['msgid ""', 'msgstr ""', '"Content-Type: text/plain; charset=UTF-8\\n"', ""]
        for k in all_sorted_keys:
            src_txt = extract_entry_text(locale_entries.get("en_US.json", {}).get(k, k)).replace('"', '\\"')
            dst_txt = extract_entry_text(locale_entries.get("zh_CN.json", {}).get(k, "")).replace('"', '\\"')
            po_lines.append(f"#. key: {k}")
            po_lines.append(f'msgid "{src_txt}"')
            po_lines.append(f'msgstr "{dst_txt}"')
            po_lines.append("")
        export_po.write_text("\n".join(po_lines), encoding="utf-8")

    return {
        "ok": len(errors) == 0,
        "mode": "apply" if apply else "dry-run",
        "locales_scanned": len(locale_entries),
        "patches_scanned": patches_scanned,
        "files_needing_compaction": files_changed,
        "error_count": len(errors),
        "errors": errors,
        "warnings": warnings,
        "diffs": diffs,
    }


def build_arg_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Compact, sort, deduplicate, and export Viewtiful Joe trilingual locale dictionaries."
    )
    parser.add_argument("--locales-dir", type=pathlib.Path, default=pathlib.Path("assets/locales"))
    parser.add_argument("--patches-dir", type=pathlib.Path, default=pathlib.Path("patches"))
    parser.add_argument("--apply", action="store_true", help="Write sorted/compacted JSON in-place.")
    parser.add_argument("--export-csv", type=pathlib.Path, default=None)
    parser.add_argument("--export-po", type=pathlib.Path, default=None)
    parser.add_argument("--json-out", type=pathlib.Path, default=None)
    return parser


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = build_arg_parser()
    args = parser.parse_args(argv)
    report = audit_and_compact(
        locales_dir=args.locales_dir,
        patches_dir=args.patches_dir,
        apply=args.apply,
        export_csv=args.export_csv,
        export_po=args.export_po,
    )
    rendered = json.dumps(report, ensure_ascii=False, indent=2) + "\n"
    if args.json_out is not None:
        args.json_out.parent.mkdir(parents=True, exist_ok=True)
        args.json_out.write_text(rendered, encoding="utf-8")
    print(rendered, end="")
    return 0 if report["ok"] else 1


if __name__ == "__main__":
    raise SystemExit(main())

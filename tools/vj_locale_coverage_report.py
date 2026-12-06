#!/usr/bin/env python3
"""Trilingual Locale Coverage, Prefix, <04> Pagination & Palette Reporter for Viewtiful Joe."""

from __future__ import annotations

import argparse
import collections
import json
import sys
import unicodedata
from pathlib import Path
from typing import Any, Dict, List


def display_cols(text: str) -> int:
    cols = 0
    for ch in text:
        if ch in ("\r", "\n"):
            continue
        ea = unicodedata.east_asian_width(ch)
        cols += 2 if ea in ("F", "W") else 1
    return cols


def extract_key_prefix(key: str) -> str:
    parts = key.split("_")
    if len(parts) >= 2 and parts[0] in ("W2", "W3", "VJ"):
        return f"{parts[0]}_{parts[1]}_"
    if len(parts) >= 2:
        return f"{parts[0]}_"
    return "OTHER"


def bucket_cols(max_cols: int) -> str:
    if max_cols <= 40:
        return "0-40"
    if max_cols <= 80:
        return "41-80"
    if max_cols <= 120:
        return "81-120"
    if max_cols <= 160:
        return "121-160"
    return ">160"


def load_json_stripped(path: Path) -> Dict[str, Any]:
    raw = path.read_bytes()
    if raw.startswith(b"\xef\xbb\xbf"):
        raw = raw[3:]
    data = json.loads(raw.decode("utf-8"))
    return data if isinstance(data, dict) else {}


def analyze_locales(locales_dir: Path) -> Dict[str, Any]:
    prefix_counts: collections.Counter[str] = collections.Counter()
    palette_counts: collections.Counter[str] = collections.Counter()
    scope_counts: collections.Counter[str] = collections.Counter()
    col_histogram: collections.Counter[str] = collections.Counter(
        {"0-40": 0, "41-80": 0, "81-120": 0, "121-160": 0, ">160": 0}
    )

    single_page_entries = 0
    multi_page_entries = 0
    total_pages = 0
    max_observed_page_cols = 0
    overflow_entries: List[str] = []
    files_scanned: List[str] = []
    seen_keys: Dict[str, Dict[str, Any]] = {}

    def ingest_entry(key: str, val: Any) -> None:
        nonlocal single_page_entries, multi_page_entries, total_pages, max_observed_page_cols
        if key in seen_keys:
            return
        seen_keys[key] = val if isinstance(val, dict) else {"text": str(val)}

        prefix_counts[extract_key_prefix(key)] += 1

        palette = "DialogueWhite"
        scope = "FunctionalMenu"
        texts: List[str] = []

        if isinstance(val, dict):
            palette = str(val.get("palette", "DialogueWhite"))
            scope = str(val.get("scope", "FunctionalMenu"))
            for lang in ("zh_CN", "en_US", "ja_JP"):
                if isinstance(val.get(lang), str):
                    texts.append(val[lang])
            if not texts and isinstance(val.get("text"), str):
                texts.append(val["text"])
        elif isinstance(val, str):
            texts.append(val)

        palette_counts[palette] += 1
        scope_counts[scope] += 1

        entry_max_pages = 1
        entry_max_cols = 0
        for txt in texts:
            pages = txt.split("<04>")
            if len(pages) > entry_max_pages:
                entry_max_pages = len(pages)
            for pg in pages:
                c = display_cols(pg)
                if c > entry_max_cols:
                    entry_max_cols = c

        total_pages += entry_max_pages
        if entry_max_pages > 1:
            multi_page_entries += 1
        else:
            single_page_entries += 1

        if entry_max_cols > max_observed_page_cols:
            max_observed_page_cols = entry_max_cols
        if entry_max_cols > 160:
            overflow_entries.append(key)
        col_histogram[bucket_cols(entry_max_cols)] += 1

    # 1. Scan base zh_CN.json (or any base *.json)
    if locales_dir.is_dir():
        base_zh = locales_dir / "zh_CN.json"
        base_files = [base_zh] if base_zh.is_file() else sorted(locales_dir.glob("*.json"))
        for bf in base_files:
            files_scanned.append(bf.name)
            data = load_json_stripped(bf)
            entries = data.get("entries", data)
            if isinstance(entries, dict):
                for k, v in entries.items():
                    ingest_entry(str(k), v)

        # 2. Scan patches/*.json
        patches_dir = locales_dir / "patches"
        if patches_dir.is_dir():
            for pf in sorted(patches_dir.glob("*.json")):
                files_scanned.append(f"patches/{pf.name}")
                data = load_json_stripped(pf)
                entries = data.get("entries", {})
                if isinstance(entries, dict):
                    for k, v in entries.items():
                        ingest_entry(str(k), v)

    return {
        "locales_dir": str(locales_dir),
        "files_scanned": files_scanned,
        "total_unique_entries": len(seen_keys),
        "single_page_entries": single_page_entries,
        "multi_page_entries": multi_page_entries,
        "total_pages": total_pages,
        "max_observed_page_cols": max_observed_page_cols,
        "overflow_entries": overflow_entries,
        "stylized_art_skip_count": scope_counts.get("StylizedArtSkip", 0),
        "prefix_counts": dict(sorted(prefix_counts.items())),
        "palette_distribution": dict(sorted(palette_counts.items())),
        "scope_breakdown": dict(sorted(scope_counts.items())),
        "display_col_histogram": dict(col_histogram),
    }


def render_markdown_report(rep: Dict[str, Any]) -> str:
    lines = [
        "# Viewtiful Joe Trilingual Locale Coverage Report",
        "",
        f"- **Files Scanned**: {len(rep['files_scanned'])}",
        f"- **Total Unique Entries**: {rep['total_unique_entries']}",
        f"- **Single-Page / Multi-Page (`<04>`)**: {rep['single_page_entries']} / {rep['multi_page_entries']} (total pages: {rep['total_pages']})",
        f"- **Max Observed Page Width**: {rep['max_observed_page_cols']} display cols (overflows >160: {len(rep['overflow_entries'])})",
        f"- **StylizedArtSkip Count (DEC-022)**: {rep['stylized_art_skip_count']}",
        "",
        "## Prefix Breakdown",
        "| Prefix | Count |",
        "| :--- | ---: |",
    ]
    for k, v in rep["prefix_counts"].items():
        lines.append(f"| `{k}` | {v} |")

    lines += [
        "",
        "## ComicPaletteToken Distribution",
        "| Palette | Count |",
        "| :--- | ---: |",
    ]
    for k, v in rep["palette_distribution"].items():
        lines.append(f"| `{k}` | {v} |")

    lines += [
        "",
        "## OverlayScope Breakdown",
        "| Scope | Count |",
        "| :--- | ---: |",
    ]
    for k, v in rep["scope_breakdown"].items():
        lines.append(f"| `{k}` | {v} |")

    lines += [
        "",
        "## Display-Column Histogram",
        "| Bucket (cols) | Entries |",
        "| :--- | ---: |",
    ]
    for k, v in rep["display_col_histogram"].items():
        lines.append(f"| `{k}` | {v} |")
    return "\n".join(lines) + "\n"


def main(argv: List[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Generate trilingual locale coverage report.")
    parser.add_argument("--locales-dir", type=Path, default=Path("assets/locales"), help="Path to assets/locales")
    parser.add_argument("--json-out", type=Path, default=None, help="Optional JSON report path")
    parser.add_argument("--md-out", type=Path, default=None, help="Optional Markdown report path")
    args = parser.parse_args(argv)

    rep = analyze_locales(args.locales_dir)
    if args.json_out is not None:
        args.json_out.parent.mkdir(parents=True, exist_ok=True)
        args.json_out.write_text(json.dumps(rep, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    if args.md_out is not None:
        args.md_out.parent.mkdir(parents=True, exist_ok=True)
        args.md_out.write_text(render_markdown_report(rep), encoding="utf-8")
    if args.json_out is None and args.md_out is None:
        print(json.dumps(rep, ensure_ascii=False, indent=2))
    return 0


if __name__ == "__main__":
    sys.exit(main())

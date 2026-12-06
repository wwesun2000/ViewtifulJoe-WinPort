#!/usr/bin/env python3
"""DOL Symbol & SDK Coverage + Zero Non-Entry Hook Compliance Auditor for Viewtiful Joe."""

from __future__ import annotations

import argparse
import collections
import json
import re
import sys
from pathlib import Path
from typing import Any, Dict, List, Optional, Set, Tuple

CPP_EXTS = {".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx"}
CASE_HOOK_RE = re.compile(r"\bcase\s+(0x80[0-9A-Fa-f]{6})[uU]?\s*:")
ANY_MEM1_RE = re.compile(r"\b(0x80[0-9A-Fa-f]{6})[uU]?\b")


def normalize_hex_addr(raw: Any) -> Optional[str]:
    if isinstance(raw, int):
        return f"0x{raw:08X}"
    if isinstance(raw, str):
        s = raw.strip()
        try:
            val = int(s, 0)
            return f"0x{val:08X}"
        except ValueError:
            return None
    return None


def load_text_symbols(symbols_path: Path) -> Dict[str, Dict[str, Any]]:
    """Loads vj_text_symbols.json in either list-of-objects or dict-keyed format."""
    if not symbols_path.is_file():
        return {}
    data = json.loads(symbols_path.read_text(encoding="utf-8"))
    out: Dict[str, Dict[str, Any]] = {}

    if isinstance(data, dict):
        items = data.get("symbols", data.get("functions", data.get("entries")))
        if isinstance(items, list):
            for entry in items:
                if not isinstance(entry, dict):
                    continue
                addr = normalize_hex_addr(entry.get("addr", entry.get("address", entry.get("va"))))
                if addr:
                    out[addr] = entry
        elif isinstance(items, dict):
            for k, v in items.items():
                addr = normalize_hex_addr(k)
                if addr:
                    out[addr] = v if isinstance(v, dict) else {"name": str(v)}
        else:
            for k, v in data.items():
                addr = normalize_hex_addr(k)
                if addr:
                    out[addr] = v if isinstance(v, dict) else {"name": str(v)}
    elif isinstance(data, list):
        for entry in data:
            if isinstance(entry, dict):
                addr = normalize_hex_addr(entry.get("addr", entry.get("address", entry.get("va"))))
                if addr:
                    out[addr] = entry
            else:
                addr = normalize_hex_addr(entry)
                if addr:
                    out[addr] = {"name": addr}
    return out


def load_sdk_matches(sdk_path: Optional[Path]) -> Dict[str, str]:
    """Returns mapping {normalized_addr -> sdk_unit_name}."""
    if sdk_path is None or not sdk_path.is_file():
        return {}
    data = json.loads(sdk_path.read_text(encoding="utf-8"))
    out: Dict[str, str] = {}
    items = data.get("matches", data.get("symbols", data)) if isinstance(data, dict) else data
    if isinstance(items, list):
        for entry in items:
            if not isinstance(entry, dict):
                continue
            addr = normalize_hex_addr(entry.get("addr", entry.get("address", entry.get("va"))))
            unit = str(entry.get("unit", entry.get("module", entry.get("sdk_unit", "unknown"))))
            if addr:
                out[addr] = unit
    elif isinstance(items, dict):
        for k, v in items.items():
            addr = normalize_hex_addr(k)
            if addr:
                unit = str(v.get("unit", "unknown")) if isinstance(v, dict) else str(v)
                out[addr] = unit
    return out


def load_verified_data_anchors(anchors_path: Optional[Path]) -> Set[str]:
    if anchors_path is None or not anchors_path.is_file():
        return set()
    data = json.loads(anchors_path.read_text(encoding="utf-8"))
    out: Set[str] = set()
    if isinstance(data, dict):
        vg = data.get("verified_globals", {})
        if isinstance(vg, dict):
            for v in vg.values():
                addr = normalize_hex_addr(v)
                if addr:
                    out.add(addr)
    return out


def analyze_symbol_coverage(
    repo_root: Path,
    symbols_path: Path,
    sdk_matches_path: Optional[Path] = None,
    data_anchors_path: Optional[Path] = None,
) -> Dict[str, Any]:
    root = repo_root.resolve()
    text_symbols = load_text_symbols(symbols_path)
    sdk_matches = load_sdk_matches(sdk_matches_path)
    verified_data_anchors = load_verified_data_anchors(data_anchors_path)

    valid_entry_hooks: List[Dict[str, Any]] = []
    non_entry_violations: List[Dict[str, Any]] = []
    verified_data_refs: Set[str] = set()
    other_mem1_refs: Set[str] = set()
    files_scanned = 0

    for sub in ("src", "include"):
        base = root / sub
        if not base.is_dir():
            continue
        for p in sorted(base.rglob("*")):
            if not p.is_file() or p.suffix.lower() not in CPP_EXTS:
                continue
            files_scanned += 1
            rel = p.relative_to(root).as_posix()
            text = p.read_text(encoding="utf-8", errors="replace")
            for line_no, line in enumerate(text.splitlines(), start=1):
                for m in CASE_HOOK_RE.finditer(line):
                    addr = normalize_hex_addr(m.group(1))
                    if not addr:
                        continue
                    if addr in text_symbols:
                        valid_entry_hooks.append(
                            {
                                "file": rel,
                                "line": line_no,
                                "addr": addr,
                                "symbol": text_symbols[addr].get("name", ""),
                            }
                        )
                    else:
                        non_entry_violations.append({"file": rel, "line": line_no, "addr": addr})

                for m in ANY_MEM1_RE.finditer(line):
                    addr = normalize_hex_addr(m.group(1))
                    if not addr:
                        continue
                    if addr in verified_data_anchors:
                        verified_data_refs.add(addr)
                    elif addr not in text_symbols:
                        other_mem1_refs.add(addr)

    sdk_unit_counts: collections.Counter[str] = collections.Counter(sdk_matches.values())
    total_syms = len(text_symbols)
    matched_sdk_in_text = sum(1 for a in sdk_matches if a in text_symbols or total_syms == 0)
    sdk_coverage_pct = (100.0 * matched_sdk_in_text / total_syms) if total_syms > 0 else 0.0

    unique_hooked_entries = sorted({h["addr"] for h in valid_entry_hooks})
    return {
        "ok": len(non_entry_violations) == 0,
        "files_scanned": files_scanned,
        "total_text_symbols": total_syms,
        "sdk_matched_count": matched_sdk_in_text,
        "sdk_coverage_percent": round(sdk_coverage_pct, 2),
        "sdk_unit_breakdown": dict(sorted(sdk_unit_counts.items())),
        "valid_entry_hook_count": len(valid_entry_hooks),
        "unique_hooked_entries": len(unique_hooked_entries),
        "non_entry_hook_violations": non_entry_violations,
        "zero_non_entry_compliant": len(non_entry_violations) == 0,
        "verified_data_anchors_used": sorted(verified_data_refs),
        "unclassified_mem1_refs_count": len(other_mem1_refs),
    }


def render_markdown(rep: Dict[str, Any]) -> str:
    lines = [
        "# Viewtiful Joe DOL Symbol & SDK Coverage Report",
        "",
        f"- **Zero Non-Entry Compliant**: `{rep['zero_non_entry_compliant']}` ({len(rep['non_entry_hook_violations'])} violations)",
        f"- **Source Files Scanned**: {rep['files_scanned']}",
        f"- **Total `.text` Symbols**: {rep['total_text_symbols']}",
        f"- **SDK Matched Symbols**: {rep['sdk_matched_count']} ({rep['sdk_coverage_percent']:.2f}%)",
        f"- **Valid Entry-Point Hooks**: {rep['valid_entry_hook_count']} ({rep['unique_hooked_entries']} unique)",
        f"- **Verified Data Anchors Used**: {len(rep['verified_data_anchors_used'])}",
        "",
        "## SDK Unit Breakdown",
        "| Unit | Matched Symbols |",
        "| :--- | ---: |",
    ]
    for unit, cnt in rep["sdk_unit_breakdown"].items():
        lines.append(f"| `{unit}` | {cnt} |")
    return "\n".join(lines) + "\n"


def main(argv: List[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Generate DOL symbol/SDK coverage & zero non-entry hook report.")
    parser.add_argument("--repo-root", type=Path, default=Path("."))
    parser.add_argument("--symbols", type=Path, default=Path("re_data/vj_text_symbols.json"))
    parser.add_argument("--sdk-matches", type=Path, default=Path("re_data/vj_sdk_matches.json"))
    parser.add_argument("--data-anchors", type=Path, default=Path("re_data/re_anchors_phase4_gameplay.json"))
    parser.add_argument("--json-out", type=Path, default=None)
    parser.add_argument("--md-out", type=Path, default=None)
    args = parser.parse_args(argv)

    rep = analyze_symbol_coverage(args.repo_root, args.symbols, args.sdk_matches, args.data_anchors)
    if args.json_out is not None:
        args.json_out.parent.mkdir(parents=True, exist_ok=True)
        args.json_out.write_text(json.dumps(rep, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    if args.md_out is not None:
        args.md_out.parent.mkdir(parents=True, exist_ok=True)
        args.md_out.write_text(render_markdown(rep), encoding="utf-8")
    if args.json_out is None and args.md_out is None:
        print(json.dumps(rep, ensure_ascii=False, indent=2))
    return 0 if rep["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())

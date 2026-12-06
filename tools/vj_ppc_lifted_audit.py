#!/usr/bin/env python3
"""Full src/decompiled/vj_lift_* Zero Non-Entry Compliance Auditor (work76).

Audits every src/decompiled/vj_lift_*.hpp/.cpp file and register_*_hooks call
against re_data/vj_text_symbols.json to guarantee 100 percent genuine .text
entry points and measure per-SDK-unit lifting coverage.
"""

from __future__ import annotations

import argparse
import bisect
import collections
import json
import re
import sys
from pathlib import Path
from typing import Any, Dict, List, Optional, Set, Tuple

CPP_EXTS = {".h", ".hh", ".hpp", ".hxx", ".c", ".cc", ".cpp", ".cxx"}

# Matches register_hook(0x80...), register_handler(0x80...), register_sdk_hook(..., 0x80...),
# case 0x80...: dispatch labels, and register_*_hooks address tables.
HOOK_CALL_RE = re.compile(
    r"\b(?:register_hook|register_handler|register_sdk_hook|register_known_entry_point)\s*\([^;]*?(0x[0-9A-Fa-f]{8})[uU]?"
)
CASE_LABEL_RE = re.compile(r"\bcase\s+(0x[0-9A-Fa-f]{8})[uU]?\s*:")
LIFT_ENTRY_CONST_RE = re.compile(
    r"\b(?:entry|va|addr|hook|fn|func|sym)[A-Za-z0-9_]*\s*=\s*(0x[0-9A-Fa-f]{8})[uU]?"
)
REGISTER_HOOKS_DEF_RE = re.compile(r"\bregister_[A-Za-z0-9_]*hooks\b")


def normalize_addr_int(raw: Any) -> Optional[int]:
    if isinstance(raw, int):
        return raw if 0 <= raw <= 0xFFFFFFFF else None
    if isinstance(raw, str):
        s = raw.strip()
        if not s:
            return None
        try:
            val = int(s, 0)
            return val if 0 <= val <= 0xFFFFFFFF else None
        except ValueError:
            return None
    return None


def fmt_hex32(val: int) -> str:
    return f"0x{val:08X}"


def strip_line_comment(line: str) -> str:
    idx = line.find("//")
    return line[:idx] if idx >= 0 else line


def load_text_symbols(symbols_path: Path) -> Tuple[Dict[int, Dict[str, Any]], List[int]]:
    if not symbols_path.is_file():
        return {}, []
    data = json.loads(symbols_path.read_text(encoding="utf-8"))
    out: Dict[int, Dict[str, Any]] = {}

    if isinstance(data, dict):
        items = data.get("symbols", data.get("functions", data.get("entries")))
        if isinstance(items, list):
            for entry in items:
                if not isinstance(entry, dict):
                    continue
                addr = normalize_addr_int(
                    entry.get("address_int", entry.get("address", entry.get("addr", entry.get("va"))))
                )
                if addr is not None:
                    out[addr] = entry
        elif isinstance(items, dict):
            for k, v in items.items():
                addr = normalize_addr_int(k)
                if addr is not None:
                    out[addr] = v if isinstance(v, dict) else {"name": str(v)}
    elif isinstance(data, list):
        for entry in data:
            if isinstance(entry, dict):
                addr = normalize_addr_int(
                    entry.get("address_int", entry.get("address", entry.get("addr", entry.get("va"))))
                )
                if addr is not None:
                    out[addr] = entry
    return out, sorted(out.keys())


def load_sdk_unit_map(
    text_symbols: Dict[int, Dict[str, Any]],
    sdk_matches_path: Optional[Path] = None,
) -> Dict[int, str]:
    unit_map: Dict[int, str] = {}
    for addr, entry in text_symbols.items():
        unit = entry.get("sdk_unit") or entry.get("unit") or entry.get("module")
        if isinstance(unit, str) and unit.strip():
            unit_map[addr] = unit.strip()

    if sdk_matches_path is not None and sdk_matches_path.is_file():
        data = json.loads(sdk_matches_path.read_text(encoding="utf-8"))
        items = data.get("matches", data.get("symbols", data)) if isinstance(data, dict) else data
        if isinstance(items, list):
            for entry in items:
                if not isinstance(entry, dict):
                    continue
                addr = normalize_addr_int(
                    entry.get("address_int", entry.get("address", entry.get("addr", entry.get("va"))))
                )
                unit = str(entry.get("unit", entry.get("module", entry.get("sdk_unit", "")))).strip()
                if addr is not None and unit:
                    unit_map[addr] = unit
    return unit_map


def find_enclosing_symbol(
    addr: int,
    sorted_addrs: List[int],
    text_symbols: Dict[int, Dict[str, Any]],
) -> Optional[Dict[str, Any]]:
    if not sorted_addrs:
        return None
    pos = bisect.bisect_right(sorted_addrs, addr) - 1
    if pos < 0:
        return None
    base = sorted_addrs[pos]
    entry = text_symbols[base]
    size = int(entry.get("size", 0) or 0)
    if size > 0 and base < addr < base + size:
        return {
            "enclosing_entry": fmt_hex32(base),
            "enclosing_symbol": str(entry.get("name", "")),
            "offset_into_function": addr - base,
        }
    return None


def collect_target_files(repo_root: Path) -> List[Path]:
    decompiled_dir = repo_root / "src" / "decompiled"
    targets: Set[Path] = set()

    if decompiled_dir.is_dir():
        for p in decompiled_dir.rglob("*"):
            if not p.is_file() or p.suffix.lower() not in CPP_EXTS:
                continue
            if p.name.startswith("vj_lift_"):
                targets.add(p)
            else:
                text = p.read_text(encoding="utf-8", errors="replace")
                if REGISTER_HOOKS_DEF_RE.search(text):
                    targets.add(p)

    # Also scan src/ for any register_*_hooks files outside src/decompiled
    src_dir = repo_root / "src"
    if src_dir.is_dir():
        for p in src_dir.rglob("*"):
            if not p.is_file() or p.suffix.lower() not in CPP_EXTS or p in targets:
                continue
            text = p.read_text(encoding="utf-8", errors="replace")
            if REGISTER_HOOKS_DEF_RE.search(text):
                targets.add(p)

    return sorted(targets)


def audit_lifted_hooks(
    repo_root: Path,
    symbols_path: Path,
    sdk_matches_path: Optional[Path] = None,
) -> Dict[str, Any]:
    root = repo_root.resolve()
    text_symbols, sorted_addrs = load_text_symbols(symbols_path)
    unit_map = load_sdk_unit_map(text_symbols, sdk_matches_path)
    target_files = collect_target_files(root)

    valid_hooks: List[Dict[str, Any]] = []
    non_entry_violations: List[Dict[str, Any]] = []
    lifted_unique_addrs: Set[int] = set()
    lift_files_count = 0

    for p in target_files:
        rel = p.relative_to(root).as_posix()
        is_lift_file = p.name.startswith("vj_lift_")
        if is_lift_file:
            lift_files_count += 1

        text = p.read_text(encoding="utf-8", errors="replace")
        for line_no, raw_line in enumerate(text.splitlines(), start=1):
            code = strip_line_comment(raw_line)
            if not code.strip():
                continue

            matched_addrs: List[int] = []
            for regex in (HOOK_CALL_RE, CASE_LABEL_RE):
                for m in regex.finditer(code):
                    val = normalize_addr_int(m.group(1))
                    if val is not None and (val >> 24) == 0x80:
                        matched_addrs.append(val)

            if is_lift_file:
                for m in LIFT_ENTRY_CONST_RE.finditer(code):
                    val = normalize_addr_int(m.group(1))
                    if val is not None and (val >> 24) == 0x80:
                        matched_addrs.append(val)

            # Deduplicate per line while preserving order
            seen_line: Set[int] = set()
            for addr in matched_addrs:
                if addr in seen_line:
                    continue
                seen_line.add(addr)
                if addr in text_symbols:
                    lifted_unique_addrs.add(addr)
                    valid_hooks.append({
                        "file": rel,
                        "line": line_no,
                        "address": fmt_hex32(addr),
                        "symbol": str(text_symbols[addr].get("name", "")),
                        "sdk_unit": unit_map.get(addr, "game_logic"),
                    })
                else:
                    violation: Dict[str, Any] = {
                        "file": rel,
                        "line": line_no,
                        "address": fmt_hex32(addr),
                        "reason": "non_entry_offset",
                    }
                    enclosing = find_enclosing_symbol(addr, sorted_addrs, text_symbols)
                    if enclosing is not None:
                        violation.update(enclosing)
                        violation["reason"] = "mid_function_offset"
                    non_entry_violations.append(violation)

    # Measure per-SDK-unit lifting percentage
    unit_totals: collections.Counter[str] = collections.Counter()
    unit_lifted: collections.Counter[str] = collections.Counter()
    for addr in text_symbols:
        u = unit_map.get(addr)
        if u:
            unit_totals[u] += 1
            if addr in lifted_unique_addrs:
                unit_lifted[u] += 1

    per_unit_lifting: Dict[str, Dict[str, Any]] = {}
    for u in sorted(unit_totals.keys()):
        tot = unit_totals[u]
        lifted = unit_lifted[u]
        pct = round((100.0 * lifted / tot), 2) if tot > 0 else 0.0
        per_unit_lifting[u] = {
            "total_symbols": tot,
            "lifted_symbols": lifted,
            "lifted_percent": pct,
        }

    total_text_syms = len(text_symbols)
    overall_pct = round((100.0 * len(lifted_unique_addrs) / total_text_syms), 4) if total_text_syms > 0 else 0.0

    return {
        "ok": len(non_entry_violations) == 0,
        "zero_non_entry_compliant": len(non_entry_violations) == 0,
        "files_audited": len(target_files),
        "vj_lift_files_audited": lift_files_count,
        "total_text_symbols": total_text_syms,
        "valid_hook_occurrences": len(valid_hooks),
        "unique_lifted_entries": len(lifted_unique_addrs),
        "overall_lifted_percent": overall_pct,
        "non_entry_violation_count": len(non_entry_violations),
        "non_entry_violations": non_entry_violations,
        "per_unit_lifting": per_unit_lifting,
    }


def main(argv: Optional[List[str]] = None) -> int:
    parser = argparse.ArgumentParser(
        description="Audit src/decompiled/vj_lift_* and register_*_hooks for 100 percent genuine .text entry points."
    )
    parser.add_argument("--repo-root", type=Path, default=Path("."))
    parser.add_argument("--symbols", type=Path, default=Path("re_data/vj_text_symbols.json"))
    parser.add_argument("--sdk-matches", type=Path, default=Path("re_data/vj_sdk_matches.json"))
    parser.add_argument("--json-out", type=Path, default=None)
    args = parser.parse_args(argv)

    sdk_path = args.sdk_matches if args.sdk_matches.is_file() else None
    report = audit_lifted_hooks(args.repo_root, args.symbols, sdk_path)

    if args.json_out is not None:
        args.json_out.parent.mkdir(parents=True, exist_ok=True)
        args.json_out.write_text(
            json.dumps(report, ensure_ascii=False, indent=2) + "\n",
            encoding="utf-8",
        )
    else:
        print(json.dumps(report, ensure_ascii=False, indent=2))

    return 0 if report["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())

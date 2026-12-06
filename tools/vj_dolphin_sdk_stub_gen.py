#!/usr/bin/env python3
"""Verified Dolphin SDK Dispatch Table Codegen (work75).

Parses re_data/vj_sdk_matches.json and re_data/vj_text_symbols.json to emit
deterministic C++20 and JSON verified entry-point tables grouped by SDK .o unit,
strictly enforcing the NGC Zero Non-Entry Hook Rule.
"""

from __future__ import annotations

import argparse
import collections
import json
import sys
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple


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


def escape_cpp_string(text: str) -> str:
    return (
        text.replace("\\", "\\\\")
        .replace('"', '\\"')
        .replace("\n", "\\n")
        .replace("\r", "\\r")
        .replace("\t", "\\t")
    )


def load_verified_text_symbols(
    symbols_path: Path,
) -> Tuple[Dict[int, Dict[str, Any]], str, Optional[int], Optional[int]]:
    """Loads vj_text_symbols.json and returns (addr_int -> entry, game_id, text_start, text_end)."""
    data = json.loads(symbols_path.read_text(encoding="utf-8"))
    out: Dict[int, Dict[str, Any]] = {}
    game_id = "GVFJ08"
    text_start: Optional[int] = None
    text_end: Optional[int] = None

    if isinstance(data, dict):
        if isinstance(data.get("game_id"), str) and data["game_id"]:
            game_id = data["game_id"]
        tr = data.get("text_range")
        if isinstance(tr, list) and len(tr) >= 2:
            text_start = normalize_addr_int(tr[0])
            text_end = normalize_addr_int(tr[1])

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
    return out, game_id, text_start, text_end


def load_raw_sdk_matches(sdk_matches_path: Path) -> List[Dict[str, Any]]:
    data = json.loads(sdk_matches_path.read_text(encoding="utf-8"))
    if isinstance(data, dict):
        items = data.get("matches", data.get("symbols", []))
    elif isinstance(data, list):
        items = data
    else:
        items = []

    rows: List[Dict[str, Any]] = []
    if isinstance(items, list):
        for item in items:
            if isinstance(item, dict):
                rows.append(item)
    elif isinstance(items, dict):
        for k, v in items.items():
            if isinstance(v, dict):
                row = dict(v)
                row.setdefault("address", k)
                rows.append(row)
            else:
                rows.append({"address": k, "unit": str(v)})
    return rows


def build_verified_sdk_tables(
    sdk_matches_path: Path,
    text_symbols_path: Path,
) -> Dict[str, Any]:
    """Cross-checks SDK matches against vj_text_symbols.json, filtering all non-entries."""
    text_syms, game_id, text_start, text_end = load_verified_text_symbols(text_symbols_path)
    raw_matches = load_raw_sdk_matches(sdk_matches_path)

    verified_by_addr: Dict[int, Dict[str, Any]] = {}
    filtered_non_entries: List[Dict[str, Any]] = []

    for row in raw_matches:
        addr = normalize_addr_int(
            row.get("address_int", row.get("address", row.get("addr", row.get("va"))))
        )
        unit = str(row.get("unit", row.get("module", row.get("sdk_unit", "unknown.o")))).strip() or "unknown.o"
        raw_name = str(row.get("name", "")).strip()
        method = str(row.get("method", "verified")).strip() or "verified"

        if addr is None:
            filtered_non_entries.append({"raw_address": row.get("address"), "unit": unit, "reason": "invalid_address"})
            continue
        if (addr & 3) != 0:
            filtered_non_entries.append({"address": fmt_hex32(addr), "unit": unit, "reason": "unaligned_address"})
            continue
        if text_start is not None and text_end is not None and not (text_start <= addr < text_end):
            filtered_non_entries.append({"address": fmt_hex32(addr), "unit": unit, "reason": "out_of_text_range"})
            continue
        if addr not in text_syms:
            filtered_non_entries.append({"address": fmt_hex32(addr), "unit": unit, "reason": "non_entry_offset"})
            continue

        sym_entry = text_syms[addr]
        sym_name = raw_name if (raw_name and raw_name != ".") else str(sym_entry.get("name", f"fn_{addr:08X}"))
        size_bytes = int(row.get("size", sym_entry.get("size", 0)) or 0)

        if addr not in verified_by_addr:
            verified_by_addr[addr] = {
                "address": fmt_hex32(addr),
                "address_int": addr,
                "name": sym_name,
                "unit": unit,
                "size": size_bytes,
                "method": method,
            }

    units_grouped: Dict[str, List[Dict[str, Any]]] = collections.defaultdict(list)
    for addr in sorted(verified_by_addr.keys()):
        entry = verified_by_addr[addr]
        units_grouped[entry["unit"]].append(entry)

    ordered_units: Dict[str, List[Dict[str, Any]]] = {}
    for unit_name in sorted(units_grouped.keys()):
        ordered_units[unit_name] = sorted(units_grouped[unit_name], key=lambda e: e["address_int"])

    filtered_non_entries.sort(key=lambda e: (str(e.get("address", e.get("raw_address", ""))), e["unit"], e["reason"]))

    return {
        "schema_version": 1,
        "game_id": game_id,
        "text_start": fmt_hex32(text_start) if text_start is not None else None,
        "text_end": fmt_hex32(text_end) if text_end is not None else None,
        "total_text_symbols": len(text_syms),
        "raw_sdk_match_count": len(raw_matches),
        "verified_entry_count": len(verified_by_addr),
        "filtered_non_entry_count": len(filtered_non_entries),
        "zero_non_entry_compliant": len(filtered_non_entries) == 0,
        "unit_count": len(ordered_units),
        "units": ordered_units,
        "filtered_non_entries": filtered_non_entries,
    }


def render_cpp_header(manifest: Dict[str, Any]) -> str:
    """Renders a deterministic C++20 header with verified SDK entry tables grouped by .o unit."""
    units: Dict[str, List[Dict[str, Any]]] = manifest["units"]
    flat_entries: List[Dict[str, Any]] = []
    unit_spans: List[Tuple[str, int, int]] = []

    for unit_name, entries in units.items():
        start_idx = len(flat_entries)
        flat_entries.extend(entries)
        unit_spans.append((unit_name, start_idx, len(entries)))

    lines: List[str] = [
        "#pragma once",
        "",
        "// Auto-generated by tools/vj_dolphin_sdk_stub_gen.py",
        "// Verified Dolphin SDK entry-point table grouped by .o unit (Zero Non-Entry compliant).",
        "",
        "#include <array>",
        "#include <cstddef>",
        "#include <cstdint>",
        "#include <string_view>",
        "",
        "namespace vj::decompiled {",
        "",
        "struct VerifiedSdkStubEntry {",
        "    uint32_t         ppc_va     = 0u;",
        "    uint32_t         size_bytes = 0u;",
        "    std::string_view unit_name{};",
        "    std::string_view symbol_name{};",
        "};",
        "",
        "struct VerifiedSdkUnitGroup {",
        "    std::string_view unit_name{};",
        "    size_t           first_index = 0u;",
        "    size_t           entry_count = 0u;",
        "};",
        "",
        f"inline constexpr size_t kVerifiedSdkStubEntryCount = {len(flat_entries)}u;",
        f"inline constexpr size_t kVerifiedSdkUnitGroupCount = {len(unit_spans)}u;",
        "",
    ]

    if flat_entries:
        lines.append("inline constexpr std::array<VerifiedSdkStubEntry, kVerifiedSdkStubEntryCount> kVerifiedSdkStubEntries = {{")
        for e in flat_entries:
            lines.append(
                f'    {{ {e["address"]}u, {int(e["size"])}u, '
                f'"{escape_cpp_string(e["unit"])}", "{escape_cpp_string(e["name"])}" }},'
            )
        lines.append("}};")
    else:
        lines.append("inline constexpr std::array<VerifiedSdkStubEntry, 0u> kVerifiedSdkStubEntries{};")

    lines.append("")
    if unit_spans:
        lines.append("inline constexpr std::array<VerifiedSdkUnitGroup, kVerifiedSdkUnitGroupCount> kVerifiedSdkUnitGroups = {{")
        for uname, first_idx, count in unit_spans:
            lines.append(f'    {{ "{escape_cpp_string(uname)}", {first_idx}u, {count}u }},')
        lines.append("}};")
    else:
        lines.append("inline constexpr std::array<VerifiedSdkUnitGroup, 0u> kVerifiedSdkUnitGroups{};")

    lines.extend([
        "",
        "} // namespace vj::decompiled",
        "",
    ])
    return "\n".join(lines)


def main(argv: Optional[List[str]] = None) -> int:
    parser = argparse.ArgumentParser(
        description="Generate deterministic verified Dolphin SDK dispatch tables grouped by .o unit."
    )
    parser.add_argument("--sdk-matches", type=Path, default=Path("re_data/vj_sdk_matches.json"))
    parser.add_argument("--text-symbols", type=Path, default=Path("re_data/vj_text_symbols.json"))
    parser.add_argument("--json-out", type=Path, default=None)
    parser.add_argument("--cpp-out", type=Path, default=None)
    parser.add_argument(
        "--strict",
        action="store_true",
        help="Return exit code 1 if any unverified non-entry offset was encountered and filtered.",
    )
    args = parser.parse_args(argv)

    manifest = build_verified_sdk_tables(args.sdk_matches, args.text_symbols)

    if args.json_out is not None:
        args.json_out.parent.mkdir(parents=True, exist_ok=True)
        args.json_out.write_text(
            json.dumps(manifest, ensure_ascii=False, indent=2) + "\n",
            encoding="utf-8",
        )

    if args.cpp_out is not None:
        args.cpp_out.parent.mkdir(parents=True, exist_ok=True)
        args.cpp_out.write_text(render_cpp_header(manifest), encoding="utf-8")

    if args.json_out is None and args.cpp_out is None:
        print(json.dumps({
            "game_id": manifest["game_id"],
            "verified_entry_count": manifest["verified_entry_count"],
            "filtered_non_entry_count": manifest["filtered_non_entry_count"],
            "unit_count": manifest["unit_count"],
            "zero_non_entry_compliant": manifest["zero_non_entry_compliant"],
        }, ensure_ascii=False, indent=2))

    if args.strict and not manifest["zero_non_entry_compliant"]:
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())

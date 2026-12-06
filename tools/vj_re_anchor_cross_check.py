#!/usr/bin/env python3
"""GVFJ08 Anchor Consistency Verifier (re_anchors_*.json <-> C++ ABI Headers).

Cross-checks verified `0x80xxxxxx` MEM1 global addresses, SDK/game entry anchors,
and `g_sys` / `g_title_ctx` struct offsets across:
  - `re_data/re_anchors_batch01.json`
  - `re_data/re_anchors_phase4_gameplay.json`
  - `include/vj_game_adapter.hpp`
  - `src/decompiled/vj_decomp_abi_types.hpp`

Detects any silent address or offset drift and returns non-zero exit code on mismatch.
"""

from __future__ import annotations

import argparse
import dataclasses
import json
import pathlib
import re
import sys
from typing import Any, Dict, List, Optional, Sequence, Tuple

GC_RAM_BASE = 0x80000000

HEX_U32_RE = re.compile(r"0x([0-9A-Fa-f]{1,8})u?")
ABI_GLOBAL_RE = re.compile(
    r"inline\s+constexpr\s+uint32_t\s+(?P<name>k[A-Za-z0-9_]+)\s*=\s*"
    r"(?:vj::runtime::kGcRamBase\s*\|\s*)?0x(?P<hex>[0-9A-Fa-f]{1,8})u?\s*;"
)
ABI_OFFSET_RE = re.compile(
    r"static\s+constexpr\s+uint32_t\s+(?P<name>kOff[A-Za-z0-9_]+)\s*=\s*0x(?P<hex>[0-9A-Fa-f]{1,8})u?\s*;"
)
ADAPTER_ASSIGN_RE = re.compile(
    r"\b(?:d\.)?(?P<name>[a-z][a-z0-9_]+)\s*=\s*0x(?P<hex>[0-9A-Fa-f]{8})u?\s*;"
)


@dataclasses.dataclass
class AnchorMismatch:
    category: str
    symbol: str
    expected: str
    actual: str
    source_a: str
    source_b: str


def _parse_hex(val: str) -> int:
    m = HEX_U32_RE.search(str(val))
    if not m:
        raise ValueError(f"Invalid hex value: {val!r}")
    return int(m.group(1), 16)


def _fmt_addr(val: int) -> str:
    return f"0x{val:08X}"


def _fmt_off(val: int) -> str:
    return f"0x{val:04X}"


def _norm_key(name: str) -> str:
    s = name
    for pfx in ("kOff", "k"):
        if s.startswith(pfx) and len(s) > len(pfx) and s[len(pfx)].isupper():
            s = s[len(pfx):]
            break
    s = re.sub(r"([a-z0-9])([A-Z])", r"\1_\2", s).lower()
    s = s.replace("__", "_")
    return s


def extract_abi_header_anchors(header_text: str) -> Tuple[Dict[str, int], Dict[str, int]]:
    globals_map: Dict[str, int] = {}
    offsets_map: Dict[str, int] = {}

    for m in ABI_GLOBAL_RE.finditer(header_text):
        name = m.group("name")
        val = int(m.group("hex"), 16)
        if "kGcRamBase" in m.group(0):
            val |= GC_RAM_BASE
        globals_map[name] = val

    # Split class sections to scope kOff* constants cleanly
    gsys_start = header_text.find("class GSysView")
    if gsys_start >= 0:
        gsys_end = header_text.find("class ", gsys_start + 10)
        gsys_block = header_text[gsys_start:] if gsys_end < 0 else header_text[gsys_start:gsys_end]
        for m in ABI_OFFSET_RE.finditer(gsys_block):
            offsets_map[m.group("name")] = int(m.group("hex"), 16)

    return globals_map, offsets_map


def extract_adapter_anchors(header_text: str) -> Dict[str, int]:
    out: Dict[str, int] = {}
    for m in ADAPTER_ASSIGN_RE.finditer(header_text):
        out[m.group("name")] = int(m.group("hex"), 16)
    return out


def cross_check_repo(repo: pathlib.Path) -> Dict[str, Any]:
    re_dir = repo / "re_data"
    batch01_path = re_dir / "re_anchors_batch01.json"
    phase4_path = re_dir / "re_anchors_phase4_gameplay.json"
    adapter_path = repo / "include" / "vj_game_adapter.hpp"
    abi_path = repo / "src" / "decompiled" / "vj_decomp_abi_types.hpp"

    mismatches: List[AnchorMismatch] = []
    checks_performed = 0
    missing_files: List[str] = []

    for p in (batch01_path, phase4_path, adapter_path, abi_path):
        if not p.is_file():
            missing_files.append(p.relative_to(repo).as_posix())

    if missing_files:
        return {
            "ok": False,
            "checks_performed": 0,
            "mismatch_count": 0,
            "missing_files": missing_files,
            "mismatches": [],
        }

    batch01 = json.loads(batch01_path.read_text(encoding="utf-8"))
    phase4 = json.loads(phase4_path.read_text(encoding="utf-8"))
    adapter_map = extract_adapter_anchors(adapter_path.read_text(encoding="utf-8"))
    abi_globals, abi_gsys_offsets = extract_abi_header_anchors(abi_path.read_text(encoding="utf-8"))

    # 1. Cross-check verified_globals (phase4 JSON) <-> abi_anchors (vj_decomp_abi_types.hpp)
    p4_globals: Dict[str, Any] = phase4.get("verified_globals", {})
    global_name_pairs = [
        ("r13_sda1_base", "kR13Sda1Base"),
        ("r2_sda2_base", "kR2Sda2Base"),
        ("g_sys_ptr_addr", "kGSysPtrAddr"),
        ("g_sys_flags_addr", "kGSysFlagsAddr"),
        ("g_gx_fifo_buf_addr", "kGGxFifoBufAddr"),
        ("g_gx_fifo_obj_addr", "kGGxFifoObjAddr"),
        ("g_card_work_ptr_addr", "kGCardWorkPtrAddr"),
        ("g_title_ctx_ptr_addr", "kGTitleCtxPtrAddr"),
        ("g_title_ctx_bss_addr", "kGTitleCtxBssAddr"),
        ("port0_held_addr", "kPort0HeldAddr"),
        ("port0_trig_addr", "kPort0TrigAddr"),
        ("port0_release_addr", "kPort0ReleaseAddr"),
        ("port0_repeat_addr", "kPort0RepeatAddr"),
    ]
    for json_key, cpp_const in global_name_pairs:
        if json_key in p4_globals and cpp_const in abi_globals:
            checks_performed += 1
            exp = _parse_hex(p4_globals[json_key])
            act = abi_globals[cpp_const]
            if exp != act:
                mismatches.append(
                    AnchorMismatch(
                        category="global_address",
                        symbol=f"{json_key} <-> {cpp_const}",
                        expected=_fmt_addr(exp),
                        actual=_fmt_addr(act),
                        source_a="re_data/re_anchors_phase4_gameplay.json",
                        source_b="src/decompiled/vj_decomp_abi_types.hpp",
                    )
                )

    # 2. Cross-check batch01 sda_bases <-> phase4 verified_globals
    b01_sda: Dict[str, Any] = batch01.get("sda_bases", {})
    for key, val in b01_sda.items():
        if key in p4_globals:
            checks_performed += 1
            exp = _parse_hex(val)
            act = _parse_hex(p4_globals[key])
            if exp != act:
                mismatches.append(
                    AnchorMismatch(
                        category="json_cross_anchor",
                        symbol=key,
                        expected=_fmt_addr(exp),
                        actual=_fmt_addr(act),
                        source_a="re_data/re_anchors_batch01.json",
                        source_b="re_data/re_anchors_phase4_gameplay.json",
                    )
                )

    # 3. Cross-check batch01 + phase4 <-> include/vj_game_adapter.hpp
    pad_sub = batch01.get("task_a_input_boot_font", {}).get("pad_subsystem", {})
    prog_sub = batch01.get("task_a_input_boot_font", {}).get("progressive_scan_and_boot_flow", {})
    font_sub = batch01.get("task_a_input_boot_font", {}).get("builtin_font_renderer", {})
    persp_list = batch01.get("task_b_widescreen_and_vfx", {}).get("perspective_3d_builders", [])

    adapter_checks: List[Tuple[str, Optional[str], str]] = [
        ("g_sys_ptr_va", p4_globals.get("g_sys_ptr_addr"), "re_anchors_phase4_gameplay.json"),
        ("g_title_ctx_va", p4_globals.get("g_title_ctx_bss_addr"), "re_anchors_phase4_gameplay.json"),
        ("port0_held_va", pad_sub.get("port0_held_addr"), "re_anchors_batch01.json"),
        ("port0_trig_va", pad_sub.get("port0_trig_addr"), "re_anchors_batch01.json"),
        ("raw_pad_status_va", pad_sub.get("raw_pad_status_array"), "re_anchors_batch01.json"),
        ("game_pad_array_va", pad_sub.get("game_pad_array"), "re_anchors_batch01.json"),
        ("pad_init", pad_sub.get("sdk_pad_init"), "re_anchors_batch01.json"),
        ("pad_reset", pad_sub.get("sdk_pad_reset"), "re_anchors_batch01.json"),
        ("pad_read", pad_sub.get("sdk_pad_read"), "re_anchors_batch01.json"),
        ("pad_clamp", pad_sub.get("sdk_pad_clamp"), "re_anchors_batch01.json"),
        ("pad_poll_game", pad_sub.get("pad_poll_and_process"), "re_anchors_batch01.json"),
        ("progressive_scan_fsm", prog_sub.get("progressive_scan_fsm"), "re_anchors_batch01.json"),
        ("vi_configure", prog_sub.get("sdk_vi_configure"), "re_anchors_batch01.json"),
        ("font_2d_ortho_setup", font_sub.get("font_2d_ortho_setup"), "re_anchors_batch01.json"),
        ("font_tex_vtx_setup", font_sub.get("font_tex_and_vtx_setup"), "re_anchors_batch01.json"),
        ("os_load_font", font_sub.get("sdk_os_load_font"), "re_anchors_batch01.json"),
        ("os_get_font_texel", font_sub.get("sdk_os_get_font_texel"), "re_anchors_batch01.json"),
    ]
    if len(persp_list) >= 1:
        adapter_checks.append(("camera_persp_builder", persp_list[0].get("func_entry"), "re_anchors_batch01.json"))
        adapter_checks.append(("c_mtx_perspective", persp_list[0].get("sdk_target"), "re_anchors_batch01.json"))
        adapter_checks.append(("persp_aspect_main_va", persp_list[0].get("aspect_float_addr"), "re_anchors_batch01.json"))
    if len(persp_list) >= 2:
        adapter_checks.append(("c_mtx_light_persp", persp_list[1].get("sdk_target"), "re_anchors_batch01.json"))
        adapter_checks.append(("persp_aspect_light_va", persp_list[1].get("aspect_float_addr"), "re_anchors_batch01.json"))

    for cpp_field, json_val, src_name in adapter_checks:
        if json_val is not None and cpp_field in adapter_map:
            checks_performed += 1
            exp = _parse_hex(json_val)
            act = adapter_map[cpp_field]
            if exp != act:
                mismatches.append(
                    AnchorMismatch(
                        category="adapter_anchor",
                        symbol=cpp_field,
                        expected=_fmt_addr(exp),
                        actual=_fmt_addr(act),
                        source_a=f"re_data/{src_name}",
                        source_b="include/vj_game_adapter.hpp",
                    )
                )

    # 4. Cross-check g_sys_verified_offsets (phase4 JSON) <-> GSysView::kOff* (vj_decomp_abi_types.hpp)
    abi_off_by_norm = {_norm_key(k): (k, v) for k, v in abi_gsys_offsets.items()}
    for item in phase4.get("g_sys_verified_offsets", []):
        if not isinstance(item, dict) or "offset" not in item or "name" not in item:
            continue
        json_name = str(item["name"])
        norm_json = _norm_key(json_name)
        matched_cpp: Optional[Tuple[str, int]] = abi_off_by_norm.get(norm_json)
        if matched_cpp is None:
            # Handle shortened C++ alias like display_fade_or_clear vs display_fade_or_clear_state
            for k_norm, pair in abi_off_by_norm.items():
                if norm_json.startswith(k_norm) or k_norm.startswith(norm_json):
                    matched_cpp = pair
                    break
        if matched_cpp is not None:
            checks_performed += 1
            exp = _parse_hex(item["offset"])
            cpp_name, act = matched_cpp
            if exp != act:
                mismatches.append(
                    AnchorMismatch(
                        category="gsys_offset",
                        symbol=f"{json_name} <-> GSysView::{cpp_name}",
                        expected=_fmt_off(exp),
                        actual=_fmt_off(act),
                        source_a="re_data/re_anchors_phase4_gameplay.json",
                        source_b="src/decompiled/vj_decomp_abi_types.hpp",
                    )
                )

    return {
        "ok": len(mismatches) == 0 and checks_performed > 0,
        "checks_performed": checks_performed,
        "mismatch_count": len(mismatches),
        "missing_files": [],
        "mismatches": [dataclasses.asdict(m) for m in mismatches],
    }


def build_arg_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Cross-check GVFJ08 0x80xxxxxx anchors and struct offsets between re_data JSON and C++ headers."
    )
    parser.add_argument(
        "--repo",
        type=pathlib.Path,
        default=pathlib.Path(__file__).resolve().parents[1],
        help="Repository root directory.",
    )
    parser.add_argument("--json-out", type=pathlib.Path, default=None)
    return parser


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = build_arg_parser()
    args = parser.parse_args(argv)
    report = cross_check_repo(args.repo)
    rendered = json.dumps(report, ensure_ascii=False, indent=2) + "\n"
    if args.json_out is not None:
        args.json_out.parent.mkdir(parents=True, exist_ok=True)
        args.json_out.write_text(rendered, encoding="utf-8")
    print(rendered, end="")
    return 0 if report["ok"] else 1


if __name__ == "__main__":
    raise SystemExit(main())

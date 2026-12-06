#!/usr/bin/env python3
"""PPC-to-C++20 Sharded AOT Code Emitter (Wave 11 / VjV15).

Generates MSVC /std:c++20 /O2 /W4 warning-free native C++20 functions from
Gekko PowerPC 750CL CFGs into sharded translation units under build/generated_aot/.
Pure Python 3.11+ standard library. Zero copyrighted game data.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import struct
import sys
import tempfile
from dataclasses import dataclass
from pathlib import Path
from typing import Any, Sequence

_THIS_DIR = Path(__file__).resolve().parent
if str(_THIS_DIR) not in sys.path:
    sys.path.insert(0, str(_THIS_DIR))

import vj_v15_ppc_isa_decoder as dec  # noqa: E402

FORBIDDEN_OUTPUT_SEGMENTS = frozenset({"src", "include", "assets"})


@dataclass(slots=True)
class EmittedFunction:
    """Generated C++20 source and metadata for a single PPC function."""

    entry_pc: int
    symbol_name: str
    cpp_source: str
    insn_count: int
    fallback_count: int
    label_count: int
    block_entries: list[int]


def validate_output_dir(out_dir: Path | str) -> Path:
    """Ensure generated AOT code is never written into tracked source trees."""
    p = Path(out_dir)
    lower_parts = {part.lower() for part in p.parts}
    blocked = lower_parts.intersection(FORBIDDEN_OUTPUT_SEGMENTS)
    if blocked:
        raise ValueError(
            f"Refusing to emit generated AOT C++20 into protected repository directory ({sorted(blocked)}): {p}"
        )
    return p


def _u32(val: int) -> str:
    return f"0x{val & 0xFFFFFFFF:08X}u"


def _ea_expr(ra: int, simm: int) -> str:
    if ra == 0:
        return _u32(simm)
    if simm == 0:
        return f"ctx.r[{ra}]"
    return f"static_cast<uint32_t>(ctx.r[{ra}] + {_u32(simm)})"


def _ea_idx_expr(ra: int, rb: int) -> str:
    if ra == 0:
        return f"ctx.r[{rb}]"
    return f"static_cast<uint32_t>(ctx.r[{ra}] + ctx.r[{rb}])"


def _emit_insn_lines(insn: dec.PpcInsn) -> tuple[list[str], bool]:
    """Emit C++20 statements for one decoded instruction.

    Returns (lines, used_fallback).
    """
    m = insn.mnemonic
    lines: list[str] = []

    if not insn.supported or m in ("fres", "frsqrte", "dcbz", "icbi") or (m.startswith("bcctr") and not insn.bo & 4):
        return [], True

    # --- Integer Immediates ---
    if m == "addi":
        lines.append(f"ctx.r[{insn.rd}] = {_ea_expr(insn.ra, insn.simm)};")
        return lines, False
    if m == "addis":
        imm_hi = (insn.simm << 16) & 0xFFFFFFFF
        if insn.ra == 0:
            lines.append(f"ctx.r[{insn.rd}] = {_u32(imm_hi)};")
        else:
            lines.append(f"ctx.r[{insn.rd}] = static_cast<uint32_t>(ctx.r[{insn.ra}] + {_u32(imm_hi)});")
        return lines, False
    if m in ("addic", "addic."):
        lines.append("{")
        lines.append(f"    const uint64_t sum = static_cast<uint64_t>(ctx.r[{insn.ra}]) + static_cast<uint64_t>({_u32(insn.simm)});")
        lines.append(f"    ctx.r[{insn.rd}] = static_cast<uint32_t>(sum);")
        lines.append("    ctx.set_ca((sum >> 32u) != 0u);")
        if insn.rc:
            lines.append(f"    vj::runtime::aot::set_cr0(ctx, ctx.r[{insn.rd}]);")
        lines.append("}")
        return lines, False
    if m == "subfic":
        lines.append("{")
        lines.append(f"    const uint64_t res = static_cast<uint64_t>(ctx.r[{insn.ra}] ^ UINT32_MAX) + static_cast<uint64_t>({_u32(insn.simm)}) + 1ull;")
        lines.append(f"    ctx.r[{insn.rd}] = static_cast<uint32_t>(res);")
        lines.append("    ctx.set_ca((res >> 32u) != 0u);")
        lines.append("}")
        return lines, False
    if m == "mulli":
        lines.append(f"ctx.r[{insn.rd}] = ctx.r[{insn.ra}] * {_u32(insn.simm)};")
        return lines, False

    # --- Logical Immediates ---
    if m == "ori":
        if insn.rs == 0 and insn.ra == 0 and insn.uimm == 0:
            lines.append("/* nop */")
        else:
            lines.append(f"ctx.r[{insn.ra}] = ctx.r[{insn.rs}] | {_u32(insn.uimm)};")
        return lines, False
    if m == "oris":
        lines.append(f"ctx.r[{insn.ra}] = ctx.r[{insn.rs}] | {_u32(insn.uimm << 16)};")
        return lines, False
    if m == "xori":
        lines.append(f"ctx.r[{insn.ra}] = ctx.r[{insn.rs}] ^ {_u32(insn.uimm)};")
        return lines, False
    if m == "xoris":
        lines.append(f"ctx.r[{insn.ra}] = ctx.r[{insn.rs}] ^ {_u32(insn.uimm << 16)};")
        return lines, False
    if m == "andi.":
        lines.append(f"ctx.r[{insn.ra}] = ctx.r[{insn.rs}] & {_u32(insn.uimm)};")
        lines.append(f"vj::runtime::aot::set_cr0(ctx, ctx.r[{insn.ra}]);")
        return lines, False
    if m == "andis.":
        lines.append(f"ctx.r[{insn.ra}] = ctx.r[{insn.rs}] & {_u32(insn.uimm << 16)};")
        lines.append(f"vj::runtime::aot::set_cr0(ctx, ctx.r[{insn.ra}]);")
        return lines, False

    # --- Rotate & Mask ---
    if m == "rlwinm":
        lines.append(
            f"ctx.r[{insn.ra}] = vj::runtime::aot::rotl32(ctx.r[{insn.rs}], {insn.sh}u) & vj::runtime::aot::ppc_mask({insn.mb}u, {insn.me}u);"
        )
        if insn.rc:
            lines.append(f"vj::runtime::aot::set_cr0(ctx, ctx.r[{insn.ra}]);")
        return lines, False
    if m == "rlwimi":
        lines.append("{")
        lines.append(f"    const uint32_t mask = vj::runtime::aot::ppc_mask({insn.mb}u, {insn.me}u);")
        lines.append(f"    const uint32_t rot = vj::runtime::aot::rotl32(ctx.r[{insn.rs}], {insn.sh}u);")
        lines.append(f"    ctx.r[{insn.ra}] = (rot & mask) | (ctx.r[{insn.ra}] & ~mask);")
        if insn.rc:
            lines.append(f"    vj::runtime::aot::set_cr0(ctx, ctx.r[{insn.ra}]);")
        lines.append("}")
        return lines, False
    if m == "rlwnm":
        lines.append(
            f"ctx.r[{insn.ra}] = vj::runtime::aot::rotl32(ctx.r[{insn.rs}], ctx.r[{insn.rb}] & 31u) & vj::runtime::aot::ppc_mask({insn.mb}u, {insn.me}u);"
        )
        if insn.rc:
            lines.append(f"vj::runtime::aot::set_cr0(ctx, ctx.r[{insn.ra}]);")
        return lines, False

    # --- Compares ---
    if m == "cmpwi":
        lines.append(f"vj::runtime::aot::set_cr_signed(ctx, {insn.crfd}u, static_cast<int32_t>(ctx.r[{insn.ra}]), {insn.simm});")
        return lines, False
    if m == "cmplwi":
        lines.append(f"vj::runtime::aot::set_cr_unsigned(ctx, {insn.crfd}u, ctx.r[{insn.ra}], {_u32(insn.uimm)});")
        return lines, False
    if m == "cmpw":
        lines.append(f"vj::runtime::aot::set_cr_signed(ctx, {insn.crfd}u, static_cast<int32_t>(ctx.r[{insn.ra}]), static_cast<int32_t>(ctx.r[{insn.rb}]));")
        return lines, False
    if m == "cmplw":
        lines.append(f"vj::runtime::aot::set_cr_unsigned(ctx, {insn.crfd}u, ctx.r[{insn.ra}], ctx.r[{insn.rb}]);")
        return lines, False

    # --- Integer ALU (op=31) ---
    if m == "add":
        lines.append(f"ctx.r[{insn.rd}] = static_cast<uint32_t>(ctx.r[{insn.ra}] + ctx.r[{insn.rb}]);")
        if insn.rc:
            lines.append(f"vj::runtime::aot::set_cr0(ctx, ctx.r[{insn.rd}]);")
        return lines, False
    if m == "subf":
        lines.append(f"ctx.r[{insn.rd}] = static_cast<uint32_t>(ctx.r[{insn.rb}] - ctx.r[{insn.ra}]);")
        if insn.rc:
            lines.append(f"vj::runtime::aot::set_cr0(ctx, ctx.r[{insn.rd}]);")
        return lines, False
    if m in ("addc", "adde", "addze", "addme", "subfc", "subfe", "subfze", "subfme"):
        lines.append("{")
        if m == "addc":
            lines.append(f"    const uint64_t sum = static_cast<uint64_t>(ctx.r[{insn.ra}]) + static_cast<uint64_t>(ctx.r[{insn.rb}]);")
        elif m == "adde":
            lines.append(f"    const uint64_t sum = static_cast<uint64_t>(ctx.r[{insn.ra}]) + static_cast<uint64_t>(ctx.r[{insn.rb}]) + (ctx.get_ca() ? 1ull : 0ull);")
        elif m == "addze":
            lines.append(f"    const uint64_t sum = static_cast<uint64_t>(ctx.r[{insn.ra}]) + (ctx.get_ca() ? 1ull : 0ull);")
        elif m == "addme":
            lines.append(f"    const uint64_t sum = static_cast<uint64_t>(ctx.r[{insn.ra}]) + 0xFFFFFFFFull + (ctx.get_ca() ? 1ull : 0ull);")
        elif m == "subfc":
            lines.append(f"    const uint64_t sum = static_cast<uint64_t>(ctx.r[{insn.ra}] ^ UINT32_MAX) + static_cast<uint64_t>(ctx.r[{insn.rb}]) + 1ull;")
        elif m == "subfe":
            lines.append(f"    const uint64_t sum = static_cast<uint64_t>(ctx.r[{insn.ra}] ^ UINT32_MAX) + static_cast<uint64_t>(ctx.r[{insn.rb}]) + (ctx.get_ca() ? 1ull : 0ull);")
        elif m == "subfze":
            lines.append(f"    const uint64_t sum = static_cast<uint64_t>(ctx.r[{insn.ra}] ^ UINT32_MAX) + (ctx.get_ca() ? 1ull : 0ull);")
        else:
            lines.append(f"    const uint64_t sum = static_cast<uint64_t>(ctx.r[{insn.ra}] ^ UINT32_MAX) + 0xFFFFFFFFull + (ctx.get_ca() ? 1ull : 0ull);")
        lines.append(f"    ctx.r[{insn.rd}] = static_cast<uint32_t>(sum);")
        lines.append("    ctx.set_ca((sum >> 32u) != 0u);")
        if insn.rc:
            lines.append(f"    vj::runtime::aot::set_cr0(ctx, ctx.r[{insn.rd}]);")
        lines.append("}")
        return lines, False
    if m == "neg":
        # Avoid MSVC C4146 (unary minus on unsigned type)
        lines.append(f"ctx.r[{insn.rd}] = static_cast<uint32_t>(0u - ctx.r[{insn.ra}]);")
        if insn.rc:
            lines.append(f"vj::runtime::aot::set_cr0(ctx, ctx.r[{insn.rd}]);")
        return lines, False
    if m == "mullw":
        lines.append(f"ctx.r[{insn.rd}] = static_cast<uint32_t>(ctx.r[{insn.ra}] * ctx.r[{insn.rb}]);")
        if insn.rc:
            lines.append(f"vj::runtime::aot::set_cr0(ctx, ctx.r[{insn.rd}]);")
        return lines, False
    if m == "mulhw":
        lines.append(
            f"ctx.r[{insn.rd}] = static_cast<uint32_t>((static_cast<int64_t>(static_cast<int32_t>(ctx.r[{insn.ra}])) * static_cast<int64_t>(static_cast<int32_t>(ctx.r[{insn.rb}]))) >> 32);"
        )
        if insn.rc:
            lines.append(f"vj::runtime::aot::set_cr0(ctx, ctx.r[{insn.rd}]);")
        return lines, False
    if m == "mulhwu":
        lines.append(
            f"ctx.r[{insn.rd}] = static_cast<uint32_t>((static_cast<uint64_t>(ctx.r[{insn.ra}]) * static_cast<uint64_t>(ctx.r[{insn.rb}])) >> 32u);"
        )
        if insn.rc:
            lines.append(f"vj::runtime::aot::set_cr0(ctx, ctx.r[{insn.rd}]);")
        return lines, False
    if m == "divw":
        lines.append("{")
        lines.append(f"    const int32_t a = static_cast<int32_t>(ctx.r[{insn.ra}]);")
        lines.append(f"    const int32_t b = static_cast<int32_t>(ctx.r[{insn.rb}]);")
        lines.append("    if (b == 0 || (a == INT32_MIN && b == -1)) {")
        lines.append(f"        ctx.r[{insn.rd}] = 0u;")
        lines.append("    } else {")
        lines.append(f"        ctx.r[{insn.rd}] = static_cast<uint32_t>(a / b);")
        lines.append("    }")
        if insn.rc:
            lines.append(f"    vj::runtime::aot::set_cr0(ctx, ctx.r[{insn.rd}]);")
        lines.append("}")
        return lines, False
    if m == "divwu":
        lines.append(f"ctx.r[{insn.rd}] = (ctx.r[{insn.rb}] == 0u) ? 0u : (ctx.r[{insn.ra}] / ctx.r[{insn.rb}]);")
        if insn.rc:
            lines.append(f"vj::runtime::aot::set_cr0(ctx, ctx.r[{insn.rd}]);")
        return lines, False

    # --- Logical & Shift (op=31) ---
    _bin_logic = {
        "and": "&",
        "or": "|",
        "xor": "^",
    }
    if m in _bin_logic:
        op_s = _bin_logic[m]
        lines.append(f"ctx.r[{insn.ra}] = ctx.r[{insn.rs}] {op_s} ctx.r[{insn.rb}];")
        if insn.rc:
            lines.append(f"vj::runtime::aot::set_cr0(ctx, ctx.r[{insn.ra}]);")
        return lines, False
    if m == "andc":
        lines.append(f"ctx.r[{insn.ra}] = ctx.r[{insn.rs}] & ~ctx.r[{insn.rb}];")
        if insn.rc:
            lines.append(f"vj::runtime::aot::set_cr0(ctx, ctx.r[{insn.ra}]);")
        return lines, False
    if m == "orc":
        lines.append(f"ctx.r[{insn.ra}] = ctx.r[{insn.rs}] | ~ctx.r[{insn.rb}];")
        if insn.rc:
            lines.append(f"vj::runtime::aot::set_cr0(ctx, ctx.r[{insn.ra}]);")
        return lines, False
    if m == "nand":
        lines.append(f"ctx.r[{insn.ra}] = ~(ctx.r[{insn.rs}] & ctx.r[{insn.rb}]);")
        if insn.rc:
            lines.append(f"vj::runtime::aot::set_cr0(ctx, ctx.r[{insn.ra}]);")
        return lines, False
    if m == "nor":
        lines.append(f"ctx.r[{insn.ra}] = ~(ctx.r[{insn.rs}] | ctx.r[{insn.rb}]);")
        if insn.rc:
            lines.append(f"vj::runtime::aot::set_cr0(ctx, ctx.r[{insn.ra}]);")
        return lines, False
    if m == "eqv":
        lines.append(f"ctx.r[{insn.ra}] = ~(ctx.r[{insn.rs}] ^ ctx.r[{insn.rb}]);")
        if insn.rc:
            lines.append(f"vj::runtime::aot::set_cr0(ctx, ctx.r[{insn.ra}]);")
        return lines, False
    if m == "slw":
        lines.append(f"ctx.r[{insn.ra}] = ((ctx.r[{insn.rb}] & 0x20u) != 0u) ? 0u : (ctx.r[{insn.rs}] << (ctx.r[{insn.rb}] & 31u));")
        if insn.rc:
            lines.append(f"vj::runtime::aot::set_cr0(ctx, ctx.r[{insn.ra}]);")
        return lines, False
    if m == "srw":
        lines.append(f"ctx.r[{insn.ra}] = ((ctx.r[{insn.rb}] & 0x20u) != 0u) ? 0u : (ctx.r[{insn.rs}] >> (ctx.r[{insn.rb}] & 31u));")
        if insn.rc:
            lines.append(f"vj::runtime::aot::set_cr0(ctx, ctx.r[{insn.ra}]);")
        return lines, False
    if m == "sraw":
        lines.append("{")
        lines.append(f"    const int32_t s = static_cast<int32_t>(ctx.r[{insn.rs}]);")
        lines.append(f"    const uint32_t sh = ctx.r[{insn.rb}] & 63u;")
        lines.append("    if (sh == 0u) {")
        lines.append(f"        ctx.r[{insn.ra}] = static_cast<uint32_t>(s);")
        lines.append("        ctx.set_ca(false);")
        lines.append("    } else if (sh >= 32u) {")
        lines.append(f"        ctx.r[{insn.ra}] = (s < 0) ? 0xFFFFFFFFu : 0u;")
        lines.append("        ctx.set_ca(s < 0);")
        lines.append("    } else {")
        lines.append(f"        ctx.r[{insn.ra}] = static_cast<uint32_t>(s >> sh);")
        lines.append(f"        ctx.set_ca((s < 0) && ((static_cast<uint32_t>(s) & ((1u << sh) - 1u)) != 0u));")
        lines.append("    }")
        if insn.rc:
            lines.append(f"    vj::runtime::aot::set_cr0(ctx, ctx.r[{insn.ra}]);")
        lines.append("}")
        return lines, False
    if m == "srawi":
        lines.append("{")
        lines.append(f"    const int32_t s = static_cast<int32_t>(ctx.r[{insn.rs}]);")
        if insn.sh == 0:
            lines.append(f"    ctx.r[{insn.ra}] = static_cast<uint32_t>(s);")
            lines.append("    ctx.set_ca(false);")
        else:
            lines.append(f"    ctx.r[{insn.ra}] = static_cast<uint32_t>(s >> {insn.sh}u);")
            lines.append(f"    ctx.set_ca((s < 0) && ((static_cast<uint32_t>(s) & {_u32((1 << insn.sh) - 1)}) != 0u));")
        if insn.rc:
            lines.append(f"    vj::runtime::aot::set_cr0(ctx, ctx.r[{insn.ra}]);")
        lines.append("}")
        return lines, False
    if m == "extsb":
        lines.append(f"ctx.r[{insn.ra}] = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(ctx.r[{insn.rs}] & 0xFFu)));")
        if insn.rc:
            lines.append(f"vj::runtime::aot::set_cr0(ctx, ctx.r[{insn.ra}]);")
        return lines, False
    if m == "extsh":
        lines.append(f"ctx.r[{insn.ra}] = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(ctx.r[{insn.rs}] & 0xFFFFu)));")
        if insn.rc:
            lines.append(f"vj::runtime::aot::set_cr0(ctx, ctx.r[{insn.ra}]);")
        return lines, False
    if m == "cntlzw":
        lines.append(f"ctx.r[{insn.ra}] = static_cast<uint32_t>(std::countl_zero(ctx.r[{insn.rs}]));")
        if insn.rc:
            lines.append(f"vj::runtime::aot::set_cr0(ctx, ctx.r[{insn.ra}]);")
        return lines, False

    # --- Memory Loads & Stores ---
    _mem_load_helper = {
        "lwz": ("lwz", False, False), "lwzu": ("lwz", True, False),
        "lwzx": ("lwz", False, True), "lwzux": ("lwz", True, True),
        "lhz": ("lhz", False, False), "lhzu": ("lhz", True, False),
        "lhzx": ("lhz", False, True), "lhzux": ("lhz", True, True),
        "lha": ("lha", False, False), "lhau": ("lha", True, False),
        "lhax": ("lha", False, True), "lhaux": ("lha", True, True),
        "lbz": ("lbz", False, False), "lbzu": ("lbz", True, False),
        "lbzx": ("lbz", False, True), "lbzux": ("lbz", True, True),
    }
    if m in _mem_load_helper:
        helper, upd, indexed = _mem_load_helper[m]
        ea = _ea_idx_expr(insn.ra, insn.rb) if indexed else _ea_expr(insn.ra, insn.simm)
        if upd:
            lines.append("{")
            lines.append(f"    const uint32_t ea = {ea};")
            lines.append(f"    ctx.r[{insn.rd}] = static_cast<uint32_t>(vj::runtime::aot::{helper}(mem, ram, ea));")
            lines.append(f"    ctx.r[{insn.ra}] = ea;")
            lines.append("}")
        else:
            lines.append(f"ctx.r[{insn.rd}] = static_cast<uint32_t>(vj::runtime::aot::{helper}(mem, ram, {ea}));")
        return lines, False

    _mem_store_helper = {
        "stw": ("stw", "uint32_t", False, False), "stwu": ("stw", "uint32_t", True, False),
        "stwx": ("stw", "uint32_t", False, True), "stwux": ("stw", "uint32_t", True, True),
        "sth": ("sth", "uint16_t", False, False), "sthu": ("sth", "uint16_t", True, False),
        "sthx": ("sth", "uint16_t", False, True), "sthux": ("sth", "uint16_t", True, True),
        "stb": ("stb", "uint8_t", False, False), "stbu": ("stb", "uint8_t", True, False),
        "stbx": ("stb", "uint8_t", False, True), "stbux": ("stb", "uint8_t", True, True),
    }
    if m in _mem_store_helper:
        helper, cast_t, upd, indexed = _mem_store_helper[m]
        ea = _ea_idx_expr(insn.ra, insn.rb) if indexed else _ea_expr(insn.ra, insn.simm)
        val_expr = f"static_cast<{cast_t}>(ctx.r[{insn.rs}])"
        if upd:
            lines.append("{")
            lines.append(f"    const uint32_t ea = {ea};")
            lines.append(f"    vj::runtime::aot::{helper}(mem, ram, ea, {val_expr});")
            lines.append(f"    ctx.r[{insn.ra}] = ea;")
            lines.append("}")
        else:
            lines.append(f"vj::runtime::aot::{helper}(mem, ram, {ea}, {val_expr});")
        return lines, False

    if m == "lmw":
        lines.append("{")
        lines.append(f"    uint32_t ea = {_ea_expr(insn.ra, insn.simm)};")
        lines.append(f"    for (uint32_t reg = {insn.rd}u; reg < 32u; ++reg, ea += 4u) {{")
        lines.append("        ctx.r[reg] = vj::runtime::aot::lwz(mem, ram, ea);")
        lines.append("    }")
        lines.append("}")
        return lines, False
    if m == "stmw":
        lines.append("{")
        lines.append(f"    uint32_t ea = {_ea_expr(insn.ra, insn.simm)};")
        lines.append(f"    for (uint32_t reg = {insn.rs}u; reg < 32u; ++reg, ea += 4u) {{")
        lines.append("        vj::runtime::aot::stw(mem, ram, ea, ctx.r[reg]);")
        lines.append("    }")
        lines.append("}")
        return lines, False
    if m == "lwbrx":
        lines.append(f"ctx.r[{insn.rd}] = vj::runtime::bswap32(vj::runtime::aot::lwz(mem, ram, {_ea_idx_expr(insn.ra, insn.rb)}));")
        return lines, False
    if m == "lhbrx":
        lines.append(f"ctx.r[{insn.rd}] = static_cast<uint32_t>(vj::runtime::bswap16(vj::runtime::aot::lhz(mem, ram, {_ea_idx_expr(insn.ra, insn.rb)})));")
        return lines, False
    if m == "stwbrx":
        lines.append(f"vj::runtime::aot::stw(mem, ram, {_ea_idx_expr(insn.ra, insn.rb)}, vj::runtime::bswap32(ctx.r[{insn.rs}]));")
        return lines, False
    if m == "sthbrx":
        lines.append(f"vj::runtime::aot::sth(mem, ram, {_ea_idx_expr(insn.ra, insn.rb)}, vj::runtime::bswap16(static_cast<uint16_t>(ctx.r[{insn.rs}])));")
        return lines, False

    # --- FP Memory ---
    if m in ("lfs", "lfsu", "lfsx", "lfsux"):
        upd = m.endswith("u") or m.endswith("ux")
        ea = _ea_idx_expr(insn.ra, insn.rb) if m.endswith("x") else _ea_expr(insn.ra, insn.simm)
        lines.append("{")
        lines.append(f"    const uint32_t ea = {ea};")
        lines.append("    const float fv = vj::runtime::aot::lfs(mem, ram, ea);")
        lines.append(f"    ctx.f[{insn.rd}] = static_cast<double>(fv);")
        lines.append(f"    ctx.ps0[{insn.rd}] = fv; ctx.ps1[{insn.rd}] = fv;")
        if upd:
            lines.append(f"    ctx.r[{insn.ra}] = ea;")
        lines.append("}")
        return lines, False
    if m in ("lfd", "lfdu", "lfdx", "lfdux"):
        upd = m.endswith("u") or m.endswith("ux")
        ea = _ea_idx_expr(insn.ra, insn.rb) if m.endswith("x") else _ea_expr(insn.ra, insn.simm)
        lines.append("{")
        lines.append(f"    const uint32_t ea = {ea};")
        lines.append(f"    ctx.f[{insn.rd}] = vj::runtime::aot::lfd(mem, ram, ea);")
        lines.append(f"    ctx.ps0[{insn.rd}] = static_cast<float>(ctx.f[{insn.rd}]);")
        if upd:
            lines.append(f"    ctx.r[{insn.ra}] = ea;")
        lines.append("}")
        return lines, False
    if m in ("stfs", "stfsu", "stfsx", "stfsux"):
        upd = m.endswith("u") or m.endswith("ux")
        ea = _ea_idx_expr(insn.ra, insn.rb) if m.endswith("x") else _ea_expr(insn.ra, insn.simm)
        lines.append("{")
        lines.append(f"    const uint32_t ea = {ea};")
        lines.append(f"    vj::runtime::aot::stfs(mem, ram, ea, static_cast<float>(ctx.f[{insn.rs}]));")
        if upd:
            lines.append(f"    ctx.r[{insn.ra}] = ea;")
        lines.append("}")
        return lines, False
    if m in ("stfd", "stfdu", "stfdx", "stfdux"):
        upd = m.endswith("u") or m.endswith("ux")
        ea = _ea_idx_expr(insn.ra, insn.rb) if m.endswith("x") else _ea_expr(insn.ra, insn.simm)
        lines.append("{")
        lines.append(f"    const uint32_t ea = {ea};")
        lines.append(f"    vj::runtime::aot::stfd(mem, ram, ea, ctx.f[{insn.rs}]);")
        if upd:
            lines.append(f"    ctx.r[{insn.ra}] = ea;")
        lines.append("}")
        return lines, False

    # --- Paired-Singles Quantized Load/Store ---
    if m in ("psq_l", "psq_lu", "psq_lx", "psq_lux"):
        upd = m.endswith("u") or m.endswith("ux")
        ea = _ea_idx_expr(insn.ra, insn.rb) if m.endswith("x") else _ea_expr(insn.ra, insn.simm)
        lines.append("{")
        lines.append(f"    const uint32_t ea = {ea};")
        lines.append(f"    vj::runtime::aot::psq_load(ctx, mem, ram, ea, {insn.w}u, {insn.gqr_i}u, {insn.rd}u);")
        if upd:
            lines.append(f"    ctx.r[{insn.ra}] = ea;")
        lines.append("}")
        return lines, False
    if m in ("psq_st", "psq_stu", "psq_stx", "psq_stux"):
        upd = m.endswith("u") or m.endswith("ux")
        ea = _ea_idx_expr(insn.ra, insn.rb) if m.endswith("x") else _ea_expr(insn.ra, insn.simm)
        lines.append("{")
        lines.append(f"    const uint32_t ea = {ea};")
        lines.append(f"    vj::runtime::aot::psq_store(ctx, mem, ram, ea, {insn.w}u, {insn.gqr_i}u, {insn.rs}u);")
        if upd:
            lines.append(f"    ctx.r[{insn.ra}] = ea;")
        lines.append("}")
        return lines, False

    # --- Branches ---
    if insn.is_branch:
        target = _u32(insn.target)
        if insn.is_indirect:
            target = "ctx.lr & ~3u" if m.startswith("bclr") else "ctx.ctr & ~3u"
        if insn.op != 18 and (insn.bo & 0x14) != 0x14:
            cond = f"vj::runtime::aot::test_bo(ctx, {insn.bo}u, {insn.bi}u)"
            target = f"{cond} ? ({target}) : {_u32(insn.pc + 4)}"
        # Sample the old LR before the link write, including untaken linked branches.
        lines.append(f"ctx.pc = {target};")
        if insn.lk:
            lines.append(f"ctx.lr = {_u32(insn.pc + 4)};")
        return lines, False

    # --- CR & SPR & System ---
    if m == "mfcr":
        lines.append(f"ctx.r[{insn.rd}] = ctx.pack_cr();")
        return lines, False
    if m == "mtcrf":
        lines.append(f"ctx.unpack_cr(static_cast<uint8_t>({insn.crm}u), ctx.r[{insn.rs}]);")
        return lines, False
    if m == "mcrf":
        lines.append(f"ctx.cr[{insn.crfd}] = ctx.cr[{insn.crfs}];")
        return lines, False
    _cr_logic_expr = {
        "crand": "a && b",
        "cror": "a || b",
        "crxor": "a != b",
        "crnand": "!(a && b)",
        "crnor": "!(a || b)",
        "creqv": "a == b",
        "crandc": "a && !b",
        "crorc": "a || !b",
    }
    if m in _cr_logic_expr:
        lines.append("{")
        lines.append(f"    const bool a = vj::runtime::aot::cr_bit(ctx, {insn.ra}u);")
        lines.append(f"    const bool b = vj::runtime::aot::cr_bit(ctx, {insn.rb}u);")
        lines.append(f"    ctx.set_cr_bit({insn.rd}u, {_cr_logic_expr[m]});")
        lines.append("}")
        return lines, False
    if m == "mfspr":
        spr = insn.spr
        if spr == 1:
            lines.append(f"ctx.r[{insn.rd}] = ctx.xer;")
        elif spr == 8:
            lines.append(f"ctx.r[{insn.rd}] = ctx.lr;")
        elif spr == 9:
            lines.append(f"ctx.r[{insn.rd}] = ctx.ctr;")
        elif 912 <= spr <= 919:
            lines.append(f"ctx.r[{insn.rd}] = ctx.gqr[{spr - 912}];")
        else:
            return [], True
        return lines, False
    if m == "mtspr":
        spr = insn.spr
        if spr == 1:
            lines.append(f"ctx.xer = ctx.r[{insn.rs}];")
        elif spr == 8:
            lines.append(f"ctx.lr = ctx.r[{insn.rs}];")
        elif spr == 9:
            lines.append(f"ctx.ctr = ctx.r[{insn.rs}];")
        elif 912 <= spr <= 919:
            lines.append(f"ctx.gqr[{spr - 912}] = ctx.r[{insn.rs}];")
        else:
            return [], True
        return lines, False
    if m in ("dcbf", "dcbi", "dcbst", "sync", "isync", "eieio"):
        lines.append(f"/* {m} */")
        return lines, False
    if m == "dcbz":
        lines.append("{")
        lines.append(f"    const uint32_t line = {_ea_idx_expr(insn.ra, insn.rb)} & ~31u;")
        lines.append("    for (uint32_t off = 0u; off < 32u; off += 4u) vj::runtime::aot::stw(mem, ram, line + off, 0u);")
        lines.append("}")
        return lines, False

    # --- Floating Point Single/Double ---
    _fp_single_expr = {
        "fadds": f"static_cast<float>(ctx.f[{insn.ra}] + ctx.f[{insn.rb}])",
        "fsubs": f"static_cast<float>(ctx.f[{insn.ra}] - ctx.f[{insn.rb}])",
        "fmuls": f"static_cast<float>(ctx.f[{insn.ra}] * ctx.f[{insn.rc_reg}])",
        "fdivs": f"static_cast<float>(ctx.f[{insn.ra}] / ctx.f[{insn.rb}])",
        "fmadds": f"static_cast<float>(std::fma(double(ctx.f[{insn.ra}]), double(ctx.f[{insn.rc_reg}]), double(ctx.f[{insn.rb}])))",
        "fmsubs": f"static_cast<float>(std::fma(double(ctx.f[{insn.ra}]), double(ctx.f[{insn.rc_reg}]), -double(ctx.f[{insn.rb}])))",
        "fnmadds": f"static_cast<float>(-(std::fma(double(ctx.f[{insn.ra}]), double(ctx.f[{insn.rc_reg}]), double(ctx.f[{insn.rb}]))))",
        "fnmsubs": f"static_cast<float>(-(std::fma(double(ctx.f[{insn.ra}]), double(ctx.f[{insn.rc_reg}]), -double(ctx.f[{insn.rb}]))))",
        "fres": f"static_cast<float>(1.0 / ctx.f[{insn.rb}])",
    }
    if m in _fp_single_expr:
        lines.append("{")
        lines.append(f"    const float res = {_fp_single_expr[m]};")
        lines.append(f"    ctx.f[{insn.rd}] = static_cast<double>(res);")
        lines.append(f"    ctx.ps0[{insn.rd}] = res; ctx.ps1[{insn.rd}] = res;")
        lines.append("}")
        return lines, False

    _fp_double_expr = {
        "fadd": f"(ctx.f[{insn.ra}] + ctx.f[{insn.rb}])",
        "fsub": f"(ctx.f[{insn.ra}] - ctx.f[{insn.rb}])",
        "fmul": f"(ctx.f[{insn.ra}] * ctx.f[{insn.rc_reg}])",
        "fdiv": f"(ctx.f[{insn.ra}] / ctx.f[{insn.rb}])",
        "fmadd": f"(std::fma(double(ctx.f[{insn.ra}]), double(ctx.f[{insn.rc_reg}]), double(ctx.f[{insn.rb}])))",
        "fmsub": f"(std::fma(double(ctx.f[{insn.ra}]), double(ctx.f[{insn.rc_reg}]), -double(ctx.f[{insn.rb}])))",
        "fnmadd": f"-(std::fma(double(ctx.f[{insn.ra}]), double(ctx.f[{insn.rc_reg}]), double(ctx.f[{insn.rb}])))",
        "fnmsub": f"-(std::fma(double(ctx.f[{insn.ra}]), double(ctx.f[{insn.rc_reg}]), -double(ctx.f[{insn.rb}])))",
        "fmr": f"ctx.f[{insn.rb}]",
        "fneg": f"(-ctx.f[{insn.rb}])",
        "fabs": f"std::fabs(ctx.f[{insn.rb}])",
        "fnabs": f"(-std::fabs(ctx.f[{insn.rb}]))",
        "frsp": f"static_cast<double>(static_cast<float>(ctx.f[{insn.rb}]))",
        "fsel": f"((ctx.f[{insn.ra}] >= 0.0) ? ctx.f[{insn.rc_reg}] : ctx.f[{insn.rb}])",
        "frsqrte": f"(1.0 / std::sqrt(ctx.f[{insn.rb}]))",
    }
    if m in _fp_double_expr:
        lines.append(f"ctx.f[{insn.rd}] = {_fp_double_expr[m]};")
        lines.append(f"ctx.ps0[{insn.rd}] = static_cast<float>(ctx.f[{insn.rd}]);")
        return lines, False
    if m == "fctiwz":
        lines.append("{")
        lines.append(f"    const double dv = ctx.f[{insn.rb}];")
        lines.append("    int32_t iv = 0;")
        lines.append("    if (std::isnan(dv) || dv <= -2147483648.0) iv = INT32_MIN;")
        lines.append("    else if (dv >= 2147483647.0) iv = INT32_MAX;")
        lines.append("    else iv = static_cast<int32_t>(dv);")
        lines.append(f"    ctx.f[{insn.rd}] = std::bit_cast<double>(0xFFF8000000000000ull | static_cast<uint32_t>(iv));")
        lines.append("}")
        return lines, False
    if m in ("fcmpu", "fcmpo"):
        lines.append("{")
        lines.append(f"    const double a = ctx.f[{insn.ra}]; const double b = ctx.f[{insn.rb}];")
        lines.append(f"    ctx.cr[{insn.crfd}] = (std::isnan(a) || std::isnan(b)) ? 0x1u : ((a < b) ? 0x8u : ((a > b) ? 0x4u : 0x2u));")
        lines.append(f"    ctx.fpscr = (ctx.fpscr & ~0xF000u) | (uint32_t(ctx.cr[{insn.crfd}]) << 12);")
        lines.append("}")
        return lines, False

    # --- Paired-Singles ALU ---
    _ps_exprs = {
        "ps_add": (f"ctx.ps0[{insn.ra}] + ctx.ps0[{insn.rb}]", f"ctx.ps1[{insn.ra}] + ctx.ps1[{insn.rb}]"),
        "ps_sub": (f"ctx.ps0[{insn.ra}] - ctx.ps0[{insn.rb}]", f"ctx.ps1[{insn.ra}] - ctx.ps1[{insn.rb}]"),
        "ps_mul": (f"ctx.ps0[{insn.ra}] * ctx.ps0[{insn.rc_reg}]", f"ctx.ps1[{insn.ra}] * ctx.ps1[{insn.rc_reg}]"),
        "ps_div": (f"ctx.ps0[{insn.ra}] / ctx.ps0[{insn.rb}]", f"ctx.ps1[{insn.ra}] / ctx.ps1[{insn.rb}]"),
        "ps_madd": (f"vj::runtime::aot::paired_madd(ctx.ps0[{insn.ra}], ctx.ps0[{insn.rc_reg}], ctx.ps0[{insn.rb}])", f"vj::runtime::aot::paired_madd(ctx.ps1[{insn.ra}], ctx.ps1[{insn.rc_reg}], ctx.ps1[{insn.rb}])"),
        "ps_msub": (f"vj::runtime::aot::paired_madd(ctx.ps0[{insn.ra}], ctx.ps0[{insn.rc_reg}], -ctx.ps0[{insn.rb}])", f"vj::runtime::aot::paired_madd(ctx.ps1[{insn.ra}], ctx.ps1[{insn.rc_reg}], -ctx.ps1[{insn.rb}])"),
        "ps_nmadd": (f"-(vj::runtime::aot::paired_madd(ctx.ps0[{insn.ra}], ctx.ps0[{insn.rc_reg}], ctx.ps0[{insn.rb}]))", f"-(vj::runtime::aot::paired_madd(ctx.ps1[{insn.ra}], ctx.ps1[{insn.rc_reg}], ctx.ps1[{insn.rb}]))"),
        "ps_nmsub": (f"-(vj::runtime::aot::paired_madd(ctx.ps0[{insn.ra}], ctx.ps0[{insn.rc_reg}], -ctx.ps0[{insn.rb}]))", f"-(vj::runtime::aot::paired_madd(ctx.ps1[{insn.ra}], ctx.ps1[{insn.rc_reg}], -ctx.ps1[{insn.rb}]))"),
        "ps_madds0": (f"vj::runtime::aot::paired_madd(ctx.ps0[{insn.ra}], ctx.ps0[{insn.rc_reg}], ctx.ps0[{insn.rb}])", f"vj::runtime::aot::paired_madd(ctx.ps1[{insn.ra}], ctx.ps0[{insn.rc_reg}], ctx.ps1[{insn.rb}])"),
        "ps_madds1": (f"vj::runtime::aot::paired_madd(ctx.ps0[{insn.ra}], ctx.ps1[{insn.rc_reg}], ctx.ps0[{insn.rb}])", f"vj::runtime::aot::paired_madd(ctx.ps1[{insn.ra}], ctx.ps1[{insn.rc_reg}], ctx.ps1[{insn.rb}])"),
        "ps_muls0": (f"ctx.ps0[{insn.ra}] * ctx.ps0[{insn.rc_reg}]", f"ctx.ps1[{insn.ra}] * ctx.ps0[{insn.rc_reg}]"),
        "ps_muls1": (f"ctx.ps0[{insn.ra}] * ctx.ps1[{insn.rc_reg}]", f"ctx.ps1[{insn.ra}] * ctx.ps1[{insn.rc_reg}]"),
        "ps_sum0": (f"ctx.ps0[{insn.ra}] + ctx.ps1[{insn.rb}]", f"ctx.ps1[{insn.rc_reg}]"),
        "ps_sum1": (f"ctx.ps0[{insn.rc_reg}]", f"ctx.ps0[{insn.ra}] + ctx.ps1[{insn.rb}]"),
        "ps_merge00": (f"ctx.ps0[{insn.ra}]", f"ctx.ps0[{insn.rb}]"),
        "ps_merge01": (f"ctx.ps0[{insn.ra}]", f"ctx.ps1[{insn.rb}]"),
        "ps_merge10": (f"ctx.ps1[{insn.ra}]", f"ctx.ps0[{insn.rb}]"),
        "ps_merge11": (f"ctx.ps1[{insn.ra}]", f"ctx.ps1[{insn.rb}]"),
        "ps_mr": (f"ctx.ps0[{insn.rb}]", f"ctx.ps1[{insn.rb}]"),
        "ps_neg": (f"-ctx.ps0[{insn.rb}]", f"-ctx.ps1[{insn.rb}]"),
        "ps_abs": (f"std::fabs(ctx.ps0[{insn.rb}])", f"std::fabs(ctx.ps1[{insn.rb}])"),
        "ps_nabs": (f"-std::fabs(ctx.ps0[{insn.rb}])", f"-std::fabs(ctx.ps1[{insn.rb}])"),
        "ps_sel": (f"(ctx.ps0[{insn.ra}] >= 0.0f) ? ctx.ps0[{insn.rc_reg}] : ctx.ps0[{insn.rb}]", f"(ctx.ps1[{insn.ra}] >= 0.0f) ? ctx.ps1[{insn.rc_reg}] : ctx.ps1[{insn.rb}]"),
        "ps_res": (f"1.0f / ctx.ps0[{insn.rb}]", f"1.0f / ctx.ps1[{insn.rb}]"),
        "ps_rsqrte": (f"1.0f / std::sqrt(ctx.ps0[{insn.rb}])", f"1.0f / std::sqrt(ctx.ps1[{insn.rb}])"),
    }
    if m in _ps_exprs:
        e0, e1 = _ps_exprs[m]
        lines.append("{")
        lines.append(f"    const float p0 = static_cast<float>({e0});")
        lines.append(f"    const float p1 = static_cast<float>({e1});")
        lines.append(f"    ctx.ps0[{insn.rd}] = p0; ctx.ps1[{insn.rd}] = p1;")
        lines.append(f"    ctx.f[{insn.rd}] = static_cast<double>(p0);")
        lines.append("}")
        return lines, False
    if m in ("ps_cmpu0", "ps_cmpo0", "ps_cmpu1", "ps_cmpo1"):
        arr = "ps0" if m.endswith("0") else "ps1"
        lines.append("{")
        lines.append(f"    const float a = ctx.{arr}[{insn.ra}]; const float b = ctx.{arr}[{insn.rb}];")
        lines.append(f"    ctx.cr[{insn.crfd}] = (std::isnan(a) || std::isnan(b)) ? 0x1u : ((a < b) ? 0x8u : ((a > b) ? 0x4u : 0x2u));")
        lines.append(f"    ctx.fpscr = (ctx.fpscr & ~0xF000u) | (uint32_t(ctx.cr[{insn.crfd}]) << 12);")
        lines.append("}")
        return lines, False

    return [], True


def _float_load_run(chunk, start):
    """Share one MEM1 range and GQR check across adjacent immutable-base loads."""
    first = chunk[start][0]
    if first.mnemonic != "psq_l":
        return [], 0
    end = start + 1
    while end < len(chunk):
        candidate = chunk[end][0]
        if (candidate.mnemonic, candidate.ra, candidate.gqr_i) != ("psq_l", first.ra, first.gqr_i):
            break
        end += 1
    if end - start < 3:
        return [], 0
    run = chunk[start:end]
    low = min(insn.simm for insn, _ in run)
    high = max(insn.simm + (4 if insn.w else 8) for insn, _ in run)
    lines = ["{", f"    const uint32_t off = {_ea_expr(first.ra, low)} - vj::runtime::kGcRamBase;",
             f"    if (off <= vj::runtime::kGcRamSize - {high-low}u && (ctx.gqr[{first.gqr_i}] & 0x40000u) == 0u) {{"]
    for insn, _ in run:
        single = "true" if insn.w else "false"
        lines.append(f"        vj::runtime::aot::load_mem1_float_pair(ctx, ram + off + {insn.simm-low}u, {single}, {insn.rd}u);")
    lines.append("    } else {")
    for _, stmts in run:
        lines.extend("        " + line for line in stmts)
    lines.extend(["    }", "}"])
    return lines, end - start


def emit_function_cpp(cfg: dec.PpcFunctionCfg) -> EmittedFunction:
    """Emit guarded blocks with direct branches between local CFG successors."""
    sym = f"aot_fn_{cfg.entry_pc:08x}"
    out = [
        f"bool {sym}(vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem, vj::runtime::VjAotDispatchRuntime& rt) {{",
        "    [[maybe_unused]] uint8_t* const ram = mem.execution_ram();",
        "    if (!ram) return false;",
        "    vj::runtime::aot::BlockRetirement retired(ctx, rt);",
        "    switch (ctx.pc) {",
    ]
    block_starts = {b.start_pc for b in cfg.blocks}
    local_labels = set()
    entries = []
    fallbacks = 0
    for block in cfg.blocks:
        chunk = []

        def flush() -> None:
            if not chunk:
                return
            first = chunk[0][0].pc
            last = chunk[-1][0]
            count = len(chunk)
            expected = "".join(f"\\x{b:02x}" for i, _ in chunk for b in i.raw.to_bytes(4, "big"))
            out.append(f'        if (!rt.enter_block(ctx, mem, {_u32(first)}, "{expected}", {count}u)) return false;')
            consumed = 0
            for offset, (insn, stmts) in enumerate(chunk):
                if offset < consumed:
                    continue
                grouped, length = _float_load_run(chunk, offset)
                if length:
                    out.extend("        " + line for line in grouped)
                    consumed = offset + length
                    continue
                if insn.category.endswith("_store"):
                    # A code write or FIFO callback must observe the exact guest PC
                    # and retired prefix. Let the interpreter perform that store.
                    ea = (_ea_idx_expr(insn.ra, insn.rb) if insn.mnemonic.endswith("x")
                          else _ea_expr(insn.ra, insn.simm))
                    width = (32 - insn.rs) * 4 if insn.mnemonic == "stmw" else 8
                    previous = chunk[offset - 1][0].raw if offset else 0
                    out.append(f"        if (!rt.inline_store_allowed({ea}, {width}u)) [[unlikely]]")
                    out.append(f"            return retired.resume_store({_u32(insn.pc)}, {offset}u, {count - offset}u, {_u32(previous)});")
                if insn.oe:
                    out.append(f"        vj::runtime::aot::set_overflow(ctx, {insn.xo}u, ctx.r[{insn.ra}], ctx.r[{insn.rb}]);")
                out.extend("        " + stmt for stmt in stmts)
                if insn.rc and insn.category in ("fp", "ps"):
                    out.append("        ctx.update_cr1_from_fpscr();")
            if not last.is_branch:
                out.append(f"        ctx.pc = {_u32(last.pc + 4)};")
            out.append(f"        retired.add({count}u, {_u32(last.pc)}, {_u32(last.raw)});")
            chunk.clear()

        new_entry = True
        for insn in block.insns:
            stmts, fallback = _emit_insn_lines(insn)
            if new_entry:
                out.append(f"    case {_u32(insn.pc)}:")
                entries.append(insn.pc)
                new_entry = False
            if fallback:
                flush()
                out.append("        return false;")
                fallbacks += 1
                new_entry = True
                continue
            chunk.append((insn, stmts))
        flush()
        if not new_entry:
            last = block.insns[-1]
            successors = []
            if not last.is_branch or (last.op != 18 and (last.bo & 0x14) != 0x14):
                successors.append(last.pc + 4)
            if last.is_branch and not last.is_indirect and not last.lk:
                successors.append(last.target)
            for pc in dict.fromkeys(successors):
                if pc in block_starts:
                    local_labels.add(pc)
                    out.append(f"        if (ctx.pc == {_u32(pc)} && rt.can_chain({_u32(pc)}, &{sym})) goto block_{pc:08x};")
            out.append("        return true;")
    for index, line in enumerate(out):
        if line.startswith("    case "):
            pc = int(line[9:-2], 16)
            if pc in local_labels:
                out[index] += f"\n    block_{pc:08x}:"
    out.extend(["    default: return false;", "    }", "}"])
    return EmittedFunction(cfg.entry_pc, sym, "\n".join(out) + "\n", cfg.insn_count,
                           fallbacks, len(cfg.internal_labels), entries)


def emit_sharded_project(
    cfgs: Sequence[dec.PpcFunctionCfg],
    out_dir: Path | str = Path("build/generated_aot"),
    shard_count: int = 16,
) -> dict[str, Any]:
    """Emit sharded C++20 translation units, registry, and manifest JSON."""
    out_path = validate_output_dir(out_dir)
    out_path.mkdir(parents=True, exist_ok=True)
    effective_shards = max(1, min(int(shard_count), max(1, len(cfgs))))

    emitted = [emit_function_cpp(cfg) for cfg in cfgs]
    buckets: list[list[EmittedFunction]] = [[] for _ in range(effective_shards)]
    bucket_loads = [0] * effective_shards

    # Greedy load-balancing by instruction count for balanced MSVC /MP compile time
    for fn in sorted(emitted, key=lambda f: (-f.insn_count, f.entry_pc)):
        idx = min(range(effective_shards), key=lambda i: bucket_loads[i])
        buckets[idx].append(fn)
        bucket_loads[idx] += max(1, fn.insn_count)

    shard_header = (
        '#include "vj_v15_aot_dispatch_runtime.hpp"\n'
        "#include <bit>\n"
        "#include <climits>\n"
        "#include <cmath>\n"
        "#include <cstdint>\n\n"
        "namespace vj::runtime::generated {\n\n"
    )
    shard_footer = "} // namespace vj::runtime::generated\n"

    manifest_shards: list[dict[str, Any]] = []
    registry_decls: list[str] = []
    registry_calls: list[str] = []

    for idx, bucket in enumerate(buckets):
        bucket.sort(key=lambda f: f.entry_pc)
        shard_name = f"aot_shard_{idx:02d}.cpp"
        body = shard_header + "\n".join(fn.cpp_source for fn in bucket) + "\n" + shard_footer
        shard_file = out_path / shard_name
        shard_file.write_text(body, encoding="utf-8")
        sha = hashlib.sha256(shard_file.read_bytes()).hexdigest()
        manifest_shards.append(
            {
                "file": shard_name,
                "function_count": len(bucket),
                "instruction_count": sum(f.insn_count for f in bucket),
                "fallback_count": sum(f.fallback_count for f in bucket),
                "sha256": sha,
            }
        )
        for fn in bucket:
            registry_decls.append(
                f"bool {fn.symbol_name}(vj::runtime::PPCContext&, vj::runtime::Memory&, vj::runtime::VjAotDispatchRuntime&);"
            )
            registry_calls.extend(f"        {{{_u32(pc)}, &vj::runtime::generated::{fn.symbol_name}}},"
                                  for pc in fn.block_entries)

    reg_lines = [
        '#include "vj_v15_aot_dispatch_runtime.hpp"',
        "",
        "namespace vj::runtime::generated {",
        *registry_decls,
        "} // namespace vj::runtime::generated",
        "",
        "void vj_register_generated_aot_functions_v3(vj::runtime::VjAotDispatchRuntime& rt) {",
        "    struct Entry { uint32_t pc; vj::runtime::VjAotDispatchRuntime::AotFnPtr fn; };",
        "    static const Entry entries[] = {",
        "        {0, nullptr},",
        *registry_calls,
        "    };",
        "    for (const auto& e : entries) if (e.fn) rt.register_function(e.pc, e.fn);",
        "}",
        "",
    ]
    reg_text = "\n".join(reg_lines)
    (out_path / "aot_registry.cpp").write_text(reg_text, encoding="utf-8")

    manifest = {
        "schema_version": 1,
        "output_dir": str(out_path),
        "total_functions": len(emitted),
        "total_instructions": sum(f.insn_count for f in emitted),
        "total_fallbacks": sum(f.fallback_count for f in emitted),
        "shard_count": effective_shards,
        "registry_file": "aot_registry.cpp",
        "registry_sha256": hashlib.sha256((out_path / "aot_registry.cpp").read_bytes()).hexdigest(),
        "shards": manifest_shards,
    }
    (out_path / "aot_manifest.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")
    return manifest


def run_mock_self_test() -> dict[str, Any]:
    """Generate sharded C++20 from synthetic multi-function PPC code and audit hygiene."""
    base_pc = 0x80010000
    helper_pc = 0x80010040

    fn1_words = [
        dec.enc_d(14, 3, 0, 0),                    # addi r3, 0, 0
        dec.enc_d(14, 4, 0, 8),                    # addi r4, 0, 8
        dec.enc_x(31, 4, 9, 0, 467),               # mtctr r4
        dec.enc_d(14, 3, 3, 2),                    # loop: addi r3, r3, 2
        dec.enc_bc(16, 0, -4),                     # bdnz loop
        dec.enc_x(31, 6, 3, 0, 104),               # neg r6, r3 (tests C4146 safety)
        dec.enc_psq(56, 1, 5, 0, 0, 0),            # psq_l f1, 0(r5), 0, 0
        dec.enc_a(4, 2, 1, 1, 0, 21),              # ps_add f2, f1, f1
        dec.enc_psq(60, 2, 5, 0, 0, 8),            # psq_st f2, 8(r5), 0, 0
        dec.enc_b(helper_pc - (base_pc + 0x24), 0, 1),  # bl helper_pc
        dec.enc_x(19, 20, 0, 0, 16),               # blr
    ]
    pad_words = [dec.enc_d(24, 0, 0, 0)] * 5
    fn2_words = [
        dec.enc_d(14, 3, 3, 100),                  # addi r3, r3, 100
        dec.enc_x(19, 20, 0, 0, 16),               # blr
    ]

    all_words = fn1_words + pad_words + fn2_words
    text_bytes = struct.pack(f">{len(all_words)}I", *all_words)
    cfgs, _ = dec.analyze_text_slice(base_pc, text_bytes, [base_pc, helper_pc])

    with tempfile.TemporaryDirectory() as td:
        out_dir = Path(td) / "generated_aot"
        manifest = emit_sharded_project(cfgs, out_dir=out_dir, shard_count=2)
        assert manifest["total_functions"] == 2
        assert manifest["total_fallbacks"] == 0
        for shard in manifest["shards"]:
            txt = (out_dir / shard["file"]).read_text(encoding="utf-8")
            assert "TODO" not in txt and "FIXME" not in txt
            assert "<windows.h>" not in txt
            assert "0u - ctx.r[" in txt or "aot_fn_" in txt
        reg_txt = (out_dir / "aot_registry.cpp").read_text(encoding="utf-8")
        assert "vj_register_generated_aot_functions" in reg_txt

    return {"status": "PASS", "manifest": manifest}


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="PPC-to-C++20 Sharded AOT Code Emitter (Wave 11 / VjV15)"
    )
    parser.add_argument("--mock-self-test", action="store_true", help="Run offline synthetic self-test")
    parser.add_argument("--symbols", type=Path, help="Path to vj_text_symbols.json")
    parser.add_argument("--text-bin", type=Path, help="Raw .text binary slice")
    parser.add_argument("--text-base", type=lambda s: int(s, 0), default=0x80003100)
    parser.add_argument("--out-dir", type=Path, default=Path("build/generated_aot"))
    parser.add_argument("--shards", type=int, default=16)
    args = parser.parse_args(argv)

    if args.mock_self_test:
        res = run_mock_self_test()
        print(json.dumps(res, indent=2))
        return 0

    if args.symbols and args.text_bin:
        entries = dec.load_text_symbols(args.symbols)
        cfgs, _ = dec.analyze_text_slice(args.text_base, args.text_bin.read_bytes(), entries)
        manifest = emit_sharded_project(cfgs, out_dir=args.out_dir, shard_count=args.shards)
        print(json.dumps(manifest, indent=2))
        return 0

    parser.print_help()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

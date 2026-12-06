#!/usr/bin/env python3
"""Gekko PowerPC 750CL ISA Decoder & Function-Level CFG Analyzer (Wave 11 / VjV15).

Generic, zero-copyright static analysis tool for GameCube Gekko PowerPC 750CL
machine code. Pure Python 3.11+ standard library.
"""

from __future__ import annotations

import argparse
import json
import struct
import sys
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Sequence


def sign_extend(value: int, bits: int) -> int:
    """Sign-extend an unsigned integer of `bits` width to Python int."""
    sign_bit = 1 << (bits - 1)
    mask = (1 << bits) - 1
    v = value & mask
    return v - (1 << bits) if (v & sign_bit) else v


def decode_spr(raw: int) -> int:
    """Decode split 10-bit SPR field from mfspr/mtspr."""
    lo = (raw >> 16) & 0x1F
    hi = (raw >> 11) & 0x1F
    return (hi << 5) | lo


@dataclass(frozen=True, slots=True)
class PpcInsn:
    """Decoded Gekko PowerPC 750CL instruction."""

    pc: int
    raw: int
    op: int
    xo: int = 0
    mnemonic: str = "unknown"
    category: str = "unknown"
    rd: int = 0
    rs: int = 0
    ra: int = 0
    rb: int = 0
    rc_reg: int = 0
    simm: int = 0
    uimm: int = 0
    sh: int = 0
    mb: int = 0
    me: int = 0
    bo: int = 0
    bi: int = 0
    crfd: int = 0
    crfs: int = 0
    crm: int = 0
    spr: int = 0
    w: int = 0
    gqr_i: int = 0
    rc: bool = False
    oe: bool = False
    aa: bool = False
    lk: bool = False
    target: int = 0
    is_branch: bool = False
    is_call: bool = False
    is_return: bool = False
    is_indirect: bool = False
    is_terminator: bool = False
    supported: bool = True

    def to_dict(self) -> dict[str, Any]:
        return {
            "pc": f"0x{self.pc:08X}",
            "raw": f"0x{self.raw:08X}",
            "op": self.op,
            "xo": self.xo,
            "mnemonic": self.mnemonic,
            "category": self.category,
            "supported": self.supported,
            "target": f"0x{self.target:08X}" if self.target else None,
        }


@dataclass(slots=True)
class BasicBlock:
    """Single-entry basic block within a PPC function."""

    start_pc: int
    end_pc: int
    insns: list[PpcInsn] = field(default_factory=list)
    successors: list[int] = field(default_factory=list)
    fallthrough_pc: int | None = None


@dataclass(slots=True)
class PpcFunctionCfg:
    """Function-level decoded instructions, CFG, register usage, and stats."""

    entry_pc: int
    end_pc: int
    insns: list[PpcInsn]
    blocks: list[BasicBlock]
    internal_labels: set[int]
    direct_callees: set[int]
    has_indirect_branch: bool
    gpr_read: set[int]
    gpr_written: set[int]
    fpr_used: set[int]
    ps_used: bool
    unknown_count: int

    @property
    def insn_count(self) -> int:
        return len(self.insns)

    @property
    def is_fully_supported(self) -> bool:
        return self.unknown_count == 0

    def to_summary_dict(self) -> dict[str, Any]:
        return {
            "entry_pc": f"0x{self.entry_pc:08X}",
            "end_pc": f"0x{self.end_pc:08X}",
            "insn_count": self.insn_count,
            "block_count": len(self.blocks),
            "internal_labels": [f"0x{a:08X}" for a in sorted(self.internal_labels)],
            "direct_callees": [f"0x{a:08X}" for a in sorted(self.direct_callees)],
            "has_indirect_branch": self.has_indirect_branch,
            "gpr_read": sorted(self.gpr_read),
            "gpr_written": sorted(self.gpr_written),
            "fpr_used": sorted(self.fpr_used),
            "ps_used": self.ps_used,
            "unknown_count": self.unknown_count,
            "fully_supported": self.is_fully_supported,
        }


# ---------------------------------------------------------------------------
# Lookup tables for extended opcodes
# ---------------------------------------------------------------------------

_OP19_CR_OPS: dict[int, str] = {
    33: "crnor",
    129: "crandc",
    193: "crxor",
    225: "crnand",
    257: "crand",
    289: "creqv",
    417: "crorc",
    449: "cror",
}

_OP31_MEM_LOAD_X: dict[int, str] = {
    23: "lwzx",
    55: "lwzux",
    87: "lbzx",
    119: "lbzux",
    279: "lhzx",
    311: "lhzux",
    343: "lhax",
    375: "lhaux",
    534: "lwbrx",
    790: "lhbrx",
}

_OP31_MEM_STORE_X: dict[int, str] = {
    151: "stwx",
    183: "stwux",
    215: "stbx",
    247: "stbux",
    407: "sthx",
    439: "sthux",
    662: "stwbrx",
    918: "sthbrx",
}

_OP31_FP_LOAD_X: dict[int, str] = {
    535: "lfsx",
    567: "lfsux",
    599: "lfdx",
    631: "lfdux",
}

_OP31_FP_STORE_X: dict[int, str] = {
    663: "stfsx",
    695: "stfsux",
    727: "stfdx",
    759: "stfdux",
}

_OP31_ALU_OE: dict[int, str] = {
    8: "subfc",
    10: "addc",
    40: "subf",
    104: "neg",
    136: "subfe",
    138: "adde",
    200: "subfze",
    202: "addze",
    232: "subfme",
    234: "addme",
    235: "mullw",
    266: "add",
    459: "divwu",
    491: "divw",
}

_OP31_ALU_NO_OE: dict[int, str] = {
    11: "mulhwu",
    75: "mulhw",
}

_OP31_LOGIC_SHIFT: dict[int, str] = {
    24: "slw",
    26: "cntlzw",
    28: "and",
    60: "andc",
    124: "nor",
    284: "eqv",
    316: "xor",
    412: "orc",
    444: "or",
    476: "nand",
    536: "srw",
    792: "sraw",
    824: "srawi",
    922: "extsh",
    954: "extsb",
}

_OP31_CACHE_SYNC: dict[int, str] = {
    54: "dcbst",
    86: "dcbf",
    470: "dcbi",
    598: "sync",
    854: "eieio",
    982: "icbi",
    1014: "dcbz",
}

_OP59_FP_SINGLE: dict[int, str] = {
    18: "fdivs",
    20: "fsubs",
    21: "fadds",
    24: "fres",
    25: "fmuls",
    28: "fmsubs",
    29: "fmadds",
    30: "fnmsubs",
    31: "fnmadds",
}

_OP63_FP_AFORM: dict[int, str] = {
    18: "fdiv",
    20: "fsub",
    21: "fadd",
    23: "fsel",
    25: "fmul",
    26: "frsqrte",
    28: "fmsub",
    29: "fmadd",
    30: "fnmsub",
    31: "fnmadd",
}

_OP63_FP_XFORM: dict[int, str] = {
    0: "fcmpu",
    12: "frsp",
    15: "fctiwz",
    32: "fcmpo",
    40: "fneg",
    72: "fmr",
    136: "fnabs",
    264: "fabs",
}

_OP4_PS_AFORM: dict[int, str] = {
    10: "ps_sum0",
    11: "ps_sum1",
    12: "ps_muls0",
    13: "ps_muls1",
    14: "ps_madds0",
    15: "ps_madds1",
    18: "ps_div",
    20: "ps_sub",
    21: "ps_add",
    23: "ps_sel",
    24: "ps_res",
    25: "ps_mul",
    26: "ps_rsqrte",
    28: "ps_msub",
    29: "ps_madd",
    30: "ps_nmsub",
    31: "ps_nmadd",
}

_OP4_PS_XFORM: dict[int, str] = {
    0: "ps_cmpu0",
    32: "ps_cmpo0",
    40: "ps_neg",
    64: "ps_cmpu1",
    72: "ps_mr",
    96: "ps_cmpo1",
    136: "ps_nabs",
    264: "ps_abs",
    528: "ps_merge00",
    560: "ps_merge01",
    592: "ps_merge10",
    624: "ps_merge11",
}

_OP4_PSQ_XFORM: dict[int, str] = {
    6: "psq_lx",
    7: "psq_stx",
    38: "psq_lux",
    39: "psq_stux",
}


def decode_insn(pc: int, raw: int) -> PpcInsn:
    """Decode a single 32-bit big-endian-value Gekko PowerPC 750CL instruction."""
    raw &= 0xFFFFFFFF
    pc &= 0xFFFFFFFF
    op = (raw >> 26) & 0x3F
    rd = (raw >> 21) & 0x1F
    ra = (raw >> 16) & 0x1F
    rb = (raw >> 11) & 0x1F
    rc_reg = (raw >> 6) & 0x1F
    me = (raw >> 1) & 0x1F
    rc = bool(raw & 1)
    uimm = raw & 0xFFFF
    simm = sign_extend(uimm, 16)

    # --- Immediate integer arithmetic & compare ---
    if op == 7:
        return PpcInsn(pc, raw, op, mnemonic="mulli", category="alu_imm", rd=rd, ra=ra, simm=simm)
    if op == 8:
        return PpcInsn(pc, raw, op, mnemonic="subfic", category="alu_imm", rd=rd, ra=ra, simm=simm)
    if op == 10:
        return PpcInsn(pc, raw, op, mnemonic="cmplwi", category="cmp", crfd=(rd >> 2) & 7, ra=ra, uimm=uimm)
    if op == 11:
        return PpcInsn(pc, raw, op, mnemonic="cmpwi", category="cmp", crfd=(rd >> 2) & 7, ra=ra, simm=simm)
    if op == 12:
        return PpcInsn(pc, raw, op, mnemonic="addic", category="alu_imm", rd=rd, ra=ra, simm=simm)
    if op == 13:
        return PpcInsn(pc, raw, op, mnemonic="addic.", category="alu_imm", rd=rd, ra=ra, simm=simm, rc=True)
    if op == 14:
        return PpcInsn(pc, raw, op, mnemonic="addi", category="alu_imm", rd=rd, ra=ra, simm=simm)
    if op == 15:
        return PpcInsn(pc, raw, op, mnemonic="addis", category="alu_imm", rd=rd, ra=ra, simm=simm)

    # --- Conditional Branch (op=16) ---
    if op == 16:
        aa = bool((raw >> 1) & 1)
        lk = bool(raw & 1)
        bd = sign_extend(raw & 0xFFFC, 16)
        target = (bd if aa else (pc + bd)) & 0xFFFFFFFF
        mnem = ("bcla" if lk else "bca") if aa else ("bcl" if lk else "bc")
        uncond = ((rd & 0x14) == 0x14)
        return PpcInsn(
            pc, raw, op, mnemonic=mnem, category="branch",
            bo=rd, bi=ra, simm=bd, aa=aa, lk=lk, target=target,
            is_branch=True, is_call=lk, is_terminator=(not lk and uncond),
        )

    # --- Unconditional Branch (op=18) ---
    if op == 18:
        aa = bool((raw >> 1) & 1)
        lk = bool(raw & 1)
        li = sign_extend(raw & 0x03FFFFFC, 26)
        target = (li if aa else (pc + li)) & 0xFFFFFFFF
        mnem = ("bla" if lk else "ba") if aa else ("bl" if lk else "b")
        return PpcInsn(
            pc, raw, op, mnemonic=mnem, category="branch",
            simm=li, aa=aa, lk=lk, target=target,
            is_branch=True, is_call=lk, is_terminator=(not lk),
        )

    # --- Branch to LR/CTR, CR logical, isync (op=19) ---
    if op == 19:
        xo = (raw >> 1) & 0x3FF
        if xo == 0:
            return PpcInsn(
                pc, raw, op, xo=xo, mnemonic="mcrf", category="cr",
                crfd=(rd >> 2) & 7, crfs=(ra >> 2) & 7,
            )
        if xo == 16:
            lk = bool(raw & 1)
            uncond = ((rd & 0x14) == 0x14)
            return PpcInsn(
                pc, raw, op, xo=xo, mnemonic=("bclrl" if lk else "bclr"),
                category="branch", bo=rd, bi=ra, lk=lk,
                is_branch=True, is_call=lk, is_return=(not lk),
                is_indirect=True, is_terminator=(not lk and uncond),
            )
        if xo == 150:
            return PpcInsn(pc, raw, op, xo=xo, mnemonic="isync", category="system")
        if xo == 528:
            lk = bool(raw & 1)
            uncond = ((rd & 0x14) == 0x14)
            return PpcInsn(
                pc, raw, op, xo=xo, mnemonic=("bcctrl" if lk else "bcctr"),
                category="branch", bo=rd, bi=ra, lk=lk,
                is_branch=True, is_call=lk, is_indirect=True,
                is_terminator=(not lk and uncond),
            )
        if xo in _OP19_CR_OPS:
            return PpcInsn(
                pc, raw, op, xo=xo, mnemonic=_OP19_CR_OPS[xo], category="cr",
                rd=rd, ra=ra, rb=rb,
            )
        return PpcInsn(pc, raw, op, xo=xo, mnemonic="unknown", category="unknown", supported=False)

    # --- Rotate & Mask (op=20, 21, 23) ---
    if op == 20:
        return PpcInsn(
            pc, raw, op, mnemonic="rlwimi", category="rotate",
            rs=rd, ra=ra, sh=rb, mb=rc_reg, me=me, rc=rc,
        )
    if op == 21:
        return PpcInsn(
            pc, raw, op, mnemonic="rlwinm", category="rotate",
            rs=rd, ra=ra, sh=rb, mb=rc_reg, me=me, rc=rc,
        )
    if op == 23:
        return PpcInsn(
            pc, raw, op, mnemonic="rlwnm", category="rotate",
            rs=rd, ra=ra, rb=rb, mb=rc_reg, me=me, rc=rc,
        )

    # --- Logical Immediates (op=24..29) ---
    _logic_imm = {
        24: ("ori", False),
        25: ("oris", False),
        26: ("xori", False),
        27: ("xoris", False),
        28: ("andi.", True),
        29: ("andis.", True),
    }
    if op in _logic_imm:
        mnem, sets_rc = _logic_imm[op]
        return PpcInsn(
            pc, raw, op, mnemonic=mnem, category="logic_imm",
            rs=rd, ra=ra, uimm=uimm, rc=sets_rc,
        )

    # --- Extended Opcode 31 (Integer ALU, Indexed Memory, System/SPR) ---
    if op == 31:
        xo = (raw >> 1) & 0x3FF
        if xo == 0:
            return PpcInsn(pc, raw, op, xo=xo, mnemonic="cmpw", category="cmp", crfd=(rd >> 2) & 7, ra=ra, rb=rb)
        if xo == 32:
            return PpcInsn(pc, raw, op, xo=xo, mnemonic="cmplw", category="cmp", crfd=(rd >> 2) & 7, ra=ra, rb=rb)
        if xo == 19:
            return PpcInsn(pc, raw, op, xo=xo, mnemonic="mfcr", category="cr", rd=rd)
        if xo == 144:
            crm = (raw >> 12) & 0xFF
            return PpcInsn(pc, raw, op, xo=xo, mnemonic="mtcrf", category="cr", rs=rd, crm=crm)
        if xo == 339:
            return PpcInsn(pc, raw, op, xo=xo, mnemonic="mfspr", category="spr", rd=rd, spr=decode_spr(raw))
        if xo == 467:
            return PpcInsn(pc, raw, op, xo=xo, mnemonic="mtspr", category="spr", rs=rd, spr=decode_spr(raw))

        if xo in _OP31_MEM_LOAD_X:
            return PpcInsn(pc, raw, op, xo=xo, mnemonic=_OP31_MEM_LOAD_X[xo], category="mem_load", rd=rd, ra=ra, rb=rb)
        if xo in _OP31_MEM_STORE_X:
            return PpcInsn(pc, raw, op, xo=xo, mnemonic=_OP31_MEM_STORE_X[xo], category="mem_store", rs=rd, ra=ra, rb=rb)
        if xo in _OP31_FP_LOAD_X:
            return PpcInsn(pc, raw, op, xo=xo, mnemonic=_OP31_FP_LOAD_X[xo], category="fp_load", rd=rd, ra=ra, rb=rb)
        if xo in _OP31_FP_STORE_X:
            return PpcInsn(pc, raw, op, xo=xo, mnemonic=_OP31_FP_STORE_X[xo], category="fp_store", rs=rd, ra=ra, rb=rb)
        if xo in _OP31_LOGIC_SHIFT:
            mnem = _OP31_LOGIC_SHIFT[xo]
            return PpcInsn(
                pc, raw, op, xo=xo, mnemonic=mnem, category="alu_logic",
                rs=rd, ra=ra, rb=rb, sh=rb, rc=rc,
            )
        if xo in _OP31_CACHE_SYNC:
            return PpcInsn(pc, raw, op, xo=xo, mnemonic=_OP31_CACHE_SYNC[xo], category="system", ra=ra, rb=rb)
        if xo in _OP31_ALU_NO_OE:
            return PpcInsn(
                pc, raw, op, xo=xo, mnemonic=_OP31_ALU_NO_OE[xo], category="alu",
                rd=rd, ra=ra, rb=rb, rc=rc,
            )
        xo9 = xo & 0x1FF
        oe = bool((xo >> 9) & 1)
        if xo9 in _OP31_ALU_OE:
            return PpcInsn(
                pc, raw, op, xo=xo9, mnemonic=_OP31_ALU_OE[xo9], category="alu",
                rd=rd, ra=ra, rb=rb, rc=rc, oe=oe,
            )
        return PpcInsn(pc, raw, op, xo=xo, mnemonic="unknown", category="unknown", supported=False)

    # --- D-Form Integer & FP Memory Load/Store (op=32..55) ---
    _d_mem_load = {
        32: "lwz", 33: "lwzu", 34: "lbz", 35: "lbzu",
        40: "lhz", 41: "lhzu", 42: "lha", 43: "lhau", 46: "lmw",
    }
    if op in _d_mem_load:
        return PpcInsn(pc, raw, op, mnemonic=_d_mem_load[op], category="mem_load", rd=rd, ra=ra, simm=simm)

    _d_mem_store = {
        36: "stw", 37: "stwu", 38: "stb", 39: "stbu",
        44: "sth", 45: "sthu", 47: "stmw",
    }
    if op in _d_mem_store:
        return PpcInsn(pc, raw, op, mnemonic=_d_mem_store[op], category="mem_store", rs=rd, ra=ra, simm=simm)

    _d_fp_load = {48: "lfs", 49: "lfsu", 50: "lfd", 51: "lfdu"}
    if op in _d_fp_load:
        return PpcInsn(pc, raw, op, mnemonic=_d_fp_load[op], category="fp_load", rd=rd, ra=ra, simm=simm)

    _d_fp_store = {52: "stfs", 53: "stfsu", 54: "stfd", 55: "stfdu"}
    if op in _d_fp_store:
        return PpcInsn(pc, raw, op, mnemonic=_d_fp_store[op], category="fp_store", rs=rd, ra=ra, simm=simm)

    # --- Gekko Paired-Singles Quantized Load/Store (op=56, 57, 60, 61) ---
    if op in (56, 57, 60, 61):
        psq_map = {56: ("psq_l", "ps_load"), 57: ("psq_lu", "ps_load"),
                   60: ("psq_st", "ps_store"), 61: ("psq_stu", "ps_store")}
        mnem, cat = psq_map[op]
        w = (raw >> 15) & 1
        gqr_i = (raw >> 12) & 7
        d12 = sign_extend(raw & 0xFFF, 12)
        if cat == "ps_load":
            return PpcInsn(pc, raw, op, mnemonic=mnem, category=cat, rd=rd, ra=ra, simm=d12, w=w, gqr_i=gqr_i)
        return PpcInsn(pc, raw, op, mnemonic=mnem, category=cat, rs=rd, ra=ra, simm=d12, w=w, gqr_i=gqr_i)

    # --- Single-Precision FP (op=59) ---
    if op == 59:
        xo5 = (raw >> 1) & 0x1F
        if xo5 in _OP59_FP_SINGLE:
            return PpcInsn(
                pc, raw, op, xo=xo5, mnemonic=_OP59_FP_SINGLE[xo5], category="fp",
                rd=rd, ra=ra, rb=rb, rc_reg=rc_reg, rc=rc,
            )
        return PpcInsn(pc, raw, op, xo=xo5, mnemonic="unknown", category="unknown", supported=False)

    # --- Double-Precision FP (op=63) ---
    if op == 63:
        xo10 = (raw >> 1) & 0x3FF
        if xo10 in _OP63_FP_XFORM:
            mnem = _OP63_FP_XFORM[xo10]
            if mnem in ("fcmpu", "fcmpo"):
                return PpcInsn(pc, raw, op, xo=xo10, mnemonic=mnem, category="fp_cmp", crfd=(rd >> 2) & 7, ra=ra, rb=rb)
            return PpcInsn(pc, raw, op, xo=xo10, mnemonic=mnem, category="fp", rd=rd, ra=ra, rb=rb, rc=rc)
        xo5 = (raw >> 1) & 0x1F
        if xo5 in _OP63_FP_AFORM:
            return PpcInsn(
                pc, raw, op, xo=xo5, mnemonic=_OP63_FP_AFORM[xo5], category="fp",
                rd=rd, ra=ra, rb=rb, rc_reg=rc_reg, rc=rc,
            )
        return PpcInsn(pc, raw, op, xo=xo10, mnemonic="unknown", category="unknown", supported=False)

    # --- Gekko Paired-Singles ALU & Indexed Quantized Load/Store (op=4) ---
    if op == 4:
        xo6 = (raw >> 1) & 0x3F
        if xo6 in _OP4_PSQ_XFORM:
            mnem = _OP4_PSQ_XFORM[xo6]
            w = (raw >> 10) & 1
            gqr_i = (raw >> 7) & 7
            is_load = mnem in ("psq_lx", "psq_lux")
            cat = "ps_load" if is_load else "ps_store"
            if is_load:
                return PpcInsn(pc, raw, op, xo=xo6, mnemonic=mnem, category=cat, rd=rd, ra=ra, rb=rb, w=w, gqr_i=gqr_i)
            return PpcInsn(pc, raw, op, xo=xo6, mnemonic=mnem, category=cat, rs=rd, ra=ra, rb=rb, w=w, gqr_i=gqr_i)
        xo5 = (raw >> 1) & 0x1F
        if xo5 in _OP4_PS_AFORM:
            return PpcInsn(
                pc, raw, op, xo=xo5, mnemonic=_OP4_PS_AFORM[xo5], category="ps",
                rd=rd, ra=ra, rb=rb, rc_reg=rc_reg, rc=rc,
            )
        xo10 = (raw >> 1) & 0x3FF
        if xo10 in _OP4_PS_XFORM:
            mnem = _OP4_PS_XFORM[xo10]
            if mnem.startswith("ps_cmp"):
                return PpcInsn(pc, raw, op, xo=xo10, mnemonic=mnem, category="ps_cmp", crfd=(rd >> 2) & 7, ra=ra, rb=rb)
            return PpcInsn(
                pc, raw, op, xo=xo10, mnemonic=mnem, category="ps",
                rd=rd, ra=ra, rb=rb, rc=rc,
            )
        return PpcInsn(pc, raw, op, xo=xo10, mnemonic="unknown", category="unknown", supported=False)

    return PpcInsn(pc, raw, op, mnemonic="unknown", category="unknown", supported=False)


def _record_register_usage(
    insn: PpcInsn,
    gpr_read: set[int],
    gpr_written: set[int],
    fpr_used: set[int],
) -> bool:
    """Update register read/write sets and return True if Paired-Singles used."""
    cat = insn.category
    m = insn.mnemonic
    ps_used = cat in ("ps", "ps_cmp", "ps_load", "ps_store")

    if cat == "alu_imm":
        gpr_written.add(insn.rd)
        if m in ("addi", "addis"):
            if insn.ra != 0:
                gpr_read.add(insn.ra)
        else:
            gpr_read.add(insn.ra)
    elif cat == "alu":
        gpr_written.add(insn.rd)
        gpr_read.add(insn.ra)
        if m not in ("neg", "addze", "subfze", "addme", "subfme"):
            gpr_read.add(insn.rb)
    elif cat in ("logic_imm", "rotate"):
        gpr_written.add(insn.ra)
        gpr_read.add(insn.rs)
        if m == "rlwimi":
            gpr_read.add(insn.ra)
        if m == "rlwnm":
            gpr_read.add(insn.rb)
    elif cat == "alu_logic":
        gpr_written.add(insn.ra)
        gpr_read.add(insn.rs)
        if m not in ("cntlzw", "srawi", "extsb", "extsh"):
            gpr_read.add(insn.rb)
    elif cat == "cmp":
        gpr_read.add(insn.ra)
        if m in ("cmpw", "cmplw"):
            gpr_read.add(insn.rb)
    elif cat == "mem_load":
        if m == "lmw":
            for reg in range(insn.rd, 32):
                gpr_written.add(reg)
        else:
            gpr_written.add(insn.rd)
        if insn.ra != 0:
            gpr_read.add(insn.ra)
        if m.endswith("u") or m.endswith("ux"):
            gpr_written.add(insn.ra)
        if m.endswith("x"):
            gpr_read.add(insn.rb)
    elif cat == "mem_store":
        if m == "stmw":
            for reg in range(insn.rs, 32):
                gpr_read.add(reg)
        else:
            gpr_read.add(insn.rs)
        if insn.ra != 0:
            gpr_read.add(insn.ra)
        if m.endswith("u") or m.endswith("ux"):
            gpr_written.add(insn.ra)
        if m.endswith("x"):
            gpr_read.add(insn.rb)
    elif cat in ("fp_load", "ps_load"):
        fpr_used.add(insn.rd)
        if insn.ra != 0:
            gpr_read.add(insn.ra)
        if m.endswith("u") or m.endswith("ux"):
            gpr_written.add(insn.ra)
        if m.endswith("x"):
            gpr_read.add(insn.rb)
    elif cat in ("fp_store", "ps_store"):
        fpr_used.add(insn.rs)
        if insn.ra != 0:
            gpr_read.add(insn.ra)
        if m.endswith("u") or m.endswith("ux"):
            gpr_written.add(insn.ra)
        if m.endswith("x"):
            gpr_read.add(insn.rb)
    elif cat in ("fp", "ps"):
        fpr_used.add(insn.rd)
        if m not in ("fmr", "fneg", "fabs", "fnabs", "frsp", "fctiwz", "fres", "frsqrte",
                     "ps_mr", "ps_neg", "ps_abs", "ps_nabs", "ps_res", "ps_rsqrte"):
            fpr_used.add(insn.ra)
        if m not in ("fmul", "fmuls", "ps_mul", "ps_muls0", "ps_muls1"):
            fpr_used.add(insn.rb)
        if m in ("fmadd", "fmsub", "fnmadd", "fnmsub", "fmadds", "fmsubs", "fnmadds", "fnmsubs",
                 "fmul", "fmuls", "fsel", "ps_mul", "ps_madd", "ps_msub", "ps_nmadd", "ps_nmsub",
                 "ps_madds0", "ps_madds1", "ps_muls0", "ps_muls1", "ps_sum0", "ps_sum1", "ps_sel"):
            fpr_used.add(insn.rc_reg)
    elif cat in ("fp_cmp", "ps_cmp"):
        fpr_used.add(insn.ra)
        fpr_used.add(insn.rb)
    elif cat == "spr":
        if m == "mfspr":
            gpr_written.add(insn.rd)
        elif m == "mtspr":
            gpr_read.add(insn.rs)
    elif cat == "cr":
        if m == "mfcr":
            gpr_written.add(insn.rd)
        elif m == "mtcrf":
            gpr_read.add(insn.rs)

    return ps_used


def analyze_function(
    entry_pc: int,
    words: Sequence[int],
    known_entries: set[int] | None = None,
) -> PpcFunctionCfg:
    """Decode a function's instruction words and construct its CFG and metadata."""
    entry_pc &= 0xFFFFFFFF
    end_pc = (entry_pc + len(words) * 4) & 0xFFFFFFFF
    known = known_entries if known_entries is not None else set()

    insns: list[PpcInsn] = []
    internal_labels: set[int] = set()
    direct_callees: set[int] = set()
    has_indirect_branch = False
    gpr_read: set[int] = set()
    gpr_written: set[int] = set()
    fpr_used: set[int] = set()
    ps_used = False
    unknown_count = 0

    for idx, raw in enumerate(words):
        pc = (entry_pc + idx * 4) & 0xFFFFFFFF
        insn = decode_insn(pc, raw)
        insns.append(insn)

        if not insn.supported:
            unknown_count += 1
        if _record_register_usage(insn, gpr_read, gpr_written, fpr_used):
            ps_used = True

        if insn.is_indirect and not insn.is_return:
            has_indirect_branch = True

        if insn.is_branch and insn.target != 0:
            if insn.is_call:
                direct_callees.add(insn.target)
            elif entry_pc <= insn.target < end_pc and (insn.target == entry_pc or insn.target not in known):
                internal_labels.add(insn.target)
            else:
                # Tail call or external branch
                direct_callees.add(insn.target)

    # Partition into BasicBlocks
    leaders: set[int] = set()
    if insns:
        leaders.add(entry_pc)
    for lbl in internal_labels:
        if entry_pc <= lbl < end_pc:
            leaders.add(lbl)
    for idx, insn in enumerate(insns):
        if insn.is_branch and idx + 1 < len(insns):
            leaders.add(insns[idx + 1].pc)

    blocks: list[BasicBlock] = []
    if insns:
        sorted_leaders = sorted(leaders)
        leader_index = {pc: i for i, pc in enumerate(sorted_leaders)}
        pc_to_idx = {insn.pc: i for i, insn in enumerate(insns)}

        for b_idx, start_pc in enumerate(sorted_leaders):
            start_i = pc_to_idx[start_pc]
            next_start_pc = sorted_leaders[b_idx + 1] if (b_idx + 1) < len(sorted_leaders) else end_pc
            end_i = pc_to_idx[next_start_pc] if next_start_pc in pc_to_idx else len(insns)
            blk_insns = insns[start_i:end_i]
            if not blk_insns:
                continue
            last = blk_insns[-1]
            succs: list[int] = []
            fallthrough: int | None = None

            if not last.is_terminator:
                ft = (last.pc + 4) & 0xFFFFFFFF
                if ft < end_pc and ft in leader_index:
                    fallthrough = ft
                    succs.append(ft)

            if last.is_branch and not last.is_call and not last.is_indirect:
                if last.target in leader_index and last.target not in succs:
                    succs.append(last.target)

            blocks.append(
                BasicBlock(
                    start_pc=start_pc,
                    end_pc=(last.pc + 4) & 0xFFFFFFFF,
                    insns=blk_insns,
                    successors=succs,
                    fallthrough_pc=fallthrough,
                )
            )

    return PpcFunctionCfg(
        entry_pc=entry_pc,
        end_pc=end_pc,
        insns=insns,
        blocks=blocks,
        internal_labels=internal_labels,
        direct_callees=direct_callees,
        has_indirect_branch=has_indirect_branch,
        gpr_read=gpr_read,
        gpr_written=gpr_written,
        fpr_used=fpr_used,
        ps_used=ps_used,
        unknown_count=unknown_count,
    )


def _parse_pc_value(val: Any) -> int | None:
    if isinstance(val, int):
        return val & 0xFFFFFFFF
    if isinstance(val, str):
        s = val.strip()
        try:
            return int(s, 16) if s.lower().startswith("0x") else int(s, 10)
        except ValueError:
            return None
    return None


def load_text_symbols(path: Path | str) -> list[int]:
    """Load sorted unique function entry PCs from `vj_text_symbols.json`.

    Supports both `{"entries": [...]}` and `{"symbols": [...]}` schemas,
    where each item may be an int, hex string, or dict with `pc`/`addr`/`address`/`entry_pc`.
    """
    data = json.loads(Path(path).read_text(encoding="utf-8"))
    raw_items: list[Any] = []
    if isinstance(data, list):
        raw_items = data
    elif isinstance(data, dict):
        if "entries" in data and isinstance(data["entries"], list):
            raw_items = data["entries"]
        elif "symbols" in data and isinstance(data["symbols"], list):
            raw_items = data["symbols"]
        elif "functions" in data and isinstance(data["functions"], list):
            raw_items = data["functions"]

    entries: set[int] = set()
    for item in raw_items:
        pc: int | None = None
        if isinstance(item, dict):
            for key in ("entry_pc", "pc", "addr", "address", "vaddr"):
                if key in item:
                    pc = _parse_pc_value(item[key])
                    break
        else:
            pc = _parse_pc_value(item)
        if pc is not None and (pc & 3) == 0 and 0x80000000 <= pc < 0x81800000:
            entries.add(pc)
    return sorted(entries)


def analyze_text_slice(
    text_base: int,
    text_bytes: bytes,
    entry_pcs: Sequence[int],
) -> tuple[list[PpcFunctionCfg], dict[str, Any]]:
    """Batch-analyze functions in a `.text` byte slice using sorted entry PCs."""
    text_end = text_base + len(text_bytes)
    valid_entries = sorted(
        {pc for pc in entry_pcs if text_base <= pc < text_end and ((pc - text_base) & 3) == 0}
    )
    known = set(valid_entries)
    cfgs: list[PpcFunctionCfg] = []
    total_insns = 0
    supported_insns = 0
    pure_native_funcs = 0

    for idx, entry in enumerate(valid_entries):
        next_pc = valid_entries[idx + 1] if (idx + 1) < len(valid_entries) else text_end
        byte_start = entry - text_base
        byte_end = min(next_pc - text_base, len(text_bytes))
        word_count = (byte_end - byte_start) // 4
        if word_count <= 0:
            continue
        words = struct.unpack(f">{word_count}I", text_bytes[byte_start : byte_start + word_count * 4])
        cfg = analyze_function(entry, words, known)
        cfgs.append(cfg)
        total_insns += cfg.insn_count
        supported_insns += cfg.insn_count - cfg.unknown_count
        if cfg.is_fully_supported:
            pure_native_funcs += 1

    summary = {
        "function_count": len(cfgs),
        "total_insns": total_insns,
        "supported_insns": supported_insns,
        "unknown_insns": total_insns - supported_insns,
        "insn_coverage_pct": round((supported_insns * 100.0 / total_insns), 2) if total_insns else 100.0,
        "pure_native_functions": pure_native_funcs,
        "pure_native_ratio_pct": round((pure_native_funcs * 100.0 / len(cfgs)), 2) if cfgs else 100.0,
    }
    return cfgs, summary


# ---------------------------------------------------------------------------
# Synthetic PPC instruction encoders for offline self-tests
# ---------------------------------------------------------------------------

def enc_d(op: int, rd: int, ra: int, simm: int) -> int:
    return ((op & 0x3F) << 26) | ((rd & 0x1F) << 21) | ((ra & 0x1F) << 16) | (simm & 0xFFFF)


def enc_x(op: int, rd: int, ra: int, rb: int, xo: int, rc: int = 0) -> int:
    return ((op & 0x3F) << 26) | ((rd & 0x1F) << 21) | ((ra & 0x1F) << 16) | ((rb & 0x1F) << 11) | ((xo & 0x3FF) << 1) | (rc & 1)


def enc_a(op: int, rd: int, ra: int, rb: int, rc_reg: int, xo5: int, rc: int = 0) -> int:
    return ((op & 0x3F) << 26) | ((rd & 0x1F) << 21) | ((ra & 0x1F) << 16) | ((rb & 0x1F) << 11) | ((rc_reg & 0x1F) << 6) | ((xo5 & 0x1F) << 1) | (rc & 1)


def enc_b(offset: int, aa: int = 0, lk: int = 0) -> int:
    return (18 << 26) | (offset & 0x03FFFFFC) | ((aa & 1) << 1) | (lk & 1)


def enc_bc(bo: int, bi: int, bd: int, aa: int = 0, lk: int = 0) -> int:
    return (16 << 26) | ((bo & 0x1F) << 21) | ((bi & 0x1F) << 16) | (bd & 0xFFFC) | ((aa & 1) << 1) | (lk & 1)


def enc_psq(op: int, fr: int, ra: int, w: int, gqr_i: int, d12: int) -> int:
    return ((op & 0x3F) << 26) | ((fr & 0x1F) << 21) | ((ra & 0x1F) << 16) | ((w & 1) << 15) | ((gqr_i & 7) << 12) | (d12 & 0xFFF)


def run_mock_self_test() -> dict[str, Any]:
    """Run offline self-test with synthetic PPC integer, FP, PS, branch, and call code."""
    base_pc = 0x80010000
    helper_pc = 0x80010040

    # Function 1: integer loop + FP + Paired-Singles + bl helper + blr
    fn1_words = [
        enc_d(14, 3, 0, 0),                    # 0x00: addi r3, 0, 0
        enc_d(14, 4, 0, 10),                   # 0x04: addi r4, 0, 10
        enc_x(31, 4, 9, 0, 467),               # 0x08: mtctr r4 (spr=9)
        enc_d(14, 3, 3, 1),                    # 0x0C: loop: addi r3, r3, 1
        enc_bc(16, 0, -4),                     # 0x10: bdnz loop (-4)
        enc_d(48, 1, 5, 0),                    # 0x14: lfs f1, 0(r5)
        enc_a(59, 1, 1, 2, 0, 21),             # 0x18: fadds f1, f1, f2
        enc_psq(56, 3, 5, 0, 2, 8),            # 0x1C: psq_l f3, 8(r5), 0, 2
        enc_a(4, 3, 3, 1, 0, 21),              # 0x20: ps_add f3, f3, f1
        enc_psq(60, 3, 5, 0, 2, 16),           # 0x24: psq_st f3, 16(r5), 0, 2
        enc_b(helper_pc - (base_pc + 0x28), 0, 1),  # 0x28: bl helper_pc
        enc_x(19, 20, 0, 0, 16),               # 0x2C: blr
    ]
    # Pad up to helper_pc (0x40 - 0x30 = 4 words of nop)
    pad_words = [enc_d(24, 0, 0, 0)] * 4
    # Function 2: leaf helper
    fn2_words = [
        enc_d(14, 3, 3, 42),                   # addi r3, r3, 42
        enc_x(19, 20, 0, 0, 16),               # blr
    ]

    all_words = fn1_words + pad_words + fn2_words
    text_bytes = struct.pack(f">{len(all_words)}I", *all_words)
    cfgs, summary = analyze_text_slice(base_pc, text_bytes, [base_pc, helper_pc])

    assert len(cfgs) == 2, f"Expected 2 functions, got {len(cfgs)}"
    cfg1, cfg2 = cfgs[0], cfgs[1]
    assert cfg1.unknown_count == 0, f"Unexpected unknown insns in fn1: {cfg1.unknown_count}"
    assert (base_pc + 0x0C) in cfg1.internal_labels, "Missing loop label"
    assert helper_pc in cfg1.direct_callees, "Missing direct callee"
    assert cfg1.ps_used is True, "Expected ps_used=True"
    assert 3 in cfg1.gpr_written and 5 in cfg1.gpr_read, "Missing GPR read/write tracking"
    assert 1 in cfg1.fpr_used and 3 in cfg1.fpr_used, "Missing FPR tracking"
    assert cfg2.is_fully_supported, "Helper function should be fully supported"
    assert summary["insn_coverage_pct"] == 100.0

    return {
        "status": "PASS",
        "summary": summary,
        "functions": [c.to_summary_dict() for c in cfgs],
    }


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Gekko PowerPC 750CL ISA Decoder & CFG Function Analyzer (Wave 11 / VjV15)"
    )
    parser.add_argument("--mock-self-test", action="store_true", help="Run offline synthetic self-test")
    parser.add_argument("--symbols", type=Path, help="Path to vj_text_symbols.json")
    parser.add_argument("--text-bin", type=Path, help="Optional raw .text binary slice for offline analysis")
    parser.add_argument("--text-base", type=lambda s: int(s, 0), default=0x80003100, help="Virtual base address of .text")
    parser.add_argument("--json-out", type=Path, help="Optional output JSON report path")
    args = parser.parse_args(argv)

    if args.mock_self_test:
        result = run_mock_self_test()
        print(json.dumps(result, indent=2))
        return 0

    if args.symbols and args.text_bin:
        entries = load_text_symbols(args.symbols)
        text_bytes = args.text_bin.read_bytes()
        cfgs, summary = analyze_text_slice(args.text_base, text_bytes, entries)
        report = {"summary": summary, "sample_functions": [c.to_summary_dict() for c in cfgs[:20]]}
        if args.json_out:
            args.json_out.parent.mkdir(parents=True, exist_ok=True)
            args.json_out.write_text(json.dumps(report, indent=2), encoding="utf-8")
        print(json.dumps(summary, indent=2))
        return 0

    parser.print_help()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

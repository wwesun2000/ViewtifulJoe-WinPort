#!/usr/bin/env python3
"""AOT vs PpcInterpreter Bit-Exact Lockstep Equivalence Verifier (Wave 11 / VjV15).

Provides bit-exact machine state comparison, ULP/NaN/signed-zero FP verification,
MSVC /std:c++20 /W4 lockstep C++20 harness generation, verified allowlist export,
and JSON/Markdown reporting. Pure Python 3.11+ standard library.
"""

from __future__ import annotations

import argparse
import json
import struct
import tempfile
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Sequence


def _parse_hex_or_int(val: int | str) -> int:
    if isinstance(val, int):
        return val
    s = val.strip()
    return int(s, 16) if s.lower().startswith("0x") else int(s, 10)


def f32_bits(val: float) -> int:
    return struct.unpack(">I", struct.pack(">f", val))[0]


def f64_bits(val: float) -> int:
    return struct.unpack(">Q", struct.pack(">d", val))[0]


def _is_nan_f32(bits: int) -> bool:
    return ((bits & 0x7F800000) == 0x7F800000) and ((bits & 0x007FFFFF) != 0)


def _is_nan_f64(bits: int) -> bool:
    return ((bits & 0x7FF0000000000000) == 0x7FF0000000000000) and ((bits & 0x000FFFFFFFFFFFFF) != 0)


def _ulp_distance_f32(a_bits: int, b_bits: int) -> int:
    a_bits &= 0xFFFFFFFF
    b_bits &= 0xFFFFFFFF
    if (a_bits & 0x7FFFFFFF) == 0:
        a_bits = 0
    if (b_bits & 0x7FFFFFFF) == 0:
        b_bits = 0
    oa = (0x80000000 - a_bits) if (a_bits & 0x80000000) else (a_bits + 0x80000000)
    ob = (0x80000000 - b_bits) if (b_bits & 0x80000000) else (b_bits + 0x80000000)
    return abs(oa - ob)


def _ulp_distance_f64(a_bits: int, b_bits: int) -> int:
    a_bits &= 0xFFFFFFFFFFFFFFFF
    b_bits &= 0xFFFFFFFFFFFFFFFF
    if (a_bits & 0x7FFFFFFFFFFFFFFF) == 0:
        a_bits = 0
    if (b_bits & 0x7FFFFFFFFFFFFFFF) == 0:
        b_bits = 0
    oa = (0x8000000000000000 - a_bits) if (a_bits & 0x8000000000000000) else (a_bits + 0x8000000000000000)
    ob = (0x8000000000000000 - b_bits) if (b_bits & 0x8000000000000000) else (b_bits + 0x8000000000000000)
    return abs(oa - ob)


@dataclass(slots=True)
class PpcMachineSnapshot:
    """Bit-exact snapshot of Gekko PPC CPU registers and MEM1 checksum."""

    r: list[int] = field(default_factory=lambda: [0] * 32)
    f: list[int] = field(default_factory=lambda: [0] * 32)
    ps0: list[int] = field(default_factory=lambda: [0] * 32)
    ps1: list[int] = field(default_factory=lambda: [0] * 32)
    cr: list[int] = field(default_factory=lambda: [0] * 8)
    lr: int = 0
    ctr: int = 0
    xer: int = 0
    gqr: list[int] = field(default_factory=lambda: [0] * 8)
    pc: int = 0
    mem_crc32: int = 0

    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> "PpcMachineSnapshot":
        return cls(
            r=[_parse_hex_or_int(x) & 0xFFFFFFFF for x in data.get("r", [0] * 32)],
            f=[_parse_hex_or_int(x) & 0xFFFFFFFFFFFFFFFF for x in data.get("f", [0] * 32)],
            ps0=[_parse_hex_or_int(x) & 0xFFFFFFFF for x in data.get("ps0", [0] * 32)],
            ps1=[_parse_hex_or_int(x) & 0xFFFFFFFF for x in data.get("ps1", [0] * 32)],
            cr=[_parse_hex_or_int(x) & 0xF for x in data.get("cr", [0] * 8)],
            lr=_parse_hex_or_int(data.get("lr", 0)) & 0xFFFFFFFF,
            ctr=_parse_hex_or_int(data.get("ctr", 0)) & 0xFFFFFFFF,
            xer=_parse_hex_or_int(data.get("xer", 0)) & 0xFFFFFFFF,
            gqr=[_parse_hex_or_int(x) & 0xFFFFFFFF for x in data.get("gqr", [0] * 8)],
            pc=_parse_hex_or_int(data.get("pc", 0)) & 0xFFFFFFFF,
            mem_crc32=_parse_hex_or_int(data.get("mem_crc32", 0)) & 0xFFFFFFFF,
        )

    def to_dict(self) -> dict[str, Any]:
        return {
            "r": [f"0x{v & 0xFFFFFFFF:08X}" for v in self.r],
            "f": [f"0x{v & 0xFFFFFFFFFFFFFFFF:016X}" for v in self.f],
            "ps0": [f"0x{v & 0xFFFFFFFF:08X}" for v in self.ps0],
            "ps1": [f"0x{v & 0xFFFFFFFF:08X}" for v in self.ps1],
            "cr": [v & 0xF for v in self.cr],
            "lr": f"0x{self.lr & 0xFFFFFFFF:08X}",
            "ctr": f"0x{self.ctr & 0xFFFFFFFF:08X}",
            "xer": f"0x{self.xer & 0xFFFFFFFF:08X}",
            "gqr": [f"0x{v & 0xFFFFFFFF:08X}" for v in self.gqr],
            "pc": f"0x{self.pc & 0xFFFFFFFF:08X}",
            "mem_crc32": f"0x{self.mem_crc32 & 0xFFFFFFFF:08X}",
        }


@dataclass(frozen=True, slots=True)
class LockstepMismatch:
    field: str
    expected: str
    actual: str
    ulp_delta: int | None = None

    def to_dict(self) -> dict[str, Any]:
        out: dict[str, Any] = {
            "field": self.field,
            "expected": self.expected,
            "actual": self.actual,
        }
        if self.ulp_delta is not None:
            out["ulp_delta"] = self.ulp_delta
        return out


@dataclass(slots=True)
class LockstepDiff:
    matched: bool
    mismatches: list[LockstepMismatch] = field(default_factory=list)
    fp_ulp_tolerance: int = 0

    def to_dict(self) -> dict[str, Any]:
        return {
            "matched": self.matched,
            "fp_ulp_tolerance": self.fp_ulp_tolerance,
            "mismatch_count": len(self.mismatches),
            "mismatches": [m.to_dict() for m in self.mismatches],
        }


def compare_snapshots(
    expected: PpcMachineSnapshot,
    actual: PpcMachineSnapshot,
    fp_ulp_tolerance: int = 0,
) -> LockstepDiff:
    """Compare two PPC machine snapshots with 0-bit integer/MEM1 strictness and configurable FP ULP tolerance."""
    mismatches: list[LockstepMismatch] = []

    for i in range(32):
        e_r = expected.r[i] & 0xFFFFFFFF
        a_r = actual.r[i] & 0xFFFFFFFF
        if e_r != a_r:
            mismatches.append(LockstepMismatch(f"r[{i}]", f"0x{e_r:08X}", f"0x{a_r:08X}"))

    for i in range(8):
        e_cr = expected.cr[i] & 0xF
        a_cr = actual.cr[i] & 0xF
        if e_cr != a_cr:
            mismatches.append(LockstepMismatch(f"cr[{i}]", f"0x{e_cr:X}", f"0x{a_cr:X}"))

    for name in ("lr", "ctr", "xer", "pc", "mem_crc32"):
        ev = getattr(expected, name) & 0xFFFFFFFF
        av = getattr(actual, name) & 0xFFFFFFFF
        if ev != av:
            mismatches.append(LockstepMismatch(name, f"0x{ev:08X}", f"0x{av:08X}"))

    for i in range(8):
        eg = expected.gqr[i] & 0xFFFFFFFF
        ag = actual.gqr[i] & 0xFFFFFFFF
        if eg != ag:
            mismatches.append(LockstepMismatch(f"gqr[{i}]", f"0x{eg:08X}", f"0x{ag:08X}"))

    for i in range(32):
        ef = expected.f[i] & 0xFFFFFFFFFFFFFFFF
        af = actual.f[i] & 0xFFFFFFFFFFFFFFFF
        if ef == af:
            continue
        if _is_nan_f64(ef) and _is_nan_f64(af):
            continue
        if _is_nan_f64(ef) != _is_nan_f64(af):
            mismatches.append(LockstepMismatch(f"f[{i}]", f"0x{ef:016X}", f"0x{af:016X}"))
            continue
        ulp = _ulp_distance_f64(ef, af)
        if ulp > fp_ulp_tolerance:
            mismatches.append(LockstepMismatch(f"f[{i}]", f"0x{ef:016X}", f"0x{af:016X}", ulp_delta=ulp))

    for arr_name in ("ps0", "ps1"):
        e_arr = getattr(expected, arr_name)
        a_arr = getattr(actual, arr_name)
        for i in range(32):
            ev = e_arr[i] & 0xFFFFFFFF
            av = a_arr[i] & 0xFFFFFFFF
            if ev == av:
                continue
            if _is_nan_f32(ev) and _is_nan_f32(av):
                continue
            if _is_nan_f32(ev) != _is_nan_f32(av):
                mismatches.append(LockstepMismatch(f"{arr_name}[{i}]", f"0x{ev:08X}", f"0x{av:08X}"))
                continue
            ulp = _ulp_distance_f32(ev, av)
            if ulp > fp_ulp_tolerance:
                mismatches.append(LockstepMismatch(f"{arr_name}[{i}]", f"0x{ev:08X}", f"0x{av:08X}", ulp_delta=ulp))

    return LockstepDiff(
        matched=(len(mismatches) == 0),
        mismatches=mismatches,
        fp_ulp_tolerance=fp_ulp_tolerance,
    )


def generate_lockstep_harness_cpp(
    func_entries: Sequence[int],
    seed: int = 0x564A3135,
    cases_per_func: int = 16,
) -> str:
    """Generate a standalone MSVC /std:c++20 /W4 lockstep equivalence test harness."""
    if cases_per_func < 1 or not func_entries:
        raise ValueError("Supply at least one function and one case")
    sorted_entries = sorted({pc & 0xFFFFFFFF for pc in func_entries})
    entry_list = ", ".join(f"0x{pc:08X}u" for pc in sorted_entries)

    return f'''#include "vj_v15_aot_dispatch_runtime.hpp"
#include "vj_iso_reader.hpp"

#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

void vj_register_generated_aot_functions_v3(vj::runtime::VjAotDispatchRuntime& rt);

namespace {{

struct SplitMix64 {{
    uint64_t state = 0x{seed & 0xFFFFFFFFFFFFFFFF:016X}ull;
    uint64_t next() noexcept {{
        uint64_t z = (state += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30u)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27u)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31u);
    }}
}};

uint32_t compute_mem_crc32(const uint8_t* data, size_t len) noexcept {{
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0u; i < len; ++i) {{
        crc ^= static_cast<uint32_t>(data[i]);
        for (uint32_t b = 0u; b < 8u; ++b) {{
            const uint32_t mask = static_cast<uint32_t>(0u - (crc & 1u));
            crc = (crc >> 1u) ^ (0xEDB88320u & mask);
        }}
    }}
    return ~crc;
}}

void populate_case_state(vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem, SplitMix64& rng, uint32_t case_idx) {{
    ctx.reset(0u, 0x817F0000u, 0x80300000u, 0x80310000u);
    for (uint32_t i = 3u; i <= 12u; ++i) {{
        if (case_idx == 0u) {{
            ctx.r[i] = 0u;
        }} else if (case_idx == 1u) {{
            ctx.r[i] = 0xFFFFFFFFu;
        }} else {{
            ctx.r[i] = static_cast<uint32_t>(rng.next());
        }}
    }}
    for (uint32_t i = 0u; i < 8u; ++i) {{
        const float v0 = static_cast<float>(static_cast<int32_t>(rng.next() & 0xFFu) - 128) * 0.25f;
        const float v1 = static_cast<float>(static_cast<int32_t>(rng.next() & 0xFFu) - 128) * 0.25f;
        ctx.ps0[i] = v0;
        ctx.ps1[i] = v1;
        ctx.f[i] = static_cast<double>(v0);
    }}
    uint8_t* ram = mem.raw_ram();
    for (uint32_t off = 0x017E0000u; off < 0x017F0100u; off += 4u) {{
        const uint32_t v = static_cast<uint32_t>(rng.next());
        vj::runtime::aot::stw(mem, ram, vj::runtime::kGcRamBase + off, v);
    }}
}}

bool snapshots_equal(const vj::runtime::PPCContext& a, uint32_t crc_a, const vj::runtime::PPCContext& b, uint32_t crc_b) noexcept {{
    if (a.insn_count != b.insn_count || a.tb_ticks != b.tb_ticks || a.fpscr != b.fpscr ||
        crc_a != crc_b || a.lr != b.lr || a.ctr != b.ctr || a.xer != b.xer || a.pc != b.pc) {{
        return false;
    }}
    for (uint32_t i = 0u; i < 32u; ++i) {{
        if (a.r[i] != b.r[i]) return false;
        if (std::bit_cast<uint64_t>(a.f[i]) != std::bit_cast<uint64_t>(b.f[i])) {{
            if (!(std::isnan(a.f[i]) && std::isnan(b.f[i]))) return false;
        }}
        if (std::bit_cast<uint32_t>(a.ps0[i]) != std::bit_cast<uint32_t>(b.ps0[i])) {{
            if (!(std::isnan(a.ps0[i]) && std::isnan(b.ps0[i]))) return false;
        }}
        if (std::bit_cast<uint32_t>(a.ps1[i]) != std::bit_cast<uint32_t>(b.ps1[i])) {{
            if (!(std::isnan(a.ps1[i]) && std::isnan(b.ps1[i]))) return false;
        }}
    }}
    for (uint32_t i = 0u; i < 8u; ++i) {{
        if (a.cr[i] != b.cr[i] || a.gqr[i] != b.gqr[i]) return false;
    }}
    return true;
}}

std::string hex_u32(uint32_t v) {{
    std::ostringstream oss;
    oss << "0x" << std::uppercase << std::hex << std::setw(8) << std::setfill('0') << v;
    return oss.str();
}}

}} // namespace

int main(int argc, char** argv) {{
    const std::string out_allowlist = (argc > 1) ? std::string(argv[1]) : std::string("build/aot_verified_allowlist.json");
    const std::string out_report    = (argc > 2) ? std::string(argv[2]) : std::string("build/v15_lockstep_runtime_report.json");

    vj::runtime::VjAotDispatchRuntime rt;
    vj_register_generated_aot_functions_v3(rt);

    const std::vector<uint32_t> entries = {{ {entry_list} }};
    constexpr uint32_t kCasesPerFunc = {int(cases_per_func)}u;
    constexpr uint32_t kReturnSentinel = 0x80003000u;

    SplitMix64 rng;
    std::vector<uint32_t> allowlist;
    std::vector<uint32_t> denylist;
    double total_interp_us = 0.0;
    double total_aot_us = 0.0;

    vj::runtime::IsoStreamReader image;
    vj::runtime::Memory initial;
    vj::runtime::DolLoadInfo dol;
    std::string error;
    if (argc < 4 || !image.open(argv[3], error) || !image.load_main_dol_into_memory(initial, dol, error)) {{
        std::cerr << "Pass output allowlist, output report and input ISO: " << error << "\\n";
        return 2;
    }}
    vj::runtime::PpcInterpreter interp(false), native(true);
    auto stop_at_return = [](vj::runtime::PPCContext& ctx, vj::runtime::Memory&) {{
        ctx.frame_yield_requested = true;
        return true;
    }};
    interp.register_hook(kReturnSentinel, stop_at_return);
    native.register_hook(kReturnSentinel, stop_at_return);
    for (const uint32_t entry_pc : entries) {{
        bool func_ok = (rt.lookup(entry_pc) != nullptr);
        for (uint32_t c = 0u; c < kCasesPerFunc && func_ok; ++c) {{
            vj::runtime::Memory mem_interp = initial;
            vj::runtime::Memory mem_aot;
            vj::runtime::PPCContext ctx_interp{{}};
            populate_case_state(ctx_interp, mem_interp, rng, c);
            ctx_interp.lr = kReturnSentinel;
            ctx_interp.pc = entry_pc;

            vj::runtime::PPCContext ctx_aot = ctx_interp;
            std::memcpy(mem_aot.raw_ram(), mem_interp.raw_ram(), vj::runtime::kGcRamSize);

            const auto t0 = std::chrono::steady_clock::now();
            const auto reference = interp.run_budget(ctx_interp, mem_interp, 100000u);
            const auto t1 = std::chrono::steady_clock::now();
            const auto before = native.aot_calls();
            const auto compiled = native.run_budget(ctx_aot, mem_aot, 100000u);
            const bool aot_ran = native.aot_calls() != before
                && reference.status == vj::runtime::StepStatus::FrameYield
                && compiled.status == reference.status && compiled.executed == reference.executed
                && ctx_aot.pc == kReturnSentinel;
            const auto t2 = std::chrono::steady_clock::now();

            total_interp_us += std::chrono::duration<double, std::micro>(t1 - t0).count();
            total_aot_us += std::chrono::duration<double, std::micro>(t2 - t1).count();

            const uint32_t crc_i = compute_mem_crc32(mem_interp.raw_ram() + 0x017E0000u, 0x10100u);
            const uint32_t crc_a = compute_mem_crc32(mem_aot.raw_ram() + 0x017E0000u, 0x10100u);
            if (!aot_ran || std::memcmp(mem_interp.raw_ram(), mem_aot.raw_ram(), vj::runtime::kGcRamSize)
                || std::memcmp(mem_interp.raw_aram(), mem_aot.raw_aram(), vj::runtime::kGcAramSize)
                || !snapshots_equal(ctx_interp, crc_i, ctx_aot, crc_a)) {{
                func_ok = false;
            }}
        }}
        if (func_ok) allowlist.push_back(entry_pc);
        else denylist.push_back(entry_pc);
    }}

    const double speedup_x = (total_aot_us > 0.0) ? (total_interp_us / total_aot_us) : 1.0;

    std::ofstream al(out_allowlist);
    al << "{{\\n  \\"schema_version\\": 1,\\n  \\"verified_entries\\": [";
    for (size_t i = 0u; i < allowlist.size(); ++i) {{
        if (i > 0u) al << ", ";
        al << "\\"" << hex_u32(allowlist[i]) << "\\"";
    }}
    al << "],\\n  \\"denylist_pcs\\": [";
    for (size_t i = 0u; i < denylist.size(); ++i) {{
        if (i > 0u) al << ", ";
        al << "\\"" << hex_u32(denylist[i]) << "\\"";
    }}
    al << "]\\n}}\\n";

    std::ofstream rp(out_report);
    rp << "{{\\n  \\"total_functions\\": " << entries.size()
       << ",\\n  \\"passed_functions\\": " << allowlist.size()
       << ",\\n  \\"failed_functions\\": " << denylist.size()
       << ",\\n  \\"speedup_x\\": " << std::fixed << std::setprecision(2) << speedup_x
       << "\\n}}\\n";

    std::cout << "[LOCKSTEP] passed=" << allowlist.size() << "/" << entries.size()
              << " speedup_x=" << speedup_x << "\\n";
    return denylist.empty() ? 0 : 1;
}}
'''


def build_lockstep_reports(
    func_results: Sequence[dict[str, Any]],
    out_dir: Path | str,
    speedup_x: float = 1.0,
) -> dict[str, Any]:
    """Write v15_lockstep_report.json, v15_lockstep_report.md, and aot_verified_allowlist.json."""
    out_path = Path(out_dir)
    out_path.mkdir(parents=True, exist_ok=True)

    verified: list[str] = []
    denylist: list[str] = []
    for item in func_results:
        pc_str = f"0x{_parse_hex_or_int(item['entry_pc']):08X}"
        if item.get("passed", False):
            verified.append(pc_str)
        else:
            denylist.append(pc_str)

    total = len(func_results)
    pass_rate = round((len(verified) * 100.0 / total), 2) if total else 100.0
    report = {
        "schema_version": 1,
        "total_functions": total,
        "passed_functions": len(verified),
        "failed_functions": len(denylist),
        "pass_rate_pct": pass_rate,
        "speedup_x": round(float(speedup_x), 2),
        "verified_entries": verified,
        "denylist_pcs": denylist,
        "details": list(func_results),
    }

    (out_path / "v15_lockstep_report.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    (out_path / "aot_verified_allowlist.json").write_text(
        json.dumps(
            {
                "schema_version": 1,
                "verified_entries": verified,
                "denylist_pcs": denylist,
            },
            indent=2,
        ),
        encoding="utf-8",
    )

    md_lines = [
        "# Wave 11 (VjV15) AOT vs PpcInterpreter Lockstep Equivalence Report",
        "",
        f"- Total Functions Tested: **{total}**",
        f"- Verified Allowlist: **{len(verified)}** ({pass_rate}%)",
        f"- Denylist (Auto-Fallback to Interpreter): **{len(denylist)}**",
        f"- Measured Speedup: **{report['speedup_x']}x**",
        "",
        "| Entry PC | Status | Cases | Mismatches |",
        "| :--- | :--- | ---: | ---: |",
    ]
    for item in func_results:
        pc_str = f"0x{_parse_hex_or_int(item['entry_pc']):08X}"
        status = "PASS" if item.get("passed", False) else "FAIL (DENYLIST)"
        cases = item.get("cases", 0)
        mm = item.get("mismatch_count", 0)
        md_lines.append(f"| `{pc_str}` | {status} | {cases} | {mm} |")

    (out_path / "v15_lockstep_report.md").write_text("\n".join(md_lines) + "\n", encoding="utf-8")
    return report


def run_mock_self_test() -> dict[str, Any]:
    """Offline self-test covering pass, 1-bit GPR/CR/MEM diffs, NaN/ULP, denylist, and C++ harness."""
    base = PpcMachineSnapshot(
        r=[i * 3 for i in range(32)],
        f=[f64_bits(float(i) * 0.5) for i in range(32)],
        ps0=[f32_bits(float(i) * 0.25) for i in range(32)],
        ps1=[f32_bits(float(-i) * 0.25) for i in range(32)],
        cr=[2, 4, 8, 2, 0, 0, 0, 0],
        lr=0x80004000,
        ctr=5,
        xer=0x20000000,
        gqr=[0] * 8,
        pc=0x80004000,
        mem_crc32=0x12345678,
    )

    same = PpcMachineSnapshot.from_dict(base.to_dict())
    assert compare_snapshots(base, same, fp_ulp_tolerance=0).matched

    bad = PpcMachineSnapshot.from_dict(base.to_dict())
    bad.r[3] ^= 1
    bad.cr[0] ^= 1
    bad.mem_crc32 ^= 1
    diff_bad = compare_snapshots(base, bad, fp_ulp_tolerance=0)
    assert not diff_bad.matched
    assert {m.field for m in diff_bad.mismatches} == {"r[3]", "cr[0]", "mem_crc32"}

    fp_a = PpcMachineSnapshot.from_dict(base.to_dict())
    fp_b = PpcMachineSnapshot.from_dict(base.to_dict())
    fp_a.f[1] = 0x7FF8000000000001
    fp_b.f[1] = 0x7FF80000000000FF
    fp_a.ps0[2] = f32_bits(1.0)
    fp_b.ps0[2] = f32_bits(1.0) + 1
    assert not compare_snapshots(fp_a, fp_b, fp_ulp_tolerance=0).matched
    assert compare_snapshots(fp_a, fp_b, fp_ulp_tolerance=1).matched

    cpp_src = generate_lockstep_harness_cpp([0x80010000, 0x80010040], seed=12345, cases_per_func=8)
    assert "vj_register_generated_aot_functions" in cpp_src
    assert "<windows.h>" not in cpp_src
    assert "TODO" not in cpp_src

    with tempfile.TemporaryDirectory() as td:
        rep = build_lockstep_reports(
            [
                {"entry_pc": 0x80010000, "passed": True, "cases": 8, "mismatch_count": 0},
                {"entry_pc": 0x80010040, "passed": False, "cases": 8, "mismatch_count": 3},
            ],
            out_dir=td,
            speedup_x=6.4,
        )
        assert rep["verified_entries"] == ["0x80010000"]
        assert rep["denylist_pcs"] == ["0x80010040"]
        assert (Path(td) / "v15_lockstep_report.json").is_file()
        assert (Path(td) / "v15_lockstep_report.md").is_file()
        assert (Path(td) / "aot_verified_allowlist.json").is_file()

    return {"status": "PASS", "report": rep}


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="AOT vs PpcInterpreter Bit-Exact Lockstep Equivalence Verifier (Wave 11 / VjV15)"
    )
    parser.add_argument("--mock-self-test", action="store_true", help="Run offline self-test")
    parser.add_argument("--generate-harness", type=Path, help="Output path for C++20 lockstep harness")
    parser.add_argument("--entries", nargs="*", help="Hex function entry PCs for harness generation")
    parser.add_argument("--seed", type=lambda s: int(s, 0), default=0x564A3135)
    parser.add_argument("--cases", type=int, default=16)
    args = parser.parse_args(argv)

    if args.mock_self_test:
        print(json.dumps(run_mock_self_test(), indent=2))
        return 0

    if args.generate_harness:
        pcs = [_parse_hex_or_int(x) for x in (args.entries or ["0x80010000"])]
        args.generate_harness.parent.mkdir(parents=True, exist_ok=True)
        args.generate_harness.write_text(
            generate_lockstep_harness_cpp(pcs, seed=args.seed, cases_per_func=args.cases),
            encoding="utf-8",
        )
        print(f"Generated lockstep harness: {args.generate_harness}")
        return 0

    parser.print_help()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

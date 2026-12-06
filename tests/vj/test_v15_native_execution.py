"""Execute synthetic emitted code through the same interpreter used by vj_port."""

import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import vj_v15_ppc_isa_decoder as dec
import vj_v15_ppc_to_cpp20_emitter as emitter


class NativeExecution(unittest.TestCase):
    def test_guarded_dispatch(self):
        base = 0x80010000
        programs = {
            base: [dec.enc_d(14, 3, 3, 1), dec.enc_bc(16, 0, -4), dec.enc_x(19, 20, 0, 0, 16)],
            base + 0x40: [dec.enc_b(0x40, 0, 1)],
            base + 0x80: [dec.enc_x(19, 12, 0, 0, 16, 1)],
            base + 0x100: [dec.enc_d(36, 5, 6, 0), dec.enc_d(14, 3, 0, 7)],
            base + 0x200: [
                dec.enc_psq(56, 2, 6, 0, 0, 0),
                dec.enc_x(4, 2, 2, 2, 592),  # alias both sources in ps_merge10
                dec.enc_psq(60, 2, 6, 0, 0, 8),
            ],
            base + 0x240: [(20 << 26) | (3 << 21) | (4 << 16) | (8 << 11)
                           | (28 << 6) | (3 << 1) | 1],
            base + 0x180: [dec.enc_x(31, 3, 3, 4, 512 + 10, 1)],
        }
        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp)
            emitter.emit_sharded_project(
                [dec.analyze_function(pc, words) for pc, words in programs.items()], work, 1
            )
            init = "\n".join(f"mem.write_u32({pc + i * 4}u, {w}u);"
                             for pc, words in programs.items() for i, w in enumerate(words))
            harness = r'''
#include "vj_ppc_runtime.hpp"
#include <cassert>
using namespace vj::runtime;
int main() {
    Memory mem;
    PpcInterpreter interp;
    PPCContext ctx{};
    constexpr uint32_t base = 0x80010000;
    INIT
    ctx.pc = base; ctx.lr = 3; ctx.ctr = 4;
    auto result = interp.run_budget(ctx, mem, 5);
    assert(result.executed == 5 && ctx.pc == base + 4 && ctx.r[3] == 3);
    assert(ctx.tb_ticks == 20 && ctx.insn_count == 5 && interp.aot_calls() > 0);
    result = interp.run_budget(ctx, mem, 8);
    assert(result.status == StepStatus::HaltedReturnToZero && result.executed == 4);
    ctx.pc = base + 0x40;
    interp.run_budget(ctx, mem, 2);
    assert(ctx.pc == base + 0x84 && ctx.lr == base + 0x84); // untaken bclrl
    ctx.pc = base + 0x80; ctx.cr[0] = 8; ctx.lr = base + 3;
    interp.run_budget(ctx, mem, 1);
    assert(ctx.pc == base && ctx.lr == base + 0x84); // old LR, aligned
    bool hit = false;
    interp.register_hook(base + 4, [&](PPCContext& c, Memory&) {
        hit = true; c.frame_yield_requested = true; c.pc = c.lr; return true;
    });
    result = interp.run_budget(ctx, mem, 10);
    assert(hit && result.executed == 2 && result.status == StepStatus::FrameYield);
    ctx.pc = base + 0x100; ctx.r[5] = 0x3860002a; ctx.r[6] = ctx.pc + 4;
    interp.run_budget(ctx, mem, 2);
    assert(ctx.r[3] == 42 && mem.read_u32(ctx.r[6]) == 0x3860002a);
    ctx.pc = base + 0x180; ctx.xer = 0; ctx.r[3] = 0x7fffffff; ctx.r[4] = 1;
    interp.run_budget(ctx, mem, 1);
    assert(ctx.r[3] == 0x80000000 && ctx.xer == 0xc0000000 && ctx.cr[0] == 9);
    ctx.pc = base + 0x180; ctx.r[3] = 0xffffffff;
    interp.run_budget(ctx, mem, 1);
    assert(ctx.r[3] == 0 && ctx.xer == 0xa0000000 && ctx.cr[0] == 3);
    ctx.pc = base + 0x200; ctx.r[6] = base + 0x800;
    mem.write_f32(ctx.r[6], -3.5f); mem.write_f32(ctx.r[6] + 4, 8.25f);
    interp.run_budget(ctx, mem, 3);
    assert(mem.read_u32(ctx.r[6] + 8) == std::bit_cast<uint32_t>(8.25f));
    assert(mem.read_u32(ctx.r[6] + 12) == std::bit_cast<uint32_t>(-3.5f));
    ctx.pc = base + 0x240; ctx.r[3] = 0x12345678; ctx.r[4] = 0xaaaaaaaa;
    interp.run_budget(ctx, mem, 1);
    assert(ctx.r[4] == 0x3aaaaaa2 && ctx.cr[0] == 5);
    std::stop_source source;
    source.request_stop(); ctx.pc = base;
    result = interp.run_budget(ctx, mem, 100, source.get_token());
    assert(result.status == StepStatus::Stopped && !result.executed && ctx.pc == base);
}
'''
            (work / "main.cpp").write_text(harness.replace("INIT", init), encoding="utf-8")
            runtime = ROOT / "src/runtime"
            sources = [*work.glob("*.cpp"), runtime / "vj_ppc_runtime.cpp",
                       runtime / "vj_v15_aot_dispatch_runtime.cpp"]
            if os.name == "nt":
                vswhere = Path(os.environ["ProgramFiles(x86)"]) / "Microsoft Visual Studio/Installer/vswhere.exe"
                if not vswhere.is_file():
                    self.skipTest("MSVC unavailable")
                install = subprocess.check_output([str(vswhere), "-latest", "-products", "*", "-requires",
                    "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-property", "installationPath"],
                    text=True).strip()
                if not install:
                    self.skipTest("MSVC x64 tools unavailable")
                vcvars = Path(install) / "VC/Auxiliary/Build/vcvars64.bat"
                args = ["/std:c++20", "/EHsc", "/O2", "/W4", "/WX", "/DVJ_HAS_LOCAL_AOT=1",
                        f"/I{runtime}", "/Fe:check.exe", *map(str, sources)]
                (work / "compile.rsp").write_text(subprocess.list2cmdline(args), encoding="utf-8")
                (work / "compile.bat").write_text(f'@call "{vcvars}" >nul && cl @compile.rsp\n')
                subprocess.run(["cmd", "/c", "compile.bat"], cwd=work, check=True)
            else:
                if not shutil.which("c++"):
                    self.skipTest("C++20 compiler unavailable")
                subprocess.run(["c++", "-std=c++20", "-O2", "-DVJ_HAS_LOCAL_AOT=1", "-I", str(runtime),
                                *sources, "-o", "check.exe"], cwd=work, check=True)
            subprocess.run([str(work / "check.exe")], cwd=work,
                           env={**os.environ, "VJ_DISABLE_AOT": "0"}, check=True, timeout=30)

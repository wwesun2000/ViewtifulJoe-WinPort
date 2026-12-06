#!/usr/bin/env python3
"""Unit tests for tools/vj_v15_ppc_to_cpp20_emitter.py (Wave 11 / work0080)."""

from __future__ import annotations

import hashlib
import json
import sys
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
TOOLS_DIR = REPO_ROOT / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import vj_v15_ppc_isa_decoder as dec  # noqa: E402
import vj_v15_ppc_to_cpp20_emitter as em  # noqa: E402


class TestVjV15PpcToCpp20Emitter(unittest.TestCase):
    def test_01_rejects_src_output_directory(self) -> None:
        with self.assertRaises(ValueError):
            em.validate_output_dir(Path("src/generated_aot"))
        with self.assertRaises(ValueError):
            em.validate_output_dir(Path("include/aot"))
        with self.assertRaises(ValueError):
            em.validate_output_dir(Path("assets/aot"))

    def test_02_accepts_build_generated_aot(self) -> None:
        p = em.validate_output_dir(Path("build/generated_aot"))
        self.assertEqual(p, Path("build/generated_aot"))

    def test_03_function_signature_and_ram_cache(self) -> None:
        cfg = dec.analyze_function(0x80010000, [dec.enc_d(14, 3, 3, 1), dec.enc_x(19, 20, 0, 0, 16)])
        ef = em.emit_function_cpp(cfg)
        self.assertIn("bool aot_fn_80010000(vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem, vj::runtime::VjAotDispatchRuntime& rt)", ef.cpp_source)
        self.assertIn("uint8_t* const ram = mem.execution_ram();", ef.cpp_source)
        self.assertEqual(ef.fallback_count, 0)

    def test_04_neg_avoids_msvc_c4146(self) -> None:
        cfg = dec.analyze_function(0x80010000, [dec.enc_x(31, 3, 4, 0, 104), dec.enc_x(19, 20, 0, 0, 16)])
        ef = em.emit_function_cpp(cfg)
        self.assertIn("0u - ctx.r[4]", ef.cpp_source)
        self.assertNotIn("-ctx.r[4]", ef.cpp_source)

    def test_05_bo_ctr_branch_and_internal_label(self) -> None:
        words = [
            dec.enc_d(14, 3, 3, 1),      # 0x00: loop body
            dec.enc_bc(16, 0, -4),       # 0x04: bdnz 0x00
            dec.enc_x(19, 20, 0, 0, 16), # 0x08: blr
        ]
        cfg = dec.analyze_function(0x80010100, words)
        ef = em.emit_function_cpp(cfg)
        self.assertIn("case 0x80010100u:", ef.cpp_source)
        self.assertIn("vj::runtime::aot::test_bo(ctx, 16u, 0u)", ef.cpp_source)
        self.assertIn("? (0x80010100u) : 0x80010108u", ef.cpp_source)

    def test_06_direct_and_indirect_calls(self) -> None:
        words = [
            dec.enc_b(0x40, 0, 1),            # bl 0x80010240
            dec.enc_x(19, 20, 0, 0, 528, 1),  # bctrl
            dec.enc_x(19, 20, 0, 0, 16),      # blr
        ]
        cfg = dec.analyze_function(0x80010200, words)
        ef = em.emit_function_cpp(cfg)
        self.assertIn("ctx.pc = 0x80010240u;", ef.cpp_source)
        self.assertIn("ctx.lr = 0x80010204u;", ef.cpp_source)
        self.assertIn("ctx.pc = ctx.ctr & ~3u;", ef.cpp_source)

    def test_07_paired_singles_emission(self) -> None:
        words = [
            dec.enc_psq(56, 1, 3, 0, 2, 8),
            dec.enc_a(4, 2, 1, 1, 3, 14),  # ps_madds0
            dec.enc_x(4, 4, 1, 2, 560),    # ps_merge01
            dec.enc_psq(60, 4, 3, 1, 2, 16),
            dec.enc_x(19, 20, 0, 0, 16),
        ]
        cfg = dec.analyze_function(0x80010300, words)
        ef = em.emit_function_cpp(cfg)
        self.assertIn("vj::runtime::aot::psq_load(ctx, mem, ram, ea, 0u, 2u, 1u);", ef.cpp_source)
        self.assertIn("vj::runtime::aot::psq_store(ctx, mem, ram, ea, 1u, 2u, 4u);", ef.cpp_source)
        self.assertIn("ctx.ps0[2] = p0; ctx.ps1[2] = p1;", ef.cpp_source)

    def test_08_unknown_instruction_emits_safe_fallback(self) -> None:
        cfg = dec.analyze_function(0x80010400, [0x00000000, dec.enc_x(19, 20, 0, 0, 16)])
        ef = em.emit_function_cpp(cfg)
        self.assertEqual(ef.fallback_count, 1)
        self.assertIn("case 0x80010400u:\n        return false;", ef.cpp_source)
        self.assertIn(0x80010404, ef.block_entries)

    def test_09_rotate_and_mask_helpers(self) -> None:
        raw = (21 << 26) | (3 << 21) | (4 << 16) | (4 << 11) | (0 << 6) | (27 << 1) | 1
        cfg = dec.analyze_function(0x80010500, [raw, dec.enc_x(19, 20, 0, 0, 16)])
        ef = em.emit_function_cpp(cfg)
        self.assertIn("vj::runtime::aot::rotl32(ctx.r[3], 4u)", ef.cpp_source)
        self.assertIn("vj::runtime::aot::ppc_mask(0u, 27u)", ef.cpp_source)
        self.assertIn("vj::runtime::aot::set_cr0(ctx, ctx.r[4]);", ef.cpp_source)

    def test_10_basic_block_counter_batching(self) -> None:
        words = [dec.enc_d(14, 3, 3, 1)] * 5 + [dec.enc_x(19, 20, 0, 0, 16)]
        cfg = dec.analyze_function(0x80010600, words)
        ef = em.emit_function_cpp(cfg)
        self.assertIn("retired.add(6u,", ef.cpp_source)
        self.assertIn("BlockRetirement retired(ctx, rt);", ef.cpp_source)

    def test_memory_operations_share_block_validation(self) -> None:
        words = [dec.enc_d(op, 3, 4, 8) for op in (32, 14, 36, 32)]
        cfg = dec.analyze_function(0x80010600, words)
        code = em.emit_function_cpp(cfg).cpp_source
        self.assertEqual(code.count("rt.enter_block("), 1)
        self.assertIn("retired.add(4u,", code)
        self.assertIn("retired.resume_store(0x80010608u, 2u, 2u,", code)

    def test_adjacent_float_pairs_guard_the_entire_range(self) -> None:
        words = [dec.enc_psq(56, 1, 3, 0, 2, -8), dec.enc_psq(56, 2, 3, 0, 2, 0),
                 dec.enc_psq(56, 3, 3, 1, 2, 12), dec.enc_x(19, 20, 0, 0, 16)]
        code = em.emit_function_cpp(dec.analyze_function(0x80010680, words)).cpp_source
        self.assertIn("kGcRamSize - 24u", code)
        self.assertIn("(ctx.gqr[2] & 0x40000u) == 0u", code)
        self.assertEqual(code.count("load_mem1_float_pair("), 3)
        self.assertEqual(code.count("aot::psq_load("), 3)

    def test_11_sharded_project_balance_and_manifest(self) -> None:
        cfgs = [
            dec.analyze_function(0x80010000 + i * 0x20, [dec.enc_d(14, 3, 3, i), dec.enc_x(19, 20, 0, 0, 16)])
            for i in range(8)
        ]
        with tempfile.TemporaryDirectory() as td:
            out_dir = Path(td) / "build_aot"
            manifest = em.emit_sharded_project(cfgs, out_dir=out_dir, shard_count=4)
            self.assertEqual(manifest["total_functions"], 8)
            self.assertEqual(manifest["shard_count"], 4)
            counts = [s["function_count"] for s in manifest["shards"]]
            self.assertEqual(counts, [2, 2, 2, 2])
            self.assertTrue((out_dir / "aot_registry.cpp").is_file())
            loaded = json.loads((out_dir / "aot_manifest.json").read_text(encoding="utf-8"))
            for shard in loaded["shards"]:
                self.assertEqual(shard["sha256"], hashlib.sha256((out_dir / shard["file"]).read_bytes()).hexdigest())

    def test_12_mock_self_test_passes(self) -> None:
        res = em.run_mock_self_test()
        self.assertEqual(res["status"], "PASS")
        self.assertEqual(res["manifest"]["total_functions"], 2)


if __name__ == "__main__":
    unittest.main()

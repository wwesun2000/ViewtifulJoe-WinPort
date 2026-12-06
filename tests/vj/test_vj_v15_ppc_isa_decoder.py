#!/usr/bin/env python3
"""Unit tests for tools/vj_v15_ppc_isa_decoder.py (Wave 11 / work0079)."""

from __future__ import annotations

import json
import struct
import sys
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
TOOLS_DIR = REPO_ROOT / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import vj_v15_ppc_isa_decoder as dec  # noqa: E402


class TestVjV15PpcIsaDecoder(unittest.TestCase):
    def test_01_sign_extend_edge_cases(self) -> None:
        self.assertEqual(dec.sign_extend(0x7FFF, 16), 32767)
        self.assertEqual(dec.sign_extend(0x8000, 16), -32768)
        self.assertEqual(dec.sign_extend(0xFFFF, 16), -1)
        self.assertEqual(dec.sign_extend(0x800, 12), -2048)
        self.assertEqual(dec.sign_extend(0x7FF, 12), 2047)

    def test_02_integer_immediates(self) -> None:
        ins = dec.decode_insn(0x80003100, dec.enc_d(14, 3, 1, -16))
        self.assertEqual(ins.mnemonic, "addi")
        self.assertEqual((ins.rd, ins.ra, ins.simm), (3, 1, -16))

        ins2 = dec.decode_insn(0x80003104, dec.enc_d(15, 4, 0, 0x8020))
        self.assertEqual(ins2.mnemonic, "addis")
        self.assertEqual(ins2.simm, -32736)

        ins3 = dec.decode_insn(0x80003108, dec.enc_d(28, 5, 6, 0x00FF))
        self.assertEqual(ins3.mnemonic, "andi.")
        self.assertTrue(ins3.rc)
        self.assertEqual(ins3.uimm, 0x00FF)

    def test_03_rotate_and_mask(self) -> None:
        # rlwinm r4, r3, 2, 0, 29 (sh=2, mb=0, me=29, rc=1)
        raw = (21 << 26) | (3 << 21) | (4 << 16) | (2 << 11) | (0 << 6) | (29 << 1) | 1
        ins = dec.decode_insn(0x80003100, raw)
        self.assertEqual(ins.mnemonic, "rlwinm")
        self.assertEqual((ins.rs, ins.ra, ins.sh, ins.mb, ins.me, ins.rc), (3, 4, 2, 0, 29, True))

        raw_imi = (20 << 26) | (7 << 21) | (8 << 16) | (16 << 11) | (0 << 6) | (15 << 1)
        ins_imi = dec.decode_insn(0x80003104, raw_imi)
        self.assertEqual(ins_imi.mnemonic, "rlwimi")
        self.assertEqual((ins_imi.rs, ins_imi.ra, ins_imi.sh, ins_imi.mb, ins_imi.me), (7, 8, 16, 0, 15))

    def test_04_op31_alu_and_logic(self) -> None:
        ins_add = dec.decode_insn(0x80003100, dec.enc_x(31, 3, 4, 5, 266, 1))
        self.assertEqual(ins_add.mnemonic, "add")
        self.assertTrue(ins_add.rc)
        self.assertFalse(ins_add.oe)

        ins_addo = dec.decode_insn(0x80003104, dec.enc_x(31, 3, 4, 5, 266 | 512, 0))
        self.assertEqual(ins_addo.mnemonic, "add")
        self.assertTrue(ins_addo.oe)

        ins_divwu = dec.decode_insn(0x80003108, dec.enc_x(31, 6, 7, 8, 459, 0))
        self.assertEqual(ins_divwu.mnemonic, "divwu")

        ins_cntlzw = dec.decode_insn(0x8000310C, dec.enc_x(31, 3, 4, 0, 26, 0))
        self.assertEqual(ins_cntlzw.mnemonic, "cntlzw")
        self.assertEqual((ins_cntlzw.rs, ins_cntlzw.ra), (3, 4))

    def test_05_memory_loads_and_stores(self) -> None:
        for op, expected in ((32, "lwz"), (33, "lwzu"), (36, "stw"), (37, "stwu"), (40, "lhz"), (42, "lha"), (46, "lmw"), (47, "stmw")):
            ins = dec.decode_insn(0x80003200, dec.enc_d(op, 5, 1, 16))
            self.assertEqual(ins.mnemonic, expected)
            self.assertEqual(ins.simm, 16)

        for xo, expected in ((23, "lwzx"), (151, "stwx"), (534, "lwbrx"), (662, "stwbrx")):
            ins = dec.decode_insn(0x80003204, dec.enc_x(31, 5, 6, 7, xo))
            self.assertEqual(ins.mnemonic, expected)

    def test_06_branches_and_targets(self) -> None:
        pc = 0x80004000
        ins_bl = dec.decode_insn(pc, dec.enc_b(0x100, aa=0, lk=1))
        self.assertEqual(ins_bl.mnemonic, "bl")
        self.assertEqual(ins_bl.target, 0x80004100)
        self.assertTrue(ins_bl.is_call)
        self.assertFalse(ins_bl.is_terminator)

        ins_b_back = dec.decode_insn(pc, dec.enc_b(-0x20, aa=0, lk=0))
        self.assertEqual(ins_b_back.mnemonic, "b")
        self.assertEqual(ins_b_back.target, 0x80003FE0)
        self.assertTrue(ins_b_back.is_terminator)

        ins_bc = dec.decode_insn(pc, dec.enc_bc(12, 2, -0x10, aa=0, lk=0))
        self.assertEqual(ins_bc.mnemonic, "bc")
        self.assertEqual(ins_bc.target, 0x80003FF0)
        self.assertEqual((ins_bc.bo, ins_bc.bi), (12, 2))

    def test_07_branch_lr_ctr_and_cr_ops(self) -> None:
        blr = dec.decode_insn(0x80004000, dec.enc_x(19, 20, 0, 0, 16))
        self.assertEqual(blr.mnemonic, "bclr")
        self.assertTrue(blr.is_return)
        self.assertTrue(blr.is_terminator)

        bctrl = dec.decode_insn(0x80004004, dec.enc_x(19, 20, 0, 0, 528, rc=1))
        self.assertEqual(bctrl.mnemonic, "bcctrl")
        self.assertTrue(bctrl.is_call)
        self.assertTrue(bctrl.is_indirect)

        crxor = dec.decode_insn(0x80004008, dec.enc_x(19, 6, 6, 6, 193))
        self.assertEqual(crxor.mnemonic, "crxor")

    def test_08_spr_and_cache_ops(self) -> None:
        # mflr r0 => mfspr r0, 8 (spr=8 => lo=8, hi=0)
        mflr = dec.decode_insn(0x80004000, dec.enc_x(31, 0, 8, 0, 339))
        self.assertEqual(mflr.mnemonic, "mfspr")
        self.assertEqual(mflr.spr, 8)

        # mtgqr r3, GQR2 (spr=914 = 0b11100_10010 => hi=28, lo=18)
        mtgqr = dec.decode_insn(0x80004004, dec.enc_x(31, 3, 18, 28, 467))
        self.assertEqual(mtgqr.mnemonic, "mtspr")
        self.assertEqual(mtgqr.spr, 914)

        dcbz = dec.decode_insn(0x80004008, dec.enc_x(31, 0, 3, 4, 1014))
        self.assertEqual(dcbz.mnemonic, "dcbz")

    def test_09_fp_single_and_double(self) -> None:
        fmadds = dec.decode_insn(0x80005000, dec.enc_a(59, 1, 2, 3, 4, 29))
        self.assertEqual(fmadds.mnemonic, "fmadds")
        self.assertEqual((fmadds.rd, fmadds.ra, fmadds.rb, fmadds.rc_reg), (1, 2, 3, 4))

        fsel = dec.decode_insn(0x80005004, dec.enc_a(63, 5, 6, 7, 8, 23))
        self.assertEqual(fsel.mnemonic, "fsel")

        fcmpu = dec.decode_insn(0x80005008, dec.enc_x(63, 12, 1, 2, 0))
        self.assertEqual(fcmpu.mnemonic, "fcmpu")
        self.assertEqual(fcmpu.crfd, 3)

        fctiwz = dec.decode_insn(0x8000500C, dec.enc_x(63, 1, 0, 2, 15))
        self.assertEqual(fctiwz.mnemonic, "fctiwz")

    def test_10_paired_singles_quantized_wi_fields(self) -> None:
        # psq_l f4, -16(r3), W=1, I=5
        ins = dec.decode_insn(0x80006000, dec.enc_psq(56, 4, 3, 1, 5, -16))
        self.assertEqual(ins.mnemonic, "psq_l")
        self.assertEqual((ins.rd, ins.ra, ins.w, ins.gqr_i, ins.simm), (4, 3, 1, 5, -16))

        # psq_stx f6, r3, r4, W=1, I=3 (op=4, xo6=7)
        raw_stx = (4 << 26) | (6 << 21) | (3 << 16) | (4 << 11) | (1 << 10) | (3 << 7) | (7 << 1)
        ins_stx = dec.decode_insn(0x80006004, raw_stx)
        self.assertEqual(ins_stx.mnemonic, "psq_stx")
        self.assertEqual((ins_stx.rs, ins_stx.ra, ins_stx.rb, ins_stx.w, ins_stx.gqr_i), (6, 3, 4, 1, 3))

    def test_11_paired_singles_alu_and_merge(self) -> None:
        ps_madds0 = dec.decode_insn(0x80006100, dec.enc_a(4, 1, 2, 3, 4, 14))
        self.assertEqual(ps_madds0.mnemonic, "ps_madds0")

        ps_merge01 = dec.decode_insn(0x80006104, dec.enc_x(4, 5, 6, 7, 560))
        self.assertEqual(ps_merge01.mnemonic, "ps_merge01")

        ps_cmpu0 = dec.decode_insn(0x80006108, dec.enc_x(4, 8, 1, 2, 0))
        self.assertEqual(ps_cmpu0.mnemonic, "ps_cmpu0")
        self.assertEqual(ps_cmpu0.crfd, 2)

    def test_12_unknown_opcode_safe_fallback(self) -> None:
        ins = dec.decode_insn(0x80007000, 0x00000000)
        self.assertEqual(ins.mnemonic, "unknown")
        self.assertFalse(ins.supported)
        self.assertEqual(ins.raw, 0x00000000)

    def test_13_cfg_labels_blocks_and_symbols_json(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            sym_path = Path(td) / "vj_text_symbols.json"
            sym_path.write_text(
                json.dumps({"entries": ["0x80010000", {"pc": "0x80010010"}, 0x80010020]}),
                encoding="utf-8",
            )
            entries = dec.load_text_symbols(sym_path)
            self.assertEqual(entries, [0x80010000, 0x80010010, 0x80010020])

        # CFG with forward branch
        words = [
            dec.enc_d(11, 0, 3, 0),            # 0x00: cmpwi r3, 0
            dec.enc_bc(12, 2, 8),              # 0x04: beq +8 (0x0C)
            dec.enc_d(14, 3, 3, 1),            # 0x08: addi r3, r3, 1
            dec.enc_x(19, 20, 0, 0, 16),       # 0x0C: blr
        ]
        cfg = dec.analyze_function(0x80010000, words)
        self.assertIn(0x8001000C, cfg.internal_labels)
        self.assertEqual(len(cfg.blocks), 3)
        self.assertEqual(cfg.unknown_count, 0)

    def test_14_mock_self_test_passes(self) -> None:
        res = dec.run_mock_self_test()
        self.assertEqual(res["status"], "PASS")
        self.assertEqual(res["summary"]["insn_coverage_pct"], 100.0)
        self.assertEqual(res["summary"]["pure_native_ratio_pct"], 100.0)


if __name__ == "__main__":
    unittest.main()

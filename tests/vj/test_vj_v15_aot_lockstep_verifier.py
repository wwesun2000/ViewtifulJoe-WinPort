#!/usr/bin/env python3
"""Unit tests for tools/vj_v15_aot_lockstep_verifier.py (Wave 11 / work0082)."""

from __future__ import annotations

import json
import sys
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
TOOLS_DIR = REPO_ROOT / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import vj_v15_aot_lockstep_verifier as lv  # noqa: E402


class TestVjV15AotLockstepVerifier(unittest.TestCase):
    def _make_base(self) -> lv.PpcMachineSnapshot:
        return lv.PpcMachineSnapshot(
            r=[i for i in range(32)],
            f=[lv.f64_bits(float(i)) for i in range(32)],
            ps0=[lv.f32_bits(float(i) * 0.5) for i in range(32)],
            ps1=[lv.f32_bits(float(-i) * 0.5) for i in range(32)],
            cr=[2] * 8,
            lr=0x80010004,
            ctr=10,
            xer=0,
            gqr=[0] * 8,
            pc=0x80010004,
            mem_crc32=0xAABBCCDD,
        )

    def test_01_identical_snapshots_match(self) -> None:
        a = self._make_base()
        b = lv.PpcMachineSnapshot.from_dict(a.to_dict())
        diff = lv.compare_snapshots(a, b, fp_ulp_tolerance=0)
        self.assertTrue(diff.matched)
        self.assertEqual(diff.mismatches, [])

    def test_02_single_bit_gpr_mismatch(self) -> None:
        a = self._make_base()
        b = lv.PpcMachineSnapshot.from_dict(a.to_dict())
        b.r[12] ^= 1
        diff = lv.compare_snapshots(a, b)
        self.assertFalse(diff.matched)
        self.assertEqual(len(diff.mismatches), 1)
        self.assertEqual(diff.mismatches[0].field, "r[12]")

    def test_03_single_bit_cr_and_spr_mismatch(self) -> None:
        a = self._make_base()
        b = lv.PpcMachineSnapshot.from_dict(a.to_dict())
        b.cr[3] = 4
        b.lr += 4
        b.ctr += 1
        b.xer = 0x20000000
        b.pc += 4
        diff = lv.compare_snapshots(a, b)
        self.assertEqual({m.field for m in diff.mismatches}, {"cr[3]", "lr", "ctr", "xer", "pc"})

    def test_04_mem_crc32_mismatch(self) -> None:
        a = self._make_base()
        b = lv.PpcMachineSnapshot.from_dict(a.to_dict())
        b.mem_crc32 ^= 0x80000000
        diff = lv.compare_snapshots(a, b)
        self.assertFalse(diff.matched)
        self.assertEqual(diff.mismatches[0].field, "mem_crc32")

    def test_05_signed_zero_canonicalization(self) -> None:
        a = self._make_base()
        b = lv.PpcMachineSnapshot.from_dict(a.to_dict())
        a.ps0[0] = 0x00000000
        b.ps0[0] = 0x80000000
        a.f[0] = 0x0000000000000000
        b.f[0] = 0x8000000000000000
        self.assertTrue(lv.compare_snapshots(a, b, fp_ulp_tolerance=0).matched)

    def test_06_nan_canonicalization(self) -> None:
        a = self._make_base()
        b = lv.PpcMachineSnapshot.from_dict(a.to_dict())
        a.f[5] = 0x7FF8000000000001
        b.f[5] = 0xFFF8000000000042
        a.ps1[2] = 0x7FC00001
        b.ps1[2] = 0xFFC000FF
        self.assertTrue(lv.compare_snapshots(a, b, fp_ulp_tolerance=0).matched)

    def test_07_nan_vs_finite_fails(self) -> None:
        a = self._make_base()
        b = lv.PpcMachineSnapshot.from_dict(a.to_dict())
        b.f[5] = 0x7FF8000000000001
        diff = lv.compare_snapshots(a, b, fp_ulp_tolerance=100)
        self.assertFalse(diff.matched)
        self.assertEqual(diff.mismatches[0].field, "f[5]")

    def test_08_ulp_tolerance_boundary(self) -> None:
        a = self._make_base()
        b = lv.PpcMachineSnapshot.from_dict(a.to_dict())
        a.ps0[4] = lv.f32_bits(2.0)
        b.ps0[4] = lv.f32_bits(2.0) + 2
        self.assertFalse(lv.compare_snapshots(a, b, fp_ulp_tolerance=1).matched)
        self.assertTrue(lv.compare_snapshots(a, b, fp_ulp_tolerance=2).matched)

    def test_09_gqr_mismatch_detected(self) -> None:
        a = self._make_base()
        b = lv.PpcMachineSnapshot.from_dict(a.to_dict())
        b.gqr[2] = 0x04070407
        diff = lv.compare_snapshots(a, b)
        self.assertFalse(diff.matched)
        self.assertEqual(diff.mismatches[0].field, "gqr[2]")

    def test_10_generate_lockstep_harness_cpp_hygiene(self) -> None:
        src = lv.generate_lockstep_harness_cpp([0x80010000, 0x80010100], seed=42, cases_per_func=12)
        self.assertIn("0x80010000u, 0x80010100u", src)
        self.assertIn("kCasesPerFunc = 12u", src)
        self.assertNotIn("<windows.h>", src)
        self.assertNotIn("TODO", src)
        self.assertNotIn("fopen", src)

    def test_11_report_and_allowlist_export(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            rep = lv.build_lockstep_reports(
                [
                    {"entry_pc": "0x80010000", "passed": True, "cases": 16, "mismatch_count": 0},
                    {"entry_pc": "0x80010200", "passed": False, "cases": 16, "mismatch_count": 2},
                ],
                out_dir=td,
                speedup_x=8.25,
            )
            self.assertEqual(rep["pass_rate_pct"], 50.0)
            al = json.loads((Path(td) / "aot_verified_allowlist.json").read_text(encoding="utf-8"))
            self.assertEqual(al["verified_entries"], ["0x80010000"])
            self.assertEqual(al["denylist_pcs"], ["0x80010200"])
            md = (Path(td) / "v15_lockstep_report.md").read_text(encoding="utf-8")
            self.assertIn("0x80010200", md)

    def test_12_mock_self_test_passes(self) -> None:
        res = lv.run_mock_self_test()
        self.assertEqual(res["status"], "PASS")


if __name__ == "__main__":
    unittest.main()

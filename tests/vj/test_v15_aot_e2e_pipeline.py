#!/usr/bin/env python3
"""End-to-End Offline Test Suite for Wave 11 (VjV15) AOT Static Recompiler Pipeline (work0086).

Pure Python 3.11+ standard library unittest. Gracefully handles standalone
execution as well as full Wave 11 integrated repository verification.
"""

from __future__ import annotations

import json
import re
import struct
import sys
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
TOOLS_DIR = REPO_ROOT / "tools"
if TOOLS_DIR.is_dir() and str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

try:
    import vj_v15_ppc_isa_decoder as dec
except ImportError:
    dec = None  # type: ignore[assignment]

try:
    import vj_v15_ppc_to_cpp20_emitter as em
except ImportError:
    em = None  # type: ignore[assignment]

try:
    import vj_v15_aot_lockstep_verifier as lv
except ImportError:
    lv = None  # type: ignore[assignment]

try:
    import vj_v15_aot_build_pipeline as pipe
except ImportError:
    pipe = None  # type: ignore[assignment]

DRIVE_LETTER_RE = re.compile(r"(?<![A-Za-z0-9_])[A-Za-z]:\\")
FORBIDDEN_MARKERS = ("TODO", "FIXME", "<windows.h>")


def _parse_pc(val: object) -> int | None:
    if isinstance(val, int):
        return val
    if isinstance(val, str):
        s = val.strip()
        try:
            return int(s, 16) if s.lower().startswith("0x") else int(s, 10)
        except ValueError:
            return None
    return None


class TestVjV15AotE2EPipeline(unittest.TestCase):
    def test_01_re_data_symbols_and_sdk_matches_if_present(self) -> None:
        sym_path = REPO_ROOT / "re_data" / "vj_text_symbols.json"
        if sym_path.is_file():
            data = json.loads(sym_path.read_text(encoding="utf-8"))
            items = data.get("entries", data.get("symbols", data if isinstance(data, list) else []))
            self.assertGreater(len(items), 0, "vj_text_symbols.json should not be empty")
            for item in items:
                raw = item.get("entry_pc", item.get("pc", item.get("addr", item.get("address")))) if isinstance(item, dict) else item
                pc = _parse_pc(raw)
                self.assertIsNotNone(pc)
                assert pc is not None
                self.assertEqual(pc & 3, 0, f"Unaligned symbol PC: 0x{pc:08X}")
                self.assertTrue(0x80003100 <= pc < 0x80200000, f"Out-of-range symbol PC: 0x{pc:08X}")

        sdk_path = REPO_ROOT / "re_data" / "vj_sdk_matches.json"
        if sdk_path.is_file():
            data = json.loads(sdk_path.read_text(encoding="utf-8"))
            self.assertIsInstance(data, (dict, list))

    def test_02_gitignore_blocks_build_directory_if_present(self) -> None:
        gi = REPO_ROOT / ".gitignore"
        if gi.is_file():
            lines = [ln.strip() for ln in gi.read_text(encoding="utf-8").splitlines() if ln.strip() and not ln.strip().startswith("#")]
            blocks_build = any(ln in ("build", "build/", "/build", "/build/", "build/*") for ln in lines)
            self.assertTrue(blocks_build, ".gitignore must ignore build/ so build/generated_aot/ is never tracked")

    def test_03_architecture_doc_exists_and_is_hygienic(self) -> None:
        doc_path = REPO_ROOT / "docs" / "V15_AOT_STATIC_RECOMPILER_ARCHITECTURE.md"
        self.assertTrue(doc_path.is_file(), "Architecture guide must exist")
        txt = doc_path.read_text(encoding="utf-8")
        self.assertIn("```mermaid", txt)
        self.assertIn("flowchart LR", txt)
        self.assertIn("build/generated_aot/", txt)
        self.assertIsNone(DRIVE_LETTER_RE.search(txt), "Doc must not contain hardcoded local drive letters")
        for marker in ("TODO", "FIXME"):
            self.assertNotIn(marker, txt)

    def test_04_end_to_end_synthetic_dol_decode_emit_lockstep_and_hygiene(self) -> None:
        if dec is None or em is None:
            self.skipTest("Decoder/Emitter modules not installed in standalone mode")

        base_pc = 0x80010000
        helper_pc = 0x80010040
        fn1 = [
            dec.enc_d(14, 3, 0, 0),                    # addi r3, 0, 0
            dec.enc_d(14, 4, 0, 6),                    # addi r4, 0, 6
            dec.enc_x(31, 4, 9, 0, 467),               # mtctr r4
            dec.enc_d(14, 3, 3, 2),                    # loop: addi r3, r3, 2
            dec.enc_bc(16, 0, -4),                     # bdnz loop
            dec.enc_d(11, 0, 3, 12),                   # cmpwi r3, 12
            dec.enc_bc(12, 2, 8),                      # beq +8
            dec.enc_d(14, 3, 3, 1),                    # addi r3, r3, 1
            dec.enc_psq(56, 1, 5, 0, 0, 0),            # psq_l f1, 0(r5), 0, 0
            dec.enc_a(4, 2, 1, 1, 0, 21),              # ps_add f2, f1, f1
            dec.enc_psq(60, 2, 5, 0, 0, 8),            # psq_st f2, 8(r5), 0, 0
            dec.enc_b(helper_pc - (base_pc + 0x2C), 0, 1),  # bl helper_pc
            dec.enc_x(19, 20, 0, 0, 16),               # blr
        ]
        pad = [dec.enc_d(24, 0, 0, 0)] * 3
        fn2 = [
            dec.enc_d(14, 3, 3, 5),                    # addi r3, r3, 5
            dec.enc_x(19, 20, 0, 0, 16),               # blr
        ]
        all_words = fn1 + pad + fn2
        text_bytes = struct.pack(f">{len(all_words)}I", *all_words)

        # 1. Decode & CFG
        cfgs, summary = dec.analyze_text_slice(base_pc, text_bytes, [base_pc, helper_pc])
        self.assertEqual(summary["function_count"], 2)
        self.assertEqual(summary["insn_coverage_pct"], 100.0)
        self.assertTrue(cfgs[0].ps_used)
        self.assertIn(helper_pc, cfgs[0].direct_callees)

        # 2. Sharded C++20 Emission + Hygiene Audit
        with tempfile.TemporaryDirectory() as td:
            out_dir = Path(td) / "build" / "generated_aot"
            manifest = em.emit_sharded_project(cfgs, out_dir=out_dir, shard_count=2)
            self.assertEqual(manifest["total_functions"], 2)
            self.assertEqual(manifest["total_fallbacks"], 0)

            for cpp_file in list(out_dir.glob("*.cpp")):
                content = cpp_file.read_text(encoding="utf-8")
                for marker in FORBIDDEN_MARKERS:
                    self.assertNotIn(marker, content, f"Forbidden marker {marker} in {cpp_file.name}")
                self.assertIsNone(DRIVE_LETTER_RE.search(content), f"Drive letter path found in {cpp_file.name}")

            # 3. Lockstep Report Schema Verification (if verifier available)
            if lv is not None:
                rep = lv.build_lockstep_reports(
                    [
                        {"entry_pc": base_pc, "passed": True, "cases": 16, "mismatch_count": 0},
                        {"entry_pc": helper_pc, "passed": True, "cases": 16, "mismatch_count": 0},
                    ],
                    out_dir=out_dir,
                    speedup_x=7.5,
                )
                self.assertEqual(rep["pass_rate_pct"], 100.0)
                self.assertEqual(rep["denylist_pcs"], [])
                allowlist = json.loads((out_dir / "aot_verified_allowlist.json").read_text(encoding="utf-8"))
                self.assertEqual(len(allowlist["verified_entries"]), 2)

            # 4. Pipeline Synthetic ISO Integration (if pipeline available)
            if pipe is not None:
                iso_res = pipe.run_mock_self_test()
                self.assertEqual(iso_res["status"], "PASS")


if __name__ == "__main__":
    unittest.main()

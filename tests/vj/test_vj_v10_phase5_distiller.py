#!/usr/bin/env python3
from __future__ import annotations

import json
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
if str(ROOT / "tools") not in sys.path:
    sys.path.insert(0, str(ROOT / "tools"))

import vj_v10_phase5_distiller as dist


class TestVjV10Phase5Distiller(unittest.TestCase):
    def test_distills_all_required_counter_examples_and_workflow_lessons(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            dec = root / "DECISIONS.md"
            dec.write_text(
                "- DEC-004: Zero-motion UI\n- DEC-042: Dual-backend parity\n",
                encoding="utf-8",
            )
            ci = root / "ci_summary.json"
            ci.write_text(json.dumps({"summary": {"passed_count": 311, "failed_count": 0}}), encoding="utf-8")
            gate = root / "v9_release_gate_report.md"
            gate.write_text("# V9 Gate Report\n", encoding="utf-8")

            sy_out = root / "siyuan.md"
            sk_out = root / "skill.md"
            res = dist.vj_v10_distill_phase5(
                decisions_path=dec,
                ci_paths=[ci],
                gate_paths=[gate],
                siyuan_out=sy_out,
                skill_out=sk_out,
            )
            self.assertTrue(res["zero_local_drive_paths"])
            sy_text = sy_out.read_text(encoding="utf-8")
            sk_text = sk_out.read_text(encoding="utf-8")
            for tok in ("GXInit", "CMODE0", "ZMODE", "OSReceiveMessage", "GX_TG_SRTG", "VjV3FilmGrainClassifier", "311 passed"):
                self.assertIn(tok, sy_text)
            for tok in ("_staging_workXXXX", "vj_all.lib", "00_SHARED_REFS", "non_black_ratio"):
                self.assertIn(tok, sk_text)

    def test_redacts_local_windows_drive_paths(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            dec = root / "DECISIONS.md"
            dec.write_text("- DEC-099: Imported from D:\\secret\\local\\iso_dir\n", encoding="utf-8")  # ngc-audit: allow-drive-path
            sy_out = root / "siyuan.md"
            sk_out = root / "skill.md"
            dist.vj_v10_distill_phase5(
                decisions_path=dec,
                ci_paths=[],
                gate_paths=[],
                siyuan_out=sy_out,
                skill_out=sk_out,
            )
            sy_text = sy_out.read_text(encoding="utf-8")
            self.assertFalse(dist.vj_v10_has_local_drive_path(sy_text))
            self.assertIn("<REDACTED_LOCAL_PATH>", sy_text)

    def test_cli_mock_self_test(self) -> None:
        self.assertEqual(dist.main(["--mock-self-test"]), 0)


if __name__ == "__main__":
    unittest.main()

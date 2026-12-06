#!/usr/bin/env python3
"""Unit tests for tools/vj_v9_release_gate_auditor.py."""
from __future__ import annotations

import json
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

import vj_v9_release_gate_auditor as aud


class TestVjV9ReleaseGateAuditor(unittest.TestCase):
    def test_mock_self_test_and_cli(self) -> None:
        res = aud.vj_v9_run_mock_self_test()
        self.assertTrue(res["mock_self_test_passed"])
        self.assertTrue(res["nested_ci_parsed"])
        self.assertTrue(res["mock_locked"])
        self.assertEqual(aud.main(["--mock-self-test"]), 0)

    def test_nested_ci_failure_and_report_output(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            d = Path(tmp)
            ci_p = d / "ci.json"
            tpl_p = d / "tpl.json"
            man_p = d / "MANIFEST.md"
            vk_p = d / "vk.json"
            d3d_p = d / "d3d.json"
            rep_md = d / "out_report.md"

            ci_p.write_text(json.dumps({"summary": {"passed_count": 305, "failed_count": 1}}), encoding="utf-8")
            tpl_p.write_text(json.dumps({"iso_path": ""}), encoding="utf-8")
            man_p.write_text("# Manifest\n", encoding="utf-8")
            live = {"source": "live_mcp_stdio", "pillars": {k: {"passed": True, "source": "live_mcp_stdio"} for k, _ in aud.VJV9_SIX_PILLARS}}
            vk_p.write_text(json.dumps(live), encoding="utf-8")
            d3d_p.write_text(json.dumps(live), encoding="utf-8")

            rc = aud.main([
                "--ci-summary", str(ci_p),
                "--settings-template", str(tpl_p),
                "--showcase-manifest", str(man_p),
                "--vk-evidence", str(vk_p),
                "--d3d11-evidence", str(d3d_p),
                "--report-md", str(rep_md),
            ])
            self.assertEqual(rc, 1)
            self.assertTrue(rep_md.is_file())
            self.assertIn("LOCKED (BLOCKED)", rep_md.read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()

#!/usr/bin/env python3
"""Unit tests for tools/vj_v8_release_readiness_pack.py."""
from __future__ import annotations

import json
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

import vj_v8_release_readiness_pack as pack


class TestVjV8ReleaseReadinessPack(unittest.TestCase):
    def test_mock_self_test_passes(self) -> None:
        res = pack.vj_v8_run_mock_self_test()
        self.assertTrue(res["mock_self_test_passed"])
        self.assertTrue(res["live_unlocked_verified"])
        self.assertTrue(res["mock_strictly_locked"])

    def test_non_empty_iso_path_blocks_release(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            d = Path(tmp)
            ci_p = d / "ci.json"
            tpl_p = d / "tpl.json"
            ev_p = d / "ev.json"
            ci_p.write_text(json.dumps({"passed": True, "failed_count": 0}), encoding="utf-8")
            tpl_p.write_text(json.dumps({"iso_path": "dirty.iso"}), encoding="utf-8")
            ev_p.write_text(
                json.dumps({
                    "source": "live_mcp_stdio",
                    "pillars": {k: {"passed": True, "source": "live_mcp_stdio"} for k, _ in pack.VJV8_REQUIRED_PILLARS},
                }),
                encoding="utf-8",
            )
            rep = pack.vj_v8_audit_release_readiness(
                ci_summary_path=ci_p,
                settings_template_path=tpl_p,
                six_pillar_evidence_path=ev_p,
            )
            self.assertFalse(rep.settings_template_rule1_ok)
            self.assertFalse(rep.phase5_and_git_release_unlocked)

    def test_cli_draft_generation_and_mock_flag(self) -> None:
        self.assertEqual(pack.main(["--mock-self-test"]), 0)
        with tempfile.TemporaryDirectory() as tmp:
            d = Path(tmp)
            draft = d / "rc_draft.md"
            rc = pack.main([
                "--ci-summary", str(d / "missing_ci.json"),
                "--settings-template", str(d / "missing_tpl.json"),
                "--evidence", str(d / "missing_ev.json"),
                "--draft-md", str(draft),
            ])
            self.assertEqual(rc, 1)
            self.assertTrue(draft.is_file())
            self.assertIn("LOCKED (BLOCKED)", draft.read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()

#!/usr/bin/env python3
"""Unit tests for VjV13 67-Hash CI4 Localization Binder & Coverage Auditor."""
from __future__ import annotations

import json
import sys
import tempfile
import unittest
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parents[2] / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import vj_v13_ci4_hash_binder as binder


class TestVjV13Ci4HashBinder(unittest.TestCase):
    def test_mock_self_test_67_hashes_and_rejections(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            out_dir = Path(tmp) / "ci4_out"
            rc = binder.main(["--mock-self-test", "--out-dir", str(out_dir)])
            self.assertEqual(rc, 0)

            report = json.loads((out_dir / "v13_ci4_binding_report.json").read_text(encoding="utf-8"))
            patch = json.loads((out_dir / "vj_patch_v13_ci4_bindings.json").read_text(encoding="utf-8"))
            md = (out_dir / "v13_ci4_binding_report.md").read_text(encoding="utf-8")

            self.assertEqual(report["total_ci4_candidates"], 67)
            self.assertEqual(report["mapped_existing_count"], 1)
            self.assertEqual(report["newly_bound_count"], 1)
            self.assertEqual(report["unmapped_count"], 65)
            self.assertEqual(report["rejected_bindings_count"], 2)
            self.assertEqual(patch["bound_count"], 1)
            self.assertIn("sprite:0x1000000000000001", patch["entries"]["zh_CN"])
            self.assertNotIn("sprite:0x1000000000000002", patch["entries"]["zh_CN"])
            self.assertIn("Prioritized Unmapped CI4 Worklist", md)

            # Verify descending seen_count ordering
            seen_counts = [x["seen_count"] for x in report["prioritized_unmapped_worklist"]]
            self.assertEqual(seen_counts, sorted(seen_counts, reverse=True))

    def test_phase_alias_normalization_and_non_ci4_filtering(self) -> None:
        harvest = {
            "unmapped_candidates": [
                {"content_hash": "0x00000000000000AA", "gx_format": 8, "first_seen_phase": "boot_and_progscan", "seen_count": 5},
                {"content_hash": "0x00000000000000BB", "gx_format": 8, "first_seen_phase": "stage1_theater", "seen_count": 12},
                {"content_hash": "0x00000000000000CC", "gx_format": 6, "first_seen_phase": "combat_hud", "seen_count": 99},  # Non-CI4 ignored
            ]
        }
        report, _ = binder.vj_v13_bind_and_audit(harvest_data=harvest)
        self.assertEqual(report["total_ci4_candidates"], 2)
        self.assertEqual(report["phase_summary"]["boot_progscan"]["total"], 1)
        self.assertEqual(report["phase_summary"]["theater"]["total"], 1)
        # Higher seen_count ranked first
        self.assertEqual(report["prioritized_unmapped_worklist"][0]["key"], "sprite:0x00000000000000BB")

    def test_strict_rejection_of_empty_hex_placeholder_and_glossary(self) -> None:
        harvest = {
            "unmapped_candidates": [
                {"content_hash": "0x0000000000000001", "gx_format": 8, "first_seen_phase": "title", "seen_count": 10},
                {"content_hash": "0x0000000000000002", "gx_format": 8, "first_seen_phase": "title", "seen_count": 9},
                {"content_hash": "0x0000000000000003", "gx_format": 8, "first_seen_phase": "title", "seen_count": 8},
                {"content_hash": "0x0000000000000004", "gx_format": 8, "first_seen_phase": "title", "seen_count": 7},
            ]
        }
        bad_bindings = {
            "sprite:0x0000000000000001": {"zh_CN": "   ", "en_US": "Start", "ja_JP": "開始"},
            "sprite:0x0000000000000002": {"zh_CN": "开始", "en_US": "sprite:0x0000000000000002", "ja_JP": "開始"},
            "sprite:0x0000000000000003": {"zh_CN": "TO" "DO", "en_US": "Start", "ja_JP": "開始"},
            "sprite:0x0000000000000004": {"zh_CN": "使用V表", "en_US": "Use V-Watch", "ja_JP": "Vウォッチ"},
        }
        report, patch = binder.vj_v13_bind_and_audit(harvest_data=harvest, external_bindings=bad_bindings)
        self.assertEqual(report["newly_bound_count"], 0)
        self.assertEqual(report["rejected_bindings_count"], 4)
        self.assertEqual(patch["bound_count"], 0)

        extra_binding = {"0x5": {"zh_CN": "开始", "en_US": "Start", "ja_JP": "開始"}}
        report, patch = binder.vj_v13_bind_and_audit(harvest_data=harvest, external_bindings=extra_binding)
        self.assertEqual(report["rejected_bindings_count"], 1)
        self.assertEqual(patch["bound_count"], 0)
        self.assertEqual(binder.vj_v13_normalize_phase("free_practice"), "tutorial")
        with self.assertRaises(ValueError):
            binder.vj_v13_normalize_sprite_key(1.5)


if __name__ == "__main__":
    unittest.main()

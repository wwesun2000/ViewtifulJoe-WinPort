#!/usr/bin/env python3
"""Unit tests for tools/vj_v12_mes_eff_live_harvester.py (pure stdlib, offline)."""
from __future__ import annotations

import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TOOLS_DIR = ROOT / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import vj_v12_mes_eff_live_harvester as harv  # noqa: E402


class TestVjV12MesEffLiveHarvester(unittest.TestCase):
    def test_mock_self_test_cli_passes(self) -> None:
        proc = subprocess.run(
            [sys.executable, str(TOOLS_DIR / "vj_v12_mes_eff_live_harvester.py"), "--mock-self-test"],
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertEqual(proc.returncode, 0, msg=proc.stderr)
        data = json.loads(proc.stdout)
        self.assertEqual(data["mes_eff_files_count"], 34)
        self.assertEqual(data["mapped_count"], 2)
        self.assertEqual(data["unmapped_count"], 1)
        self.assertTrue(data["validated_ok"])

    def test_multiphase_deduplication_and_first_seen_phase(self) -> None:
        client = harv._VjV12MockHarvesterClient()
        fst, cands = harv.vj_v12_harvest_multiphase_live(client)
        self.assertEqual(len(fst), 34)
        by_key = {c["content_hash"]: c for c in cands}
        self.assertEqual(by_key["sprite:0x1122334455667788"]["seen_count"], 5)
        self.assertEqual(by_key["sprite:0x1122334455667788"]["first_seen_phase"], "boot_and_progscan")
        self.assertEqual(by_key["sprite:0x9988776655443322"]["first_seen_phase"], "combat_hud")

    def test_rejects_hex_fallback_strings(self) -> None:
        self.assertTrue(harv.vj_v12_is_forbidden_hex_text("0x1234ABCD"))
        self.assertTrue(harv.vj_v12_is_forbidden_hex_text("sprite:0x0011223344556677"))
        self.assertTrue(harv.vj_v12_is_forbidden_hex_text("   "))
        self.assertFalse(harv.vj_v12_is_forbidden_hex_text("按 START 开始"))

    def test_cross_reference_locale_files_on_disk(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            loc_dir = Path(tmp) / "locales"
            loc_dir.mkdir(parents=True)
            (loc_dir / "zh_CN.json").write_text(
                json.dumps({"sprite:0x0000000000000001": "开始游戏", "sprite:0x0000000000000002": "0x0000000000000002"}),
                encoding="utf-8",
            )
            (loc_dir / "en_US.json").write_text(
                json.dumps({"entries": {"0x0000000000000001": {"text": "Start Game"}}}),
                encoding="utf-8",
            )
            (loc_dir / "ja_JP.json").write_text(
                json.dumps({"sprite:0x0000000000000001": "ゲームスタート"}),
                encoding="utf-8",
            )
            loaded = harv.vj_v12_load_existing_locales(loc_dir)
            self.assertEqual(loaded["zh_CN"]["sprite:0x0000000000000001"], "开始游戏")
            self.assertNotIn("sprite:0x0000000000000002", loaded["zh_CN"])
            self.assertEqual(loaded["en_US"]["sprite:0x0000000000000001"], "Start Game")
            self.assertEqual(loaded["ja_JP"]["sprite:0x0000000000000001"], "ゲームスタート")


if __name__ == "__main__":
    unittest.main()

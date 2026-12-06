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

import vj_v11_mes_hash_harvester as harv


class TestVjV11MesHashHarvester(unittest.TestCase):
    def test_validates_and_rejects_hex_key_fallbacks(self) -> None:
        ok, errs = harv.vj_v11_validate_mapping_entries({"sprite:0x0000000000000001": "开始游戏"})
        self.assertTrue(ok)
        self.assertEqual(errs, [])

        ok_bad, errs_bad = harv.vj_v11_validate_mapping_entries({
            "sprite:0x0000000000000001": "0x0000000000000001",
            "sprite:0x0000000000000002": "",
        })
        self.assertFalse(ok_bad)
        self.assertEqual(len(errs_bad), 2)

    def test_candidates_json_cli(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            inp = root / "cands.json"
            out = root / "template.json"
            inp.write_text(json.dumps({
                "fst_entries": ["/core/title_mes.eff", "/core/other.bin"],
                "candidates": [
                    {"content_hash": "0x000000000000ABCD", "width": 128, "height": 32, "gx_format": 8, "translated_text": "新游戏"},
                ],
            }), encoding="utf-8")
            rc = harv.main(["--candidates-json", str(inp), "--out", str(out)])
            self.assertEqual(rc, 0)
            data = json.loads(out.read_text(encoding="utf-8"))
            self.assertEqual(data["mes_eff_files"], ["/core/title_mes.eff"])
            self.assertEqual(data["entries"]["sprite:0x000000000000ABCD"], "新游戏")

    def test_cli_mock_self_test(self) -> None:
        self.assertEqual(harv.main(["--mock-self-test"]), 0)


if __name__ == "__main__":
    unittest.main()

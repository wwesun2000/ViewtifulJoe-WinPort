#!/usr/bin/env python3
"""Unit tests for tools/vj_gci_inspector.py."""

import json
import struct
import sys
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools"))
import vj_gci_inspector as inspector  # noqa: E402


def make_synthetic_gci(gamecode: str, maker: str, filename: str, blocks: int, include_payload: bool = True) -> bytes:
    hdr = bytearray(64)
    hdr[0x00:0x04] = gamecode.encode("ascii")[:4]
    hdr[0x04:0x06] = maker.encode("ascii")[:2]
    fn = filename.encode("ascii")[:31]
    hdr[0x08:0x08 + len(fn)] = fn
    struct.pack_into(">I", hdr, 0x28, 123456789)
    struct.pack_into(">H", hdr, 0x36, 5)
    struct.pack_into(">H", hdr, 0x38, blocks)
    if include_payload:
        payload = bytes((i % 251 for i in range(blocks * 8192)))
        return bytes(hdr) + payload
    return bytes(hdr)


class TestGciInspector(unittest.TestCase):
    def test_jp_us_pal_gci_decode_and_block_math(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            for code, expected_region in (
                ("GVFJ", "NTSC-J"),
                ("GVFE", "NTSC-U"),
                ("GVFP", "PAL"),
            ):
                p = root / f"{code}.gci"
                p.write_bytes(make_synthetic_gci(code, "08", "VJ_SAVE_01", blocks=2, include_payload=True))
                rep = inspector.inspect_path(p)
                self.assertTrue(rep["ok"], rep["errors"])
                self.assertEqual(rep["game_id"], f"{code}08")
                self.assertTrue(rep["is_viewtiful_joe"])
                self.assertIn(expected_region, rep["region"])
                self.assertEqual(rep["filename"], "VJ_SAVE_01")
                self.assertEqual(rep["block_count"], 2)
                self.assertEqual(rep["expected_payload_bytes"], 16384)
                self.assertTrue(rep["payload_complete"])
                self.assertTrue(rep["payload_crc32"].startswith("0x"))

    def test_truncated_header_and_truncated_payload_errors(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            short_hdr = root / "short.gci"
            short_hdr.write_bytes(b"GVFJ08" + b"\x00" * 10)
            rep1 = inspector.inspect_path(short_hdr)
            self.assertFalse(rep1["ok"])
            self.assertTrue(any("Truncated .gci" in e for e in rep1["errors"]))

            trunc_payload = root / "trunc_payload.gci"
            raw = make_synthetic_gci("GVFJ", "08", "VJ_SAVE_02", blocks=2, include_payload=False) + b"\xAA" * 100
            trunc_payload.write_bytes(raw)
            rep2 = inspector.inspect_path(trunc_payload)
            self.assertFalse(rep2["ok"])
            self.assertTrue(any("Truncated GCI payload" in e for e in rep2["errors"]))

    def test_raw_card_and_json_save_inspection(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            raw_card = root / "card_a.raw"
            raw_card.write_bytes(b"\x00" * (64 * 8192))
            rep_raw = inspector.inspect_path(raw_card)
            self.assertTrue(rep_raw["ok"])
            self.assertEqual(rep_raw["user_blocks"], 59)
            self.assertEqual(rep_raw["capacity_mbits"], 4)

            js = root / "save.json"
            js.write_text(json.dumps({"game_id": "GVFJ08", "slots": [{"episode": 1}]}), encoding="utf-8")
            rep_js = inspector.inspect_path(js)
            self.assertTrue(rep_js["ok"])
            self.assertEqual(rep_js["slot_count"], 1)


if __name__ == "__main__":
    unittest.main()

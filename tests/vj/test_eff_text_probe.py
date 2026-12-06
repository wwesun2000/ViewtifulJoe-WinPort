#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Synthetic non-ISO unit tests for tools/vj_eff_text_probe.py.
Verifies Shift-JIS extraction, <04>/raw-0x04 control code stripping & pagination,
embedded TPL header counting, dictionary coverage comparison, and synthetic FST scanning.
"""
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

import vj_eff_text_probe as probe  # noqa: E402


def build_synthetic_gc_iso(files: dict[str, bytes]) -> bytes:
    """
    Constructs a minimal valid GameCube disc image in memory with /core/ and /data/
    FST entries purely from synthetic test payloads (zero copyrighted bytes).
    """
    # Layout: 0x0000..0x0440 boot header, 0x1000.. FST, 0x2000.. file payloads
    boot = bytearray(0x2000)
    boot[0:6] = b"GVFJ08"
    struct.pack_into(">I", boot, 0x1C, probe.GC_MAGIC)

    # Group files by top-level dir ("core", "data")
    dirs: dict[str, list[tuple[str, bytes]]] = {}
    for path, blob in files.items():
        parts = path.strip("/").split("/")
        assert len(parts) == 2
        dirs.setdefault(parts[0], []).append((parts[1], blob))

    # Build FST entries + string table
    entries_meta: list[tuple[int, int, int]] = []  # (word0, a, b)
    str_tbl = bytearray()

    def add_name(name: str) -> int:
        off = len(str_tbl)
        str_tbl.extend(name.encode("ascii") + b"\x00")
        return off

    # Placeholder for root entry (index 0)
    entries_meta.append((0x01000000, 0, 0))

    payloads = bytearray()
    payload_base = 0x2000
    for dname, items in dirs.items():
        d_off = add_name(dname)
        dir_idx = len(entries_meta)
        entries_meta.append((0x01000000 | d_off, 0, 0))
        for fname, blob in items:
            f_off = add_name(fname)
            file_disc_off = payload_base + len(payloads)
            payloads.extend(blob)
            # Align next file to 32 bytes
            while len(payloads) % 32 != 0:
                payloads.append(0)
            entries_meta.append((f_off, file_disc_off, len(blob)))
        next_idx = len(entries_meta)
        entries_meta[dir_idx] = (entries_meta[dir_idx][0], 0, next_idx)

    total_entries = len(entries_meta)
    entries_meta[0] = (0x01000000, 0, total_entries)

    fst_bytes = bytearray()
    for w0, a, b in entries_meta:
        fst_bytes.extend(struct.pack(">III", w0, a, b))
    fst_bytes.extend(str_tbl)

    fst_off = 0x1000
    struct.pack_into(">IIII", boot, 0x420, 0x500, fst_off, len(fst_bytes), len(fst_bytes))
    boot[fst_off:fst_off + len(fst_bytes)] = fst_bytes
    return bytes(boot) + bytes(payloads)


class TestEffTextProbe(unittest.TestCase):
    def test_strip_control_codes_and_pagination(self) -> None:
        raw = "プログレッシブモードで表示しますか？<04>Ａボタンを押してください。\x04完了"
        clean, tags, pages = probe.strip_control_codes(raw)
        self.assertEqual(tags, ["<04>", "<04>"])
        self.assertEqual(pages, 3)
        self.assertNotIn("<04>", clean)
        self.assertNotIn("\x04", clean)
        self.assertIn("プログレッシブモードで表示しますか？", clean)
        self.assertIn("完了", clean)

    def test_scan_shift_jis_segments_and_tpl_count(self) -> None:
        s1 = "Ａボタンを押してください。".encode("cp932")
        s2 = "変身！<04>スロー発動！".encode("cp932")
        s3 = b"NOW LOADING"
        part1 = (
            struct.pack(">I", probe.TPL_MAGIC)
            + b"\x00" * 12
            + s1
            + b"\x00\x00\xff\xfe\x00"
            + s2
            + b"\x00\x00"
        )
        pad = b"\x00" * ((4 - (len(part1) % 4)) % 4)
        buf = part1 + pad + struct.pack(">I", probe.TPL_MAGIC) + b"\x00" * 8 + s3 + b"\x00" 
        self.assertEqual(probe.count_embedded_tpl_headers(buf), 2)
        segs = probe.scan_shift_jis_segments(buf, source_path="/core/st010mes.eff")
        clean_list = [s.clean_text for s in segs]
        self.assertIn("Ａボタンを押してください。", clean_list)
        self.assertIn("変身！\nスロー発動！", clean_list)
        self.assertIn("NOW LOADING", clean_list)
        paginated = [s for s in segs if "変身！" in s.clean_text][0]
        self.assertEqual(paginated.page_count, 2)
        self.assertEqual(paginated.control_tags, ("<04>",))

    def test_coverage_comparison_and_synthetic_iso_end_to_end(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            tmp_dir = Path(tmp)
            locale_path = tmp_dir / "zh_CN.json"
            locale_doc = {
                "schema_version": 1,
                "entries": {
                    "Ａボタンを押してください。": {
                        "text": "请按 A 键。",
                        "palette": "VfxGold",
                        "page_tag": "04",
                        "scope": "SystemPrompt",
                    },
                    "NOW LOADING": {
                        "text": "正在读取……",
                        "palette": "SystemCyan",
                        "page_tag": "04",
                        "scope": "SystemPrompt",
                    },
                },
            }
            locale_path.write_text(json.dumps(locale_doc, ensure_ascii=False), encoding="utf-8")

            eff_blob = (
                struct.pack(">I", probe.TPL_MAGIC)
                + b"\x00" * 8
                + "Ａボタンを押してください。".encode("cp932")
                + b"\x00\x00"
                + "未翻訳テスト文字列".encode("cp932")
                + b"\x00"
            )
            dat_blob = b"\x00\x00\x00\x00NOW LOADING\x00"
            ignored_blob = "無視されるデータ".encode("cp932") + b"\x00"

            iso_bytes = build_synthetic_gc_iso({
                "/core/st010mes.eff": eff_blob,
                "/data/title00.dat": dat_blob,
                "/data/ignore.bin": ignored_blob,
            })
            iso_path = tmp_dir / "synthetic_test.iso"
            iso_path.write_bytes(iso_bytes)

            out_dir = tmp_dir / "re_data"
            report = probe.probe_iso_text_coverage(iso_path, locale_path, out_dir)

            self.assertEqual(report["game_id"], "GVFJ08")
            self.assertEqual(report["scanned_file_count"], 2)
            cov = report["coverage"]
            self.assertEqual(cov["total_unique_segments"], 3)
            self.assertEqual(cov["matched_count"], 2)
            self.assertEqual(cov["missing_count"], 1)
            self.assertAlmostEqual(cov["coverage_percent"], 66.67, places=2)
            self.assertEqual(cov["missing"][0]["clean_text"], "未翻訳テスト文字列")
            self.assertTrue((out_dir / "vj_eff_text_coverage.json").is_file())


if __name__ == "__main__":
    unittest.main(verbosity=2)

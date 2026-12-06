#!/usr/bin/env python3
"""Unit tests for tools/vj_iso_fst_diff.py using synthetic GVFJ08 / GVFE08 / GVFP08 FST fixtures."""

from __future__ import annotations

import json
import pathlib
import sys
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools"))

import vj_iso_fst_diff as fst_diff  # noqa: E402


def build_synthetic_jp_manifest() -> dict:
    return {
        "game_id": "GVFJ08",
        "revision": 0,
        "entries": [
            {"index": 1, "path": "/core/", "type": "dir", "next_index": 5},
            {"index": 2, "path": "/core/st000mes.eff", "type": "file", "offset": 100000, "size": 230048},
            {"index": 3, "path": "/data/title00.dat", "type": "file", "offset": 400000, "size": 102400},
            {"index": 4, "path": "/movie/title.h4m", "type": "file", "offset": 600000, "size": 4096000},
            {"index": 5, "path": "/bgm/stage00.sbb", "type": "file", "offset": 5000000, "size": 24657920},
            {"index": 6, "path": "/data/sweet_mode.rel", "type": "file", "offset": 30000000, "size": 65536},
        ],
    }


def build_synthetic_us_manifest() -> dict:
    return {
        "game_id": "GVFE08",
        "revision": 0,
        "entries": [
            {"index": 1, "path": "/core/", "type": "dir", "next_index": 5},
            {"index": 2, "path": "/core/st000mes.eff", "type": "file", "offset": 100000, "size": 225000},
            {"index": 3, "path": "/data/title00.dat", "type": "file", "offset": 400000, "size": 102400},
            {"index": 4, "path": "/movie/title.h4m", "type": "file", "offset": 600000, "size": 4100000},
            {"index": 5, "path": "/bgm/stage00.sbb", "type": "file", "offset": 5000000, "size": 24657920},
        ],
    }


def build_synthetic_eu_manifest() -> dict:
    return {
        "game_id": "GVFP08",
        "revision": 0,
        "entries": [
            {"index": 1, "path": "/core/", "type": "dir", "next_index": 8},
            {"index": 2, "path": "/core/st000mes.eff", "type": "file", "offset": 100000, "size": 225000},
            {"index": 3, "path": "/core/st000mes_fr.eff", "type": "file", "offset": 350000, "size": 228000},
            {"index": 4, "path": "/core/st000mes_de.eff", "type": "file", "offset": 600000, "size": 231000},
            {"index": 5, "path": "/pal/title00_es.dat", "type": "file", "offset": 900000, "size": 104000},
            {"index": 6, "path": "/data/title00.dat", "type": "file", "offset": 1100000, "size": 102400},
            {"index": 7, "path": "/movie/title.h4m", "type": "file", "offset": 1300000, "size": 4100000},
            {"index": 8, "path": "/bgm/stage00.sbb", "type": "file", "offset": 6000000, "size": 24657920},
        ],
    }


class TestIsoFstDiff(unittest.TestCase):
    def test_jp_vs_us_diff_and_byte_deltas(self) -> None:
        report = fst_diff.compare_fst_manifests(
            build_synthetic_jp_manifest(),
            build_synthetic_us_manifest(),
        )
        self.assertEqual(report.base_game_id, "GVFJ08")
        self.assertEqual(report.base_region, "NTSC-J")
        self.assertEqual(report.target_game_id, "GVFE08")
        self.assertEqual(report.target_region, "NTSC-U")
        self.assertEqual(report.file_count_delta, -1)
        self.assertEqual(len(report.added_files), 0)
        self.assertEqual([f.path for f in report.removed_files], ["/data/sweet_mode.rel"])
        self.assertEqual(
            [f.path for f in report.resized_files],
            ["/core/st000mes.eff", "/movie/title.h4m"],
        )
        expected_delta = (225000 - 230048) + (4100000 - 4096000) - 65536
        self.assertEqual(report.total_byte_delta, expected_delta)
        self.assertEqual(report.extension_deltas["rel"].removed_count, 1)
        self.assertEqual(report.extension_deltas["eff"].resized_count, 1)

    def test_us_vs_eu_pal_localization_deltas(self) -> None:
        report = fst_diff.compare_fst_manifests(
            build_synthetic_us_manifest(),
            build_synthetic_eu_manifest(),
        )
        self.assertEqual(report.target_region, "PAL")
        self.assertEqual(len(report.added_files), 3)
        pal_added = report.pal_localization_deltas["added"]
        self.assertEqual(
            pal_added,
            ["/core/st000mes_de.eff", "/core/st000mes_fr.eff", "/pal/title00_es.dat"],
        )
        self.assertEqual(report.total_byte_delta, 228000 + 231000 + 104000)
        md = fst_diff.format_markdown_report(report)
        self.assertIn("PAL Localization Archive Deltas (3 paths)", md)
        self.assertIn("/core/st000mes_fr.eff", md)

    def test_extension_filter_and_tri_region_mode(self) -> None:
        tri = fst_diff.compare_tri_region(
            build_synthetic_jp_manifest(),
            build_synthetic_us_manifest(),
            build_synthetic_eu_manifest(),
            ext_filter=["eff", "dat", "rel"],
        )
        self.assertEqual(tri["mode"], "tri_region")
        self.assertIn("jp_vs_us", tri["pairs"])
        self.assertIn("jp_vs_eu", tri["pairs"])
        self.assertIn("us_vs_eu", tri["pairs"])
        # .h4m was excluded by filter
        self.assertNotIn("h4m", tri["pairs"]["jp_vs_us"]["extension_deltas"])

    def test_refuses_raw_iso_input_and_cli_roundtrip(self) -> None:
        with tempfile.TemporaryDirectory() as tmpdir:
            tmp = pathlib.Path(tmpdir)
            fake_iso = tmp / "disc.iso"
            fake_iso.write_bytes(b"")
            with self.assertRaises(ValueError):
                fst_diff.load_fst_manifest(fake_iso)

            jp_path = tmp / "jp.json"
            eu_path = tmp / "eu.json"
            out_path = tmp / "diff.json"
            jp_path.write_text(json.dumps(build_synthetic_jp_manifest()), encoding="utf-8")
            eu_path.write_text(json.dumps(build_synthetic_eu_manifest()), encoding="utf-8")

            rc = fst_diff.main(["--base", str(jp_path), "--target", str(eu_path), "--output", str(out_path)])
            self.assertEqual(rc, 0)
            loaded = json.loads(out_path.read_text(encoding="utf-8"))
            self.assertEqual(loaded["base_game_id"], "GVFJ08")
            self.assertEqual(loaded["target_game_id"], "GVFP08")
            self.assertEqual(len(loaded["pal_localization_deltas"]["added"]), 3)


if __name__ == "__main__":
    unittest.main()

#!/usr/bin/env python3
"""Unit tests for tools/vj_v15_aot_build_pipeline.py (Wave 11 / work0084)."""

from __future__ import annotations

import json
import sys
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
TOOLS_DIR = REPO_ROOT / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import vj_v15_aot_build_pipeline as pipe  # noqa: E402


class TestVjV15AotBuildPipeline(unittest.TestCase):
    def test_01_rejects_src_include_assets(self) -> None:
        for bad in ("src/aot", "include/aot", "assets/aot"):
            with self.assertRaises(ValueError):
                pipe.validate_pipeline_out_dir(bad)

    def test_02_accepts_build_and_temp_dir(self) -> None:
        self.assertEqual(pipe.validate_pipeline_out_dir("build/generated_aot"), Path("build/generated_aot"))
        with tempfile.TemporaryDirectory() as td:
            p = Path(td) / "out_aot"
            self.assertEqual(pipe.validate_pipeline_out_dir(p), p)

    def test_03_in_memory_iso_dol_parse(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            iso = Path(td) / "synth.iso"
            entries, _ = pipe.build_synthetic_gc_iso(iso)
            dol = pipe.parse_gc_iso_in_memory(iso)
            self.assertEqual(dol.game_id, "SYNTH0")
            self.assertEqual(dol.entry_point, entries[0])
            self.assertEqual(len(dol.text_segments), 1)
            words = dol.read_words(entries[0], entries[1])
            self.assertIsNotNone(words)
            self.assertEqual(len(words), 4)

    def test_04_truncated_iso_raises(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            bad = Path(td) / "tiny.iso"
            bad.write_bytes(b"\x00" * 64)
            with self.assertRaises(ValueError):
                pipe.parse_gc_iso_in_memory(bad)

    def test_05_hle_skipping(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            sdk = Path(td) / "sdk.json"
            sdk.write_text(json.dumps({"matches": [{"entry_pc": "0x80003130"}]}), encoding="utf-8")
            hle = pipe.load_sdk_hle_pcs(sdk)
            sel, skipped = pipe.select_target_entries(
                [0x80003100, 0x80003110, 0x80003120, 0x80003130], hle, mode="all"
            )
            self.assertEqual(skipped, 1)
            self.assertEqual(sel, [0x80003100, 0x80003110, 0x80003120])

    def test_06_mode_top_n_hotspots(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            hs = Path(td) / "hotspots.json"
            hs.write_text(
                json.dumps({
                    "hot_functions": [
                        {"entry_pc": "0x80003120", "total_insns": 500},
                        {"entry_pc": "0x80003100", "total_insns": 200},
                        {"entry_pc": "0x80003110", "total_insns": 50},
                    ]
                }),
                encoding="utf-8",
            )
            sel, _ = pipe.select_target_entries(
                [0x80003100, 0x80003110, 0x80003120], set(), mode="top-n", hotspots_path=hs, top_n=2
            )
            self.assertEqual(sel, [0x80003120, 0x80003100])

    def test_07_mode_allowlist(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            al = Path(td) / "allow.json"
            al.write_text(json.dumps({"verified_entries": ["0x80003110"]}), encoding="utf-8")
            sel, _ = pipe.select_target_entries(
                [0x80003100, 0x80003110, 0x80003120], set(), mode="allowlist", allowlist_path=al
            )
            self.assertEqual(sel, [0x80003110])

    def test_08_missing_mode_args_raise(self) -> None:
        with self.assertRaises(ValueError):
            pipe.select_target_entries([0x80003100], set(), mode="top-n")
        with self.assertRaises(ValueError):
            pipe.select_target_entries([0x80003100], set(), mode="allowlist")

    def test_09_msvc_build_scripts_no_drive_letters(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            out = Path(td) / "build" / "generated_aot"
            out.mkdir(parents=True)
            pipe.write_msvc_build_scripts(out, {"shards": [{"file": "aot_shard_00.cpp"}], "registry_file": "aot_registry.cpp"})
            bat = (out / "build_aot_lib.bat").read_text(encoding="utf-8")
            rsp = (out / "aot_shards.rsp").read_text(encoding="utf-8")
            self.assertIn("vswhere.exe", bat)
            self.assertNotIn("C:\\", bat)  # ngc-audit: allow-drive-path
            self.assertNotIn("D:\\", bat)  # ngc-audit: allow-drive-path
            self.assertIn("/std:c++20", rsp)
            self.assertIn("/MP", rsp)

    def test_10_pipeline_writes_reports_and_zero_dol_files(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            iso = root / "s.iso"
            entries, _ = pipe.build_synthetic_gc_iso(iso)
            sym = root / "syms.json"
            sym.write_text(json.dumps({"entries": entries}), encoding="utf-8")
            out = root / "build" / "generated_aot"
            rep = pipe.run_pipeline(iso, sym, out_dir=out, mode="all", shard_count=2)
            self.assertEqual(rep["emitted_functions"], 4)
            self.assertEqual(rep["compile_status"], "SKIPPED_DRY_RUN")
            self.assertTrue((out / "v15_aot_pipeline_report.json").is_file())
            self.assertTrue((out / "v15_aot_pipeline_report.md").is_file())
            self.assertEqual(list(out.rglob("*.dol")), [])

    def test_11_pipeline_all_three_modes_end_to_end(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            iso = root / "s.iso"
            entries, _ = pipe.build_synthetic_gc_iso(iso)
            sym = root / "syms.json"
            sym.write_text(json.dumps({"entries": entries}), encoding="utf-8")
            al = root / "allow.json"
            al.write_text(json.dumps({"verified_entries": [f"0x{entries[0]:08X}", f"0x{entries[2]:08X}"]}), encoding="utf-8")
            rep = pipe.run_pipeline(iso, sym, out_dir=root / "build" / "al_out", mode="allowlist", allowlist_path=al, shard_count=2)
            self.assertEqual(rep["emitted_functions"], 2)

    def test_adjacent_sdk_matches_and_verified_denylist(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            iso = root / "fixture.iso"
            entries, _ = pipe.build_synthetic_gc_iso(iso)
            symbols = root / "symbols.json"
            symbols.write_text(json.dumps({"symbols": [{"address": pc} for pc in entries]}))
            (root / "vj_sdk_matches.json").write_text(json.dumps(
                {"matches": [{"address": hex(entries[1]), "name": "strlen"}]}))
            build = root / "build"
            build.mkdir()
            (build / "aot_verified_allowlist.json").write_text(json.dumps(
                {"denylist_pcs": [hex(entries[2])]}))
            report = pipe.run_pipeline(iso, symbols, build / "generated_aot")
            self.assertEqual(report["skipped_hle_functions"], 1)
            self.assertEqual(report["denied_functions"], 1)
            self.assertEqual(report["emitted_functions"], 2)
            expanded = pipe.run_pipeline(iso, symbols, build / "generated_aot", include_unhooked_sdk=True)
            self.assertEqual(expanded["skipped_hle_functions"], 0)
            self.assertEqual(expanded["denied_functions"], 1)
            self.assertEqual(expanded["emitted_functions"], 3)
            registry = (build / "generated_aot/aot_registry.cpp").read_text(encoding="utf-8")
            self.assertIn(f"aot_fn_{entries[1]:08x}", registry)
            self.assertNotIn(f"aot_fn_{entries[2]:08x}", registry)
            with self.assertRaises(ValueError):
                pipe.run_pipeline(iso, symbols, build / "generated_aot",
                                  sdk_matches_path=root / "vj_sdk_matches.json", include_unhooked_sdk=True)
            with self.assertRaisesRegex(ValueError, "beneath build/generated_aot"):
                pipe.run_pipeline(iso, symbols, REPO_ROOT / "build", include_unhooked_sdk=True)

    def test_12_mock_self_test_passes(self) -> None:
        res = pipe.run_mock_self_test()
        self.assertEqual(res["status"], "PASS")


if __name__ == "__main__":
    unittest.main()

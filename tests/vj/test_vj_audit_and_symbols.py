#!/usr/bin/env python3
"""
Non-ISO verification tests for Viewtiful Joe WinPort:
  - tools/ngc_audit.py DOL layout auto-resolution, positive/negative HLE, hygiene,
    hardcoded local drive path checks, marker checks, DEC-004 launcher zero-motion
    static checks, and Phase 4 gameplay anchor verification
  - tools/vj_mcp_regression.py required MCP tool manifest & diagnostic validator
  - re_data/vj_text_symbols.json schema & zero-copyrighted-bytes check (when present)
"""
from __future__ import annotations

import json
import re
import struct
import sys
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools"))

import ngc_audit  # noqa: E402
import vj_mcp_regression  # noqa: E402


class TestNgcAuditAndSymbols(unittest.TestCase):
    def test_01_dol_layout_auto_resolution(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            lo, hi, src = ngc_audit.resolve_text_range(root, None, None, None)
            self.assertEqual((lo, hi, src), (0x800034C0, 0x80180000, "default_template"))

            (root / "re_data").mkdir()
            (root / "re_data" / "vj_dol_layout.json").write_text(
                json.dumps({"text_range": ["0x80003100", "0x801F6760"]}),
                encoding="utf-8",
            )
            lo, hi, src = ngc_audit.resolve_text_range(root, None, None, None)
            self.assertEqual((lo, hi, src), (0x80003100, 0x801F6760, "vj_dol_layout.json"))

            lo, hi, src = ngc_audit.resolve_text_range(root, 0x80004000, 0x80100000, None)
            self.assertEqual((lo, hi, src), (0x80004000, 0x80100000, "cli"))

    def test_02_hle_positive_and_negative_cases(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / ".gitignore").write_text("*.iso\n*.gcm\n*.dol\n*bios*\nsaves/\n", encoding="utf-8")
            (root / "re_data").mkdir()
            (root / "re_data" / "vj_text_symbols.json").write_text(
                json.dumps({
                    "symbols": [
                        {"address": 0x80003100, "size": 64, "section": ".text", "name": "__start"},
                        {"address": 0x801F6700, "size": 32, "section": ".text", "name": "vj_tail_fn"},
                    ]
                }),
                encoding="utf-8",
            )
            (root / "src" / "runtime").mkdir(parents=True)
            cpp = root / "src" / "runtime" / "vj_dispatch.cpp"
            cpp.write_text(
                "void dispatch(unsigned pc) { switch (pc) { case 0x80003100: break; case 0x801F6700: break; } }\n",
                encoding="utf-8",
            )

            res_ok = ngc_audit.audit_hle_entries(root, 0x80003100, 0x801F6760)
            self.assertEqual(res_ok["status"], "checked")
            self.assertEqual(res_ok["violations"], [])

            # Inject a non-entry address inside [0x80003100, 0x801F6760)
            cpp.write_text(
                "void dispatch(unsigned pc) { switch (pc) { case 0x80003100: break; case 0x801F6704: break; } }\n",
                encoding="utf-8",
            )
            res_bad = ngc_audit.audit_hle_entries(root, 0x80003100, 0x801F6760)
            self.assertEqual(res_bad["status"], "failed")
            self.assertEqual(len(res_bad["violations"]), 1)
            self.assertEqual(res_bad["violations"][0]["non_entry_cases"], ["0x801f6704"])

    def test_03_forbidden_extensions_and_todo_checks(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / ".gitignore").write_text("*.iso\n*.gcm\n*.dol\n*bios*\nsaves/\n", encoding="utf-8")
            (root / "src" / "runtime").mkdir(parents=True)
            (root / "src" / "runtime" / "clean.cpp").write_text("int ok() { return 0; }\n", encoding="utf-8")
            self.assertEqual(ngc_audit.audit_hygiene(root), [])
            self.assertEqual(ngc_audit.audit_todos(root), [])

            for ext in (".eff", ".bkr", ".sbb", ".tpl", ".blk", ".pcm", ".h4m", ".mt2", ".dat", ".dol", ".iso"):
                bad_file = root / f"leak{ext}"
                bad_file.write_bytes(b"")
                errs = ngc_audit.audit_hygiene(root)
                self.assertTrue(any(f"leak{ext}" in e for e in errs), f"Expected hygiene failure for {ext}")
                bad_file.unlink()

            marker = "TO" + "DO"
            (root / "src" / "runtime" / "dirty.cpp").write_text(f"// {marker}: remove stub\n", encoding="utf-8")
            todos = ngc_audit.audit_todos(root)
            self.assertEqual(len(todos), 1)
            self.assertEqual(todos[0]["marker"], marker)

    def test_04_repo_symbols_integrity_if_present(self) -> None:
        sym_path = REPO_ROOT / "re_data" / "vj_text_symbols.json"
        if not sym_path.is_file():
            self.skipTest("re_data/vj_text_symbols.json not generated yet")
        data = json.loads(sym_path.read_text(encoding="utf-8"))
        symbols = data.get("symbols", [])
        self.assertGreater(len(symbols), 0, "vj_text_symbols.json must contain symbols")
        forbidden_keys = {"bytes", "opcodes", "insns", "raw_data", "instruction_bytes"}
        for entry in symbols:
            self.assertFalse(forbidden_keys & set(entry.keys()), f"Copyrighted raw bytes key found: {entry.keys()}")
            if entry.get("section") == ".text":
                addr = entry["address"]
                self.assertIsInstance(addr, int)
                self.assertGreaterEqual(addr, 0x80003100)
                self.assertLess(addr, 0x801F6760)
                self.assertGreater(entry.get("size", 0), 0)

    def test_05_sdk_anchor_map_in_symbols(self) -> None:
        sym_path = REPO_ROOT / "re_data" / "vj_text_symbols.json"
        adapter_path = REPO_ROOT / "include" / "vj_game_adapter.hpp"
        if not sym_path.is_file() or not adapter_path.is_file():
            self.skipTest("vj_text_symbols.json or vj_game_adapter.hpp not present")
        data = json.loads(sym_path.read_text(encoding="utf-8"))
        entries = {s["address"] for s in data.get("symbols", []) if s.get("section") == ".text"}
        header_text = adapter_path.read_text(encoding="utf-8")
        sdk_map = re.search(r"struct\s+SdkAnchorMap\s*\{(?P<body>.*?)\n\};", header_text, re.DOTALL)
        self.assertIsNotNone(sdk_map, "Expected SdkAnchorMap in vj_game_adapter.hpp")
        anchor_matches = re.findall(r"uint32_t\s+(\w+)\s*=\s*(0x80[0-9A-Fa-f]{6})u?;", sdk_map["body"])
        self.assertGreater(len(anchor_matches), 0, "Expected SdkAnchorMap entries in vj_game_adapter.hpp")
        missing = [(name, addr) for name, addr in anchor_matches if int(addr, 16) not in entries]
        self.assertEqual(missing, [], f"SdkAnchorMap addresses missing from vj_text_symbols.json: {missing}")

    def test_06_hardcoded_drive_path_detection(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / ".gitignore").write_text("*.iso\n*.gcm\n*.dol\n*bios*\nsaves/\n", encoding="utf-8")
            (root / "src" / "runtime").mkdir(parents=True)
            (root / "tests" / "vj").mkdir(parents=True)
            (root / "config").mkdir(parents=True)

            # Construct sample local paths dynamically so this test file stays 100% drive-path clean
            sample_g = chr(71) + ":/isos/game.iso"
            sample_c = chr(67) + ":\\Users\\dev\\vj.iso"
            sample_d = chr(68) + ":/work/dump.json"

            (root / "src" / "runtime" / "bad_path.cpp").write_text(
                f'const char* p = "{sample_g}";\n',
                encoding="utf-8",
            )
            (root / "tests" / "vj" / "bad_test.py").write_text(
                f'LOCAL = r"{sample_c}"\n',
                encoding="utf-8",
            )
            (root / "config" / "game_settings.json").write_text(
                json.dumps({"iso_path": "", "cache_dir": sample_d}),
                encoding="utf-8",
            )

            hits = ngc_audit.audit_drive_paths(root)
            hit_files = {h["file"] for h in hits}
            self.assertEqual(
                hit_files,
                {"src/runtime/bad_path.cpp", "tests/vj/bad_test.py", "config/game_settings.json"},
            )
            hygiene_errs = ngc_audit.audit_hygiene(root)
            self.assertGreaterEqual(len(hygiene_errs), 3)

            # Inline allow marker suppresses intentional fixture lines
            (root / "tests" / "vj" / "bad_test.py").write_text(
                f'LOCAL = r"{sample_c}"  # {ngc_audit.DRIVE_PATH_ALLOW_MARKER}\n',
                encoding="utf-8",
            )
            hits_after = ngc_audit.audit_drive_paths(root)
            self.assertNotIn("tests/vj/bad_test.py", {h["file"] for h in hits_after})

    def test_07_mcp_regression_diagnostics_contract(self) -> None:
        for tool in ("read_be_range", "l10n_diag", "audio_diag", "boot", "gx_diag"):
            self.assertIn(tool, vj_mcp_regression.REQUIRED_MCP_TOOLS)

        # Valid no-ISO and with-ISO diagnostic payloads pass
        vj_mcp_regression.validate_diag_payloads(
            {"active_locale": "zh_CN", "overlay_text_count": 0, "iso_loaded": False},
            {"sample_rate_hz": 32000, "muted": False},
            expect_iso_loaded=False,
        )
        vj_mcp_regression.validate_diag_payloads(
            {"active_locale": "zh_CN", "overlay_text_count": 4, "iso_loaded": True},
            {"sample_rate_hz": 48000, "muted": True},
            expect_iso_loaded=True,
        )
        # Invalid sample rate must raise
        with self.assertRaises(RuntimeError):
            vj_mcp_regression.validate_diag_payloads(
                {"active_locale": "zh_CN", "overlay_text_count": 0, "iso_loaded": False},
                {"sample_rate_hz": 0, "muted": False},
                expect_iso_loaded=False,
            )

    def test_08_launcher_zero_motion_static_audit(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            launcher = root / "src" / "launcher"
            launcher.mkdir(parents=True)
            cpp = launcher / "vj_launcher_window.cpp"

            # Positive: clean zero-motion static launcher passes
            cpp.write_text("void paint_static() { /* pure GDI BitBlt */ }\n", encoding="utf-8")
            self.assertEqual(ngc_audit.audit_launcher_static(root), [])

            # Negative: SetTimer, AlphaBlend, and AnimateWindow must be caught
            cpp.write_text(
                "void bad_ui() {\n"
                "  SetTimer(nullptr, 1, 16, nullptr);\n"
                "  AlphaBlend(nullptr, 0, 0, 1, 1, nullptr, 0, 0, 1, 1, {});\n"
                "  AnimateWindow(nullptr, 200, 0);\n"
                "}\n",
                encoding="utf-8",
            )
            hits = ngc_audit.audit_launcher_static(root)
            syms = [h["symbol"] for h in hits]
            self.assertEqual(syms, ["SetTimer", "AlphaBlend", "AnimateWindow"])
            self.assertTrue(all(h["file"] == "src/launcher/vj_launcher_window.cpp" for h in hits))

    def test_09_phase4_anchors_verified_against_symbols(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            re_dir = root / "re_data"
            re_dir.mkdir()

            # Missing files -> clean skip
            skipped = ngc_audit.audit_phase4_anchors(root)
            self.assertEqual(skipped["status"], "skipped_missing_files")

            (re_dir / "vj_text_symbols.json").write_text(
                json.dumps({
                    "symbols": [
                        {"address": 0x800E1D58, "size": 256, "section": ".text", "name": "main_loop"},
                        {"address": 0x800E2414, "size": 64, "section": ".text", "name": "soft_reset_cleanup"},
                        {"address": 0x8019F848, "size": 128, "section": ".text", "name": "title_interactive"},
                    ]
                }),
                encoding="utf-8",
            )
            anchor_doc = {
                "main_loop_pipeline": {
                    "entry_addr": "0x800E1D58",
                    "init_sequence": [],
                    "per_frame_tick_order": [],
                    "soft_reset_check": {"cleanup_func": "0x800E2414", "confidence": "Verified"},
                },
                "state_machine_transitions": [
                    {"stage": "5_title", "handler_addr": "0x8019F848", "confidence": "Verified"},
                    {"stage": "7_stage1", "handler_addr": "Inferred", "confidence": "Inferred"},
                ],
                "g_sys_verified_offsets": [
                    {"offset": "0x00B4", "observed_in": ["0x800E1D58"], "confidence": "Verified"}
                ],
            }
            (re_dir / "re_anchors_phase4_gameplay.json").write_text(
                json.dumps(anchor_doc), encoding="utf-8"
            )

            ok_res = ngc_audit.audit_phase4_anchors(root)
            self.assertEqual(ok_res["status"], "checked")
            self.assertEqual(ok_res["violations"], [])
            self.assertEqual(ok_res["checked_count"], 4)

            # Inject an unverified/non-entry address into Verified transition & offset
            anchor_doc["state_machine_transitions"][0]["handler_addr"] = "0x8019F84C"
            (re_dir / "re_anchors_phase4_gameplay.json").write_text(
                json.dumps(anchor_doc), encoding="utf-8"
            )
            bad_res = ngc_audit.audit_phase4_anchors(root)
            self.assertEqual(bad_res["status"], "failed")
            self.assertEqual(len(bad_res["violations"]), 1)
            self.assertEqual(bad_res["violations"][0]["address"], "0x8019F84C")

    def test_10_mcp_regression_stage1_vfx_helpers(self) -> None:
        if hasattr(vj_mcp_regression, "validate_ortho_bounds_for_aspect"):
            res16 = vj_mcp_regression.validate_ortho_bounds_for_aspect(
                {"ortho_left": -106.6667, "ortho_right": 746.6667},
                "16:9",
            )
            self.assertTrue(res16["ok"])
            with self.assertRaises(RuntimeError):
                vj_mcp_regression.validate_ortho_bounds_for_aspect(
                    {"ortho_left": 0.0, "ortho_right": 640.0},
                    "16:9",
                )
        if hasattr(vj_mcp_regression, "parse_be_f32_from_u32"):
            raw = struct.unpack(">I", struct.pack(">f", 45.0))[0]
            self.assertAlmostEqual(vj_mcp_regression.parse_be_f32_from_u32(raw), 45.0, places=4)


if __name__ == "__main__":
    unittest.main()

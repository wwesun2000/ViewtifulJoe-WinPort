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

import vj_v10_six_pillar_live_driver as drv


class TestVjV10SixPillarLiveDriver(unittest.TestCase):
    def test_gap1_boot_transition_accepts_title_difficulty_or_stage1(self) -> None:
        self.assertTrue(drv.vj_v10_is_boot_transition_reached(0x05000000, 0.0))
        self.assertTrue(drv.vj_v10_is_boot_transition_reached(0x06030001, 0.0))
        self.assertTrue(drv.vj_v10_is_boot_transition_reached(0x00000000, 48.5))
        self.assertFalse(drv.vj_v10_is_boot_transition_reached(0x00000000, 20.0))

    def test_gap2_forest_combat_bitmask_accepts_8000_and_0300(self) -> None:
        self.assertTrue(drv.vj_v10_is_forest_combat_bitmask(0x00008000))
        self.assertTrue(drv.vj_v10_is_forest_combat_bitmask(0x00200300))
        self.assertTrue(drv.vj_v10_is_forest_combat_bitmask(0x00108000))
        self.assertFalse(drv.vj_v10_is_forest_combat_bitmask(0x00200200))

    def test_full_six_pillar_mock_run_passes_and_emits_gate_compatible_json(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            out_dir = Path(tmp) / "qa"
            client = drv.VjV10MockMcpClient(
                skip_title_to_stage1=True,
                combat_vfx_mask=0x00008000,
                enable_vwatch_delta=True,
            )
            cfg = drv.VjV10DriverConfig(
                backend="vulkan",
                aspect="16:9",
                out_dir=out_dir,
                arena_rounds=14,
                post_arena_jumps=10,
                evidence_source="live_mcp_stdio",
            )
            ev = drv.vj_v10_run_six_pillar_driver(client, cfg)
            self.assertTrue(ev["all_six_passed"])
            self.assertEqual(ev["passed_pillars"], 6)
            self.assertGreaterEqual(ev["pillars"]["live_forest_combat_and_x03_arena"]["frame_delta"], 200)
            ev_file = out_dir / "v10_six_pillar_evidence.json"
            self.assertTrue(ev_file.is_file())
            parsed = json.loads(ev_file.read_text(encoding="utf-8"))
            for key in drv.VJV10_SIX_PILLARS:
                self.assertIn(key, parsed["pillars"])
                self.assertTrue(parsed["pillars"][key]["passed"])
                self.assertEqual(parsed["pillars"][key]["source"], "live_mcp_stdio")

    def test_gap3_vwatch_never_forges_pass_when_no_delta(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            client = drv.VjV10MockMcpClient(enable_vwatch_delta=False)
            cfg = drv.VjV10DriverConfig(
                backend="d3d11",
                aspect="21:9",
                out_dir=Path(tmp) / "qa_fail",
                arena_rounds=14,
                post_arena_jumps=10,
                evidence_source="mock_self_test",
            )
            ev = drv.vj_v10_run_six_pillar_driver(client, cfg)
            self.assertFalse(ev["pillars"]["vwatch_transformation_and_vfx"]["passed"])
            self.assertFalse(ev["all_six_passed"])

    def test_blank_screenshots_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            client = drv.VjV10MockMcpClient(blank_screenshots=True)
            cfg = drv.VjV10DriverConfig(
                backend="vulkan",
                aspect="16:9",
                out_dir=Path(tmp) / "qa_blank",
                evidence_source="mock_self_test",
            )
            ev = drv.vj_v10_run_six_pillar_driver(client, cfg)
            self.assertFalse(ev["pillars"]["boot_and_progressive_scan_l10n"]["passed"])
            self.assertFalse(ev["pillars"]["dual_backend_widescreen_seam_parity"]["passed"])

    def test_seam_detector_catches_4_3_pillar_step(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            p = Path(tmp) / "pillar.png"
            w, h = 160, 90
            pillar_w = int(round((w - (h * 4.0 / 3.0)) / 2.0))
            buf = bytearray(w * h * 3)
            for y in range(h):
                for x in range(w):
                    off = (y * w + x) * 3
                    if pillar_w <= x < (w - pillar_w):
                        buf[off] = 220
                        buf[off + 1] = 200
                        buf[off + 2] = 180
                    else:
                        buf[off] = 0
                        buf[off + 1] = 0
                        buf[off + 2] = 0
            drv.vj_v10_encode_png_rgb(p, w, h, bytes(buf))
            m = drv.vj_v10_analyze_frame_image(p)
            self.assertFalse(m.seam_ok)
            self.assertGreater(m.left_seam_delta, drv.VJV10_MAX_SEAM_DELTA)

    def test_cli_mock_self_test(self) -> None:
        self.assertEqual(drv.main(["--mock-self-test"]), 0)


if __name__ == "__main__":
    unittest.main()

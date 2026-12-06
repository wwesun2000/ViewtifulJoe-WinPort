#!/usr/bin/env python3
"""Unit tests for VjV14 Coordinate-Tracked Stage 1 x03 Combat & V-Watch Driver."""
from __future__ import annotations

import dataclasses
import json
import struct
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from tools.vj_v14_tracked_combat_vwatch_driver import (  # noqa: E402
    VJV14_BIT_VFX_MACH,
    VJV14_BIT_VFX_SLOW,
    VJV14_BIT_VFX_ZOOM,
    VJV14_BTN_DOWN,
    VJV14_BTN_UP,
    VJV14_BTN_X,
    VJV14_BTN_Y,
    VjV14AddressProfile,
    VjV14DriverConfig,
    VjV14EnemyState,
    VjV14MockMcpClient,
    VjV14TrackedCombatStateMachine,
    VjV14TrackedSnapshot,
    vj_v14_decode_be_f32,
    vj_v14_decode_be_u32,
    vj_v14_decode_bmp_rgb,
    vj_v14_decode_png_rgb,
    vj_v14_encode_rgb_png,
    vj_v14_read_tracked_snapshot,
    vj_v14_run_aspect,
    vj_v14_run_mock_self_test,
    vj_v14_verify_audio_soft_limiter,
)


class TestVjV14TrackedCombatVWatchDriver(unittest.TestCase):
    def test_big_endian_decoders_and_nan_guard(self) -> None:
        self.assertAlmostEqual(vj_v14_decode_be_f32(struct.pack(">f", 12.5)), 12.5, places=4)
        self.assertEqual(vj_v14_decode_be_u32(struct.pack(">I", 0x12345678)), 0x12345678)
        self.assertEqual(vj_v14_decode_be_f32(struct.pack(">f", float("nan"))), 0.0)
        with self.assertRaises(ValueError):
            vj_v14_decode_be_u32(b"\x00\x01")

    def test_address_profile_json_load_and_validation(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            prof_path = Path(tmp) / "profile.json"
            prof_path.write_text(
                json.dumps(
                    {
                        "profile_name": "stage1_x03_test",
                        "enabled": True,
                        "joe_x_addr": "0x80400000",
                        "joe_y_addr": "0x80400004",
                        "arena_lock_addr": "0x80400010",
                        "enemy_array_base": "0x80400100",
                        "enemy_stride": 16,
                        "enemy_max_count": 4,
                    }
                ),
                encoding="utf-8",
            )
            prof = VjV14AddressProfile.load_json(prof_path)
            self.assertEqual(prof.joe_x_addr, 0x80400000)
            self.assertEqual(prof.enemy_max_count, 4)

        with self.assertRaises(ValueError):
            VjV14AddressProfile.from_dict({"enabled": True, "joe_x_addr": "0x70000000"})

    def test_state_machine_seek_dodge_combo_and_advance(self) -> None:
        prof = VjV14MockMcpClient.MOCK_PROFILE
        sm = VjV14TrackedCombatStateMachine(prof, step_frames=8)

        # Far from enemy -> SEEK_ENEMY right
        snap_far = VjV14TrackedSnapshot(
            tracking_mode="memory_tracked",
            guest_frames=100,
            joe_x=0.0,
            joe_y=0.0,
            joe_hp=100,
            arena_locked=True,
            remaining_enemies=1,
            enemies=[VjV14EnemyState(0, True, 10.0, 0.0, 2)],
            vwatch_unlocked=False,
            vfx_flags=0,
        )
        act1 = sm.decide_next_action(snap_far)
        self.assertEqual(act1.state, "SEEK_ENEMY")
        self.assertGreater(act1.stick_x, 0.0)

        # Within strike range -> DODGE_AND_STUN (UP), then COMBO_BURST (Y, X), then DODGE_AND_STUN (DOWN)
        snap_close = dataclasses.replace(snap_far, joe_x=9.0)
        act2 = sm.decide_next_action(snap_close)
        self.assertEqual(act2.state, "DODGE_AND_STUN")
        self.assertEqual(act2.buttons, VJV14_BTN_UP)

        act3 = sm.decide_next_action(snap_close)
        self.assertEqual(act3.state, "COMBO_BURST")
        self.assertEqual(act3.buttons, VJV14_BTN_Y)

        act4 = sm.decide_next_action(snap_close)
        self.assertEqual(act4.state, "COMBO_BURST")
        self.assertEqual(act4.buttons, VJV14_BTN_X)

        act5 = sm.decide_next_action(snap_close)
        self.assertEqual(act5.state, "DODGE_AND_STUN")
        self.assertEqual(act5.buttons, VJV14_BTN_DOWN)

        # Arena cleared -> ADVANCE_TO_CAPTAIN_BLUE
        snap_clear = dataclasses.replace(snap_close, arena_locked=False, remaining_enemies=0, enemies=[])
        act6 = sm.decide_next_action(snap_clear)
        self.assertEqual(act6.state, "ADVANCE_TO_CAPTAIN_BLUE")
        self.assertTrue(sm.arena_cleared)
        self.assertGreater(act6.stick_x, 0.0)

    def test_missing_memory_does_not_infer_arena_clear(self) -> None:
        client = VjV14MockMcpClient(aspect="16:9", fail_read_mem=True)
        snap = vj_v14_read_tracked_snapshot(client, VjV14MockMcpClient.MOCK_PROFILE)
        self.assertEqual(snap.tracking_mode, "heuristic_fallback")
        self.assertIsNone(snap.arena_locked)
        self.assertIsNone(snap.remaining_enemies)
        sm = VjV14TrackedCombatStateMachine(client.MOCK_PROFILE)
        sm.decide_next_action(snap)
        self.assertFalse(sm.arena_cleared)

    def test_large_enemy_array_uses_mcp_range_chunks(self) -> None:
        class RangeClient(VjV14MockMcpClient):
            def __init__(self) -> None:
                super().__init__()
                self.ranges: list[tuple[int, int]] = []

            def call_tool(self, name, arguments=None):
                if name == "read_be_range":
                    address = int(arguments["address"], 0)
                    length = arguments["length"]
                    self.ranges.append((address, length))
                    entry = struct.pack(">IffI", 1, 2.0, 3.0, 4)
                    return {"ok": True, "length": length, "hex": (entry * (length // 16)).hex()}
                return super().call_tool(name, arguments)

        client = RangeClient()
        profile = dataclasses.replace(client.MOCK_PROFILE, enemy_max_count=17)
        snap = vj_v14_read_tracked_snapshot(client, profile)
        self.assertEqual(client.ranges, [(profile.enemy_array_base, 256), (profile.enemy_array_base + 256, 16)])
        self.assertEqual(snap.enemies[-1], VjV14EnemyState(16, True, 2.0, 3.0, 4))

    def test_combat_budget_does_not_borrow_advance_steps(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            client = VjV14MockMcpClient()
            config = VjV14DriverConfig(out_dir=Path(tmp), addr_profile=client.MOCK_PROFILE,
                                      max_combat_steps=1, max_advance_steps=40)
            result = vj_v14_run_aspect(client, config, "16:9")
            self.assertFalse(result["arena_cleared"])
            self.assertEqual(result["guest_frames_delta"], 10)
            self.assertEqual(result["vwatch_vfx"]["probes"], {})

    def test_bmp_and_png_roundtrip(self) -> None:
        w, h = 7, 4
        rgb = bytes((x * 31 + y * 29 + c * 67) & 0xFF for y in range(h) for x in range(w) for c in range(3))
        png = vj_v14_encode_rgb_png(w, h, rgb)
        dw, dh, drgb = vj_v14_decode_png_rgb(png)
        self.assertEqual((dw, dh, drgb), (w, h, rgb))

        # Construct a minimal 24-bit bottom-up BMP
        row_stride = (w * 3 + 3) & ~3
        pixel_data = bytearray(row_stride * h)
        for y in range(h):
            src_y = h - 1 - y
            for x in range(w):
                src_i = (src_y * w + x) * 3
                dst_i = y * row_stride + x * 3
                pixel_data[dst_i] = rgb[src_i + 2]
                pixel_data[dst_i + 1] = rgb[src_i + 1]
                pixel_data[dst_i + 2] = rgb[src_i]
        file_size = 54 + len(pixel_data)
        bmp_hdr = struct.pack("<2sIHHI", b"BM", file_size, 0, 0, 54)
        dib_hdr = struct.pack("<IiiHHIIiiII", 40, w, h, 1, 24, 0, len(pixel_data), 2835, 2835, 0, 0)
        bw, bh, brgb = vj_v14_decode_bmp_rgb(bmp_hdr + dib_hdr + bytes(pixel_data))
        self.assertEqual((bw, bh, brgb), (w, h, rgb))
        with self.assertRaisesRegex(ValueError, "Truncated"):
            vj_v14_decode_bmp_rgb((bmp_hdr + dib_hdr + pixel_data)[:-1])

        # Top-down 32-bit Windows BMP with explicit BGR masks.
        pixels = bytes((9, 8, 7, 255, 6, 5, 4, 255))
        bmp_hdr = struct.pack("<2sIHHI", b"BM", 66 + len(pixels), 0, 0, 66)
        dib_hdr = struct.pack("<IiiHHIIiiII", 40, 1, -2, 1, 32, 3, len(pixels), 0, 0, 0, 0)
        masks = struct.pack("<III", 0xFF0000, 0xFF00, 0xFF)
        self.assertEqual(vj_v14_decode_bmp_rgb(bmp_hdr + dib_hdr + masks + pixels),
                         (1, 2, bytes((7, 8, 9, 4, 5, 6))))

    def test_audio_soft_limiter_contract(self) -> None:
        ok = vj_v14_verify_audio_soft_limiter(
            {"ax_nonzero_samples": 1000, "clipped_samples": 0, "peak_abs": 0.99, "soft_limiter_verified": True}
        )
        self.assertTrue(ok["passed"])
        clipped = vj_v14_verify_audio_soft_limiter(
            {"ax_nonzero_samples": 1000, "clipped_samples": 5, "peak_abs": 1.0, "soft_limiter_verified": True}
        )
        self.assertFalse(clipped["passed"])

    def test_mock_self_test_end_to_end(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            out_dir = Path(tmp) / "v14_out"
            report = vj_v14_run_mock_self_test(out_dir=out_dir)
            self.assertEqual(report["verdict"], "PASS")
            self.assertEqual(report["d3d11_status"], "FROZEN_BY_DEC051")
            self.assertEqual(report["evidence_source"], "mock_self_test")
            self.assertEqual(len(report["runs"]), 2)
            for run in report["runs"]:
                self.assertEqual(run["verdict"], "PASS")
                self.assertTrue(run["arena_cleared"])
                self.assertTrue(run["vwatch_unlocked"])
                self.assertIn("memory_tracked", run["tracking_modes_seen"])
                probes = run["vwatch_vfx"]["probes"]
                for k in ("slow", "mach", "zoom"):
                    self.assertTrue(probes[k]["transition_ok"])
                    self.assertTrue(Path(probes[k]["png_path"]).is_file())
            self.assertTrue((out_dir / "v14_tracked_vwatch_report.json").is_file())
            self.assertTrue((out_dir / "v14_tracked_vwatch_report.md").is_file())


if __name__ == "__main__":
    unittest.main()

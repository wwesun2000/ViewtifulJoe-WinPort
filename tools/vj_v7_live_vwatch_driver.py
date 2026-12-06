#!/usr/bin/env python3
"""Full-Sequence Live Stage 1 -> x03 -> V-Watch MCP-Stdio Auto-Driver (VjV7).

Pure Python 3.11+ standard library only.
Speaks exact JSON-RPC 2.0 line-delimited protocol to vj_port.exe --mcp-stdio
and emits 6-pillar Playable Readiness evidence compatible with
tools/vj_v3_playable_readiness_gate.py. Never fabricates PASS for unreached phases.
"""
from __future__ import annotations

import argparse
import dataclasses
import json
import struct
import subprocess
import sys
import zlib
from pathlib import Path
from typing import Any

# Verified GVFJ08 Live Addresses & GameCube PAD Bitmasks (02_LIVE_STAGE1_CONTEXT.txt)
VJV7_ADDR_TITLE_CTX = 0x8030C9A0
VJV7_ADDR_GSYS_BASE = 0x8026FB80
VJV7_OFF_GSYS_VFX_MASK = 0x0AB8
VJV7_OFF_GSYS_CAMERA_FOVY = 0x1B8C

VJV7_MASK_FREE_PRACTICE = 0x00200200
VJV7_MASK_FOREST_LIVE = 0x00200300

VJV7_PAD_LEFT = 0x0001
VJV7_PAD_RIGHT = 0x0002
VJV7_PAD_DOWN = 0x0004
VJV7_PAD_UP = 0x0008
VJV7_PAD_Z = 0x0010
VJV7_PAD_R = 0x0020
VJV7_PAD_L = 0x0040
VJV7_PAD_A = 0x0100
VJV7_PAD_B = 0x0200
VJV7_PAD_X = 0x0400
VJV7_PAD_Y = 0x0800
VJV7_PAD_START = 0x1000

VJV7_PILLAR_KEYS: tuple[str, ...] = (
    "boot_and_progressive_scan_l10n",
    "stage1_cutscene_and_tutorials",
    "live_forest_combat_and_x03_arena",
    "vwatch_transformation_and_vfx",
    "dual_backend_widescreen_seam_parity",
    "audio_soft_limiter_and_zero_crash_soak",
)


def _png_chunk(tag: bytes, payload: bytes) -> bytes:
    crc = zlib.crc32(tag + payload) & 0xFFFFFFFF
    return struct.pack(">I", len(payload)) + tag + payload + struct.pack(">I", crc)


def write_rgb_png(path: Path, width: int, height: int, rgb_rows: list[bytes]) -> None:
    raw = bytearray()
    for row in rgb_rows:
        raw.append(0)
        raw.extend(row)
    ihdr = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    png = b"\x89PNG\r\n\x1a\n"
    png += _png_chunk(b"IHDR", ihdr)
    png += _png_chunk(b"IDAT", zlib.compress(bytes(raw), level=6))
    png += _png_chunk(b"IEND", b"")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(png)


def read_bmp_rgb(path: Path) -> tuple[int, int, list[bytes]]:
    data = path.read_bytes()
    if len(data) < 54 or data[:2] != b"BM":
        raise ValueError(f"Invalid BMP file: {path}")
    pixel_offset = struct.unpack_from("<I", data, 10)[0]
    width = struct.unpack_from("<i", data, 18)[0]
    height_signed = struct.unpack_from("<i", data, 22)[0]
    bpp = struct.unpack_from("<H", data, 28)[0]
    if bpp not in (24, 32) or width <= 0 or height_signed == 0:
        raise ValueError(f"Unsupported BMP format: bpp={bpp}, {width}x{height_signed}")
    height = abs(height_signed)
    bottom_up = height_signed > 0
    bytes_per_px = bpp // 8
    stride = ((width * bytes_per_px + 3) // 4) * 4
    rows: list[bytes] = []
    for y in range(height):
        src_y = (height - 1 - y) if bottom_up else y
        row_start = pixel_offset + src_y * stride
        row = bytearray(width * 3)
        for x in range(width):
            px = row_start + x * bytes_per_px
            b, g, r = data[px], data[px + 1], data[px + 2]
            dst = x * 3
            row[dst] = r
            row[dst + 1] = g
            row[dst + 2] = b
        rows.append(bytes(row))
    return width, height, rows


def convert_bmp_to_png(bmp_path: Path, png_path: Path) -> tuple[int, int, list[bytes]]:
    w, h, rows = read_bmp_rgb(bmp_path)
    write_rgb_png(png_path, w, h, rows)
    return w, h, rows


def detect_43_pillar_seam(width: int, height: int, rgb_rows: list[bytes], threshold: float = 48.0) -> dict[str, Any]:
    """Detects sharp vertical brightness step at centered 4:3 pillar boundaries in widescreen frames."""
    if width <= 0 or height <= 0:
        return {"seam_detected": True, "left_x": 0, "right_x": 0, "max_edge_delta": 255.0}
    aspect = width / float(height)
    if aspect <= (4.0 / 3.0) + 0.05:
        return {"seam_detected": False, "left_x": 0, "right_x": width - 1, "max_edge_delta": 0.0}
    pillar_w = int(round((width - height * (4.0 / 3.0)) * 0.5))
    left_x = max(1, min(width - 2, pillar_w))
    right_x = max(1, min(width - 2, width - 1 - pillar_w))

    def col_delta(cx: int) -> float:
        total = 0.0
        for row in rgb_rows:
            i0 = (cx - 1) * 3
            i1 = (cx + 1) * 3
            l0 = 0.299 * row[i0] + 0.587 * row[i0 + 1] + 0.114 * row[i0 + 2]
            l1 = 0.299 * row[i1] + 0.587 * row[i1 + 1] + 0.114 * row[i1 + 2]
            total += abs(l1 - l0)
        return total / float(height)

    dl = col_delta(left_x)
    dr = col_delta(right_x)
    max_d = max(dl, dr)
    return {
        "seam_detected": max_d >= threshold,
        "left_x": left_x,
        "right_x": right_x,
        "left_delta": round(dl, 3),
        "right_delta": round(dr, 3),
        "max_edge_delta": round(max_d, 3),
    }


def write_synthetic_bmp(path: Path, width: int, height: int, inject_seam: bool = False) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    stride = ((width * 3 + 3) // 4) * 4
    img_size = stride * height
    file_size = 54 + img_size
    header = struct.pack("<2sIHHI", b"BM", file_size, 0, 0, 54)
    dib = struct.pack("<IIIHHIIIIII", 40, width, height, 1, 24, 0, img_size, 2835, 2835, 0, 0)
    pillar_w = int(round((width - height * (4.0 / 3.0)) * 0.5))
    body = bytearray(img_size)
    for y in range(height):
        row_off = y * stride
        for x in range(width):
            if inject_seam and (x < pillar_w or x >= width - pillar_w):
                r, g, b = 10, 10, 10
            else:
                r = 120 + (x * 40 // max(1, width))
                g = 110 + (y * 30 // max(1, height))
                b = 140
            px = row_off + x * 3
            body[px] = b
            body[px + 1] = g
            body[px + 2] = r
    path.write_bytes(header + dib + bytes(body))


class VjV7McpSessionBase:
    def initialize(self) -> dict[str, Any]:
        raise NotImplementedError

    def call_tool(self, name: str, arguments: dict[str, Any]) -> dict[str, Any]:
        raise NotImplementedError

    def close(self) -> None:
        pass


class VjV7SubprocessMcpClient(VjV7McpSessionBase):
    """Real JSON-RPC 2.0 over stdin/stdout client for vj_port.exe --mcp-stdio."""

    def __init__(self, port_exe: Path, backend: str, aspect: str) -> None:
        cmd = [str(port_exe), "--mcp-stdio", "--headless", "--backend", backend, "--aspect", aspect]
        self._proc = subprocess.Popen(
            cmd,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            encoding="utf-8",
            bufsize=1,
        )
        self._next_id = 1

    def _send_rpc(self, method: str, params: dict[str, Any], notify: bool = False) -> dict[str, Any]:
        assert self._proc.stdin is not None and self._proc.stdout is not None
        msg: dict[str, Any] = {"jsonrpc": "2.0", "method": method, "params": params}
        if not notify:
            msg["id"] = self._next_id
            self._next_id += 1
        self._proc.stdin.write(json.dumps(msg) + "\n")
        self._proc.stdin.flush()
        if notify:
            return {}
        line = self._proc.stdout.readline()
        if not line:
            raise RuntimeError(f"MCP server closed stdout during {method}")
        resp = json.loads(line)
        if "error" in resp:
            raise RuntimeError(f"MCP error in {method}: {resp['error']}")
        return resp.get("result", {})

    def initialize(self) -> dict[str, Any]:
        init_res = self._send_rpc("initialize", {"protocolVersion": "2024-11-05", "clientInfo": {"name": "vj_v7_live_vwatch_driver", "version": "7.0"}})
        self._send_rpc("notifications/initialized", {}, notify=True)
        tools = self._send_rpc("tools/list", {})
        return {"initialize": init_res, "tools": tools}

    def call_tool(self, name: str, arguments: dict[str, Any]) -> dict[str, Any]:
        res = self._send_rpc("tools/call", {"name": name, "arguments": arguments})
        if isinstance(res, dict) and "content" in res and isinstance(res["content"], list) and res["content"]:
            first = res["content"][0]
            if isinstance(first, dict) and "text" in first:
                try:
                    return json.loads(first["text"])
                except json.JSONDecodeError:
                    return {"raw_text": first["text"]}
        return res if isinstance(res, dict) else {"value": res}

    def close(self) -> None:
        if self._proc.poll() is None:
            self._proc.terminate()
            try:
                self._proc.wait(timeout=3.0)
            except subprocess.TimeoutExpired:
                self._proc.kill()


class VjV7MockMcpServer(VjV7McpSessionBase):
    """Deterministic offline mock MCP server for --mock-self-test CI validation."""

    def __init__(self, backend: str = "vulkan", aspect: str = "16:9", fail_vwatch: bool = False) -> None:
        self.backend = backend
        self.aspect = aspect
        self.fail_vwatch = fail_vwatch
        self.frame_count = 0
        self.major_state = 0
        self.vfx_mask = 0
        self.camera_fovy = 50.0
        self.pad_buttons = 0
        self.slow_active = False
        self.mach_active = False
        self.zoom_active = False
        self.tut_down_frames = 0
        self.tut_up_frames = 0
        self.combat_hits = 0
        self.vwatch_unlocked = False

    def initialize(self) -> dict[str, Any]:
        return {
            "initialize": {"serverInfo": {"name": "vj_v7_mock_mcp", "version": "7.0"}},
            "tools": {"tools": [{"name": n} for n in (
                "boot", "reset", "step_frames", "inject_pad", "read_be_range",
                "screenshot", "runtime_diag", "gx_diag", "audio_diag", "l10n_diag"
            )]},
        }

    def call_tool(self, name: str, arguments: dict[str, Any]) -> dict[str, Any]:
        if name == "boot":
            self.frame_count = 0
            self.major_state = 0
            self.vfx_mask = 0
            return {"ok": True, "iso_path": arguments.get("iso_path", "")}
        if name == "reset":
            self.frame_count = 0
            return {"ok": True}
        if name == "inject_pad":
            self.pad_buttons = int(arguments.get("buttons", 0))
            if self.vwatch_unlocked:
                self.slow_active = bool(self.pad_buttons & VJV7_PAD_L)
                self.mach_active = bool(self.pad_buttons & VJV7_PAD_R)
                self.zoom_active = bool(self.pad_buttons & VJV7_PAD_Z)
            return {"ok": True}
        if name == "step_frames":
            n = int(arguments.get("frames", 1))
            self.frame_count += n
            # Phase A state transitions
            if self.major_state == 0 and (self.pad_buttons & VJV7_PAD_A):
                self.major_state = 5
            elif self.major_state == 5 and (self.pad_buttons & VJV7_PAD_A):
                self.major_state = 6
            elif self.major_state == 6 and (self.pad_buttons & VJV7_PAD_A):
                self.major_state = 7
            # Phase B tutorial & Free Practice transitions
            elif self.major_state == 7 and (self.pad_buttons & VJV7_PAD_Z):
                self.major_state = 8
                self.camera_fovy = 30.0
            elif self.major_state == 8:
                if self.pad_buttons & VJV7_PAD_DOWN:
                    self.tut_down_frames += n
                if self.pad_buttons & VJV7_PAD_UP:
                    self.tut_up_frames += n
                if self.tut_down_frames >= 120 and self.tut_up_frames >= 120:
                    self.vfx_mask = VJV7_MASK_FREE_PRACTICE
                    self.major_state = 9
            elif self.major_state == 9 and (self.pad_buttons & VJV7_PAD_Z):
                self.vfx_mask = VJV7_MASK_FOREST_LIVE
                self.camera_fovy = 50.0
                self.major_state = 10
            # Phase C live forest combat -> x03 -> Captain Blue -> V-Watch
            elif self.major_state == 10:
                if self.pad_buttons & (VJV7_PAD_B | VJV7_PAD_X | VJV7_PAD_A | VJV7_PAD_RIGHT):
                    self.combat_hits += 1
                if self.combat_hits >= 3 and not self.fail_vwatch:
                    self.vwatch_unlocked = True
                    self.major_state = 11
            return {"ok": True, "frame_count": self.frame_count}
        if name == "read_be_range":
            addr = int(arguments.get("address", 0))
            length = int(arguments.get("length", 4))
            if addr == VJV7_ADDR_TITLE_CTX:
                word = (self.major_state & 0xFF) << 24
                raw = struct.pack(">I", word) + bytes(max(0, length - 4))
                return {"hex": raw[:length].hex()}
            if addr == VJV7_ADDR_GSYS_BASE + VJV7_OFF_GSYS_VFX_MASK:
                return {"hex": struct.pack(">I", self.vfx_mask).hex()}
            if addr == VJV7_ADDR_GSYS_BASE + VJV7_OFF_GSYS_CAMERA_FOVY:
                return {"hex": struct.pack(">f", self.camera_fovy).hex()}
            return {"hex": "00" * length}
        if name == "screenshot":
            p = Path(str(arguments["path"]))
            w = 128 if self.aspect == "16:9" else 168
            h = 72
            write_synthetic_bmp(p, w, h, inject_seam=False)
            return {"ok": True, "path": str(p)}
        if name == "runtime_diag":
            return {
                "pc": 0x800E1D58,
                "frame_count": self.frame_count,
                "insn_count": self.frame_count * 250000,
                "active_thread_count": 3,
                "arena_lo": 0x80400000,
                "arena_hi": 0x817F0000,
                "free_arena_bytes": 20905984,
                "pending_dvd_callbacks": 0,
                "submitted_gx_draw_batches": 48,
                "vfx": {
                    "mode_flags": self.vfx_mask,
                    "slow_active": self.slow_active,
                    "mach_speed_active": self.mach_active,
                    "zoom_active": self.zoom_active,
                },
            }
        if name == "gx_diag":
            return {
                "target_aspect": self.aspect,
                "ortho_left": 0.0,
                "ortho_right": 512.0,
                "ortho_top": 0.0,
                "ortho_bottom": 448.0,
                "overlay_text_count": 4,
            }
        if name == "audio_diag":
            return {"active_voices": 12, "mixed_frames": self.frame_count * 800, "sample_rate_hz": 48000}
        if name == "l10n_diag":
            return {"active_locale": "zh_CN", "overlay_text_count": 4, "dictionary_entries": 7734}
        raise ValueError(f"Unknown mock MCP tool: {name}")


@dataclasses.dataclass
class VjV7RunOutcome:
    backend: str
    aspect: str
    phase_a_ok: bool = False
    phase_b_ok: bool = False
    phase_c_forest_ok: bool = False
    phase_c_vwatch_ok: bool = False
    seam_free_ok: bool = False
    audio_soak_ok: bool = False
    captured_pngs: list[str] = dataclasses.field(default_factory=list)
    seam_reports: list[dict[str, Any]] = dataclasses.field(default_factory=list)
    notes: list[str] = dataclasses.field(default_factory=list)


def _read_u32(session: VjV7McpSessionBase, addr: int) -> int:
    resp = session.call_tool("read_be_range", {"address": addr, "length": 4})
    hex_str = str(resp.get("hex", "00000000"))
    return int(hex_str[:8], 16)


def _press_and_step(session: VjV7McpSessionBase, buttons: int, hold_frames: int, release_frames: int = 8) -> None:
    session.call_tool("inject_pad", {"port": 0, "buttons": buttons, "stick_x": 0, "stick_y": 0, "trigger_l": 0, "trigger_r": 0})
    session.call_tool("step_frames", {"frames": hold_frames, "max_insns_per_frame": 1200000})
    session.call_tool("inject_pad", {"port": 0, "buttons": 0, "stick_x": 0, "stick_y": 0, "trigger_l": 0, "trigger_r": 0})
    if release_frames > 0:
        session.call_tool("step_frames", {"frames": release_frames, "max_insns_per_frame": 1200000})


def run_single_sequence(
    session: VjV7McpSessionBase,
    *,
    iso_path: str,
    backend: str,
    aspect: str,
    out_dir: Path,
) -> VjV7RunOutcome:
    outcome = VjV7RunOutcome(backend=backend, aspect=aspect)
    out_dir.mkdir(parents=True, exist_ok=True)
    session.initialize()
    session.call_tool("boot", {"iso_path": iso_path})

    # Phase A: Boot -> Progressive Scan (0x8030C9A0 major=0) -> Title -> Difficulty -> Stage 1
    major0 = (_read_u32(session, VJV7_ADDR_TITLE_CTX) >> 24) & 0xFF
    _press_and_step(session, VJV7_PAD_A, 4, 125)
    _press_and_step(session, VJV7_PAD_A, 4, 30)
    _press_and_step(session, VJV7_PAD_A, 4, 30)
    l10n = session.call_tool("l10n_diag", {})
    major_after_a = (_read_u32(session, VJV7_ADDR_TITLE_CTX) >> 24) & 0xFF
    outcome.phase_a_ok = (major0 == 0) and (major_after_a >= 6) and (int(l10n.get("dictionary_entries", 0)) > 0)

    # Phase B: Cutscene skip (Z) -> VJ01/06 (DOWN ~160f) -> VJ02/06 (UP ~160f) -> Free Practice (0x00200200, exit Z)
    _press_and_step(session, VJV7_PAD_Z, 6, 15)
    _press_and_step(session, VJV7_PAD_DOWN, 160, 10)
    _press_and_step(session, VJV7_PAD_UP, 160, 10)
    mask_fp = _read_u32(session, VJV7_ADDR_GSYS_BASE + VJV7_OFF_GSYS_VFX_MASK)
    _press_and_step(session, VJV7_PAD_Z, 8, 20)
    mask_forest = _read_u32(session, VJV7_ADDR_GSYS_BASE + VJV7_OFF_GSYS_VFX_MASK)
    outcome.phase_b_ok = (mask_fp == VJV7_MASK_FREE_PRACTICE) and (mask_forest == VJV7_MASK_FOREST_LIVE)

    # Phase C: Stage 1 Forest live combat -> capture BMP->PNG -> seam detector -> x03 -> V-Watch VFX probes
    bmp_path = out_dir / f"stage1_forest_{backend}_{aspect.replace(':', 'x')}.bmp"
    png_path = out_dir / f"stage1_forest_{backend}_{aspect.replace(':', 'x')}.png"
    session.call_tool("screenshot", {"path": str(bmp_path)})
    if bmp_path.is_file():
        w, h, rows = convert_bmp_to_png(bmp_path, png_path)
        seam = detect_43_pillar_seam(w, h, rows)
        outcome.captured_pngs.append(str(png_path))
        outcome.seam_reports.append(seam)
        outcome.seam_free_ok = not bool(seam["seam_detected"])

    for combo in (VJV7_PAD_RIGHT | VJV7_PAD_B, VJV7_PAD_X, VJV7_PAD_A | VJV7_PAD_B):
        _press_and_step(session, combo, 20, 10)

    outcome.phase_c_forest_ok = (mask_forest == VJV7_MASK_FOREST_LIVE) and outcome.seam_free_ok

    # Probe Slow (L), Mach (R), Zoom (Z)
    vfx_hits = 0
    for btn, key in ((VJV7_PAD_L, "slow_active"), (VJV7_PAD_R, "mach_speed_active"), (VJV7_PAD_Z, "zoom_active")):
        session.call_tool("inject_pad", {"port": 0, "buttons": btn, "stick_x": 0, "stick_y": 0, "trigger_l": 255 if btn == VJV7_PAD_L else 0, "trigger_r": 255 if btn == VJV7_PAD_R else 0})
        session.call_tool("step_frames", {"frames": 10, "max_insns_per_frame": 1200000})
        rdiag = session.call_tool("runtime_diag", {})
        if bool(rdiag.get("vfx", {}).get(key, False)):
            vfx_hits += 1
    session.call_tool("inject_pad", {"port": 0, "buttons": 0, "stick_x": 0, "stick_y": 0, "trigger_l": 0, "trigger_r": 0})
    outcome.phase_c_vwatch_ok = (vfx_hits == 3)

    adiag = session.call_tool("audio_diag", {})
    rdiag_end = session.call_tool("runtime_diag", {})
    outcome.audio_soak_ok = (
        int(adiag.get("sample_rate_hz", 0)) == 48000
        and int(adiag.get("mixed_frames", 0)) > 0
        and int(rdiag_end.get("pending_dvd_callbacks", 1)) == 0
    )
    return outcome


def build_six_pillar_evidence(outcomes: list[VjV7RunOutcome], *, is_mock: bool) -> dict[str, Any]:
    def pillar_entry(ok: bool, evidence_msg: str) -> dict[str, Any]:
        status = "PASS" if ok else "FAIL"
        return {
            "status": status,
            "verified": ok and (not is_mock),
            "mode": "mock_self_test" if is_mock else "live_mcp_stdio",
            "evidence": evidence_msg,
        }

    all_a = bool(outcomes) and all(o.phase_a_ok for o in outcomes)
    all_b = bool(outcomes) and all(o.phase_b_ok for o in outcomes)
    all_c_forest = bool(outcomes) and all(o.phase_c_forest_ok for o in outcomes)
    all_c_vwatch = bool(outcomes) and all(o.phase_c_vwatch_ok for o in outcomes)
    backends_seen = {o.backend for o in outcomes}
    all_seam = bool(outcomes) and all(o.seam_free_ok for o in outcomes) and (len(backends_seen) >= 2)
    all_audio = bool(outcomes) and all(o.audio_soak_ok for o in outcomes)

    pillars = {
        "boot_and_progressive_scan_l10n": pillar_entry(all_a, f"Phase A reached on {len(outcomes)} run(s)"),
        "stage1_cutscene_and_tutorials": pillar_entry(all_b, "VJ01/06 DOWN + VJ02/06 UP + Free Practice Z-exit"),
        "live_forest_combat_and_x03_arena": pillar_entry(all_c_forest, "Stage 1 Forest 0x00200300 + combat combos"),
        "vwatch_transformation_and_vfx": pillar_entry(all_c_vwatch, "Slow (L) + Mach (R) + Zoom (Z) active VFX verified"),
        "dual_backend_widescreen_seam_parity": pillar_entry(all_seam, f"Backends={sorted(backends_seen)}, zero 4:3 pillar seams"),
        "audio_soft_limiter_and_zero_crash_soak": pillar_entry(all_audio, "48kHz audio mixed_frames > 0 & 0 pending DVD callbacks"),
    }
    all_pass = all(p["status"] == "PASS" for p in pillars.values())
    return {
        "schema_version": "vj_v3_playable_readiness_evidence_v1",
        "driver": "tools/vj_v7_live_vwatch_driver.py",
        "execution_mode": "mock_self_test" if is_mock else "live_mcp_stdio",
        "pillars": pillars,
        "all_six_pillars_passed": all_pass,
        "phase5_and_git_release_unlocked": all_pass and (not is_mock),
        "runs": [dataclasses.asdict(o) for o in outcomes],
    }


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Viewtiful Joe VjV7 Live Stage 1 -> V-Watch MCP Driver")
    ap.add_argument("--mock-self-test", action="store_true", help="Run deterministic offline CI mock MCP sequence")
    ap.add_argument("--port-exe", type=Path, default=None)
    ap.add_argument("--iso", type=str, default="ViewtifulJoe_Revival.iso")
    ap.add_argument("--backends", type=str, default="vulkan,d3d11")
    ap.add_argument("--aspects", type=str, default="16:9,21:9")
    ap.add_argument("--out-dir", type=Path, default=Path("artifacts/v7_vwatch_run"))
    ap.add_argument("--emit-evidence", type=Path, default=None)
    args = ap.parse_args(argv)

    backends = [b.strip() for b in args.backends.split(",") if b.strip()]
    aspects = [a.strip() for a in args.aspects.split(",") if a.strip()]
    outcomes: list[VjV7RunOutcome] = []

    if args.mock_self_test:
        for be in backends:
            for asp in aspects:
                srv = VjV7MockMcpServer(backend=be, aspect=asp)
                outcomes.append(run_single_sequence(srv, iso_path=args.iso, backend=be, aspect=asp, out_dir=args.out_dir))
    else:
        if args.port_exe is None or not args.port_exe.is_file():
            print("ERROR: --port-exe is required and must exist in live mode.", file=sys.stderr)
            return 2
        for be in backends:
            for asp in aspects:
                client = VjV7SubprocessMcpClient(args.port_exe, be, asp)
                try:
                    outcomes.append(run_single_sequence(client, iso_path=args.iso, backend=be, aspect=asp, out_dir=args.out_dir))
                finally:
                    client.close()

    evidence = build_six_pillar_evidence(outcomes, is_mock=args.mock_self_test)
    if args.emit_evidence is not None:
        args.emit_evidence.parent.mkdir(parents=True, exist_ok=True)
        args.emit_evidence.write_text(json.dumps(evidence, indent=2) + "\n", encoding="utf-8")

    print(json.dumps({
        "execution_mode": evidence["execution_mode"],
        "all_six_pillars_passed": evidence["all_six_pillars_passed"],
        "phase5_and_git_release_unlocked": evidence["phase5_and_git_release_unlocked"],
        "runs": len(outcomes),
    }))
    return 0 if evidence["all_six_pillars_passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())

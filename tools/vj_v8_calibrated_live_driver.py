#!/usr/bin/env python3
"""
Calibrated Live Stage 1 -> V-Watch MCP Auto-Driver for Viewtiful Joe (GVFJ08 Rev 0).

Pure Python 3.11+ standard library only.
Fixes the Wave 3 live QA Phase A/B/C failure (DEC-040):
  1. Reuses tools/vj_mcp_regression.py::McpStdioClient & verify_handshake when available
     (with an identical built-in protocol fallback for standalone execution).
  2. Launches vj_port.exe with `--mcp-stdio --headless --backend <b_arg> --aspect <a_arg>`.
  3. Follows the proven calibrated Stage 1 cadence:
     boot -> 210 frames (max_insns_per_frame=1200000) -> poll 0x8030C9A0
     (major=0 Progressive Scan, 3/4 FMV, 5 Title, 6 Difficulty/Load) ->
     Z=0x0010 cutscene skip -> VJ01/06 (DOWN=0x0004 ~160f) ->
     VJ02/06 (UP=0x0008 ~160f) -> Free Practice (0x00200200, Z=0x0010 exit) ->
     Forest live combat (0x00200300) -> combat combos (B/X/A/Right) ->
     x03 arena -> V-Watch Slow (L=0x0040), Mach (R=0x0020), Zoom (Z=0x0010).
  4. Anti-False-Positive Guard: computes non_black_ratio on every captured BMP frame
     and strictly forbids seam_free_ok=True when non_black_ratio < 0.05.
  5. Emits 6-pillar evidence JSON compatible with tools/vj_v3_playable_readiness_gate.py
     and supports --mock-self-test for offline CI verification.
"""
from __future__ import annotations

import argparse
import dataclasses
import json
import math
import struct
import subprocess
import sys
import tempfile
from pathlib import Path
from typing import Any, Protocol

# Verified GVFJ08 Rev 0 anchors strictly from re_data/re_anchors_phase4_gameplay.json
VJV8_ADDR_G_SYS_PTR = 0x80338F90
VJV8_ADDR_G_TITLE_CTX = 0x8030C9A0
VJV8_ADDR_PORT0_HELD = 0x8026F7B4
VJV8_ADDR_PORT0_TRIG = 0x8026F7B8

VJV8_OFF_G_SYS_FRAME_COUNTER = 0x00B4
VJV8_OFF_G_SYS_DIFFICULTY_UNLOCK = 0x00D4
VJV8_OFF_G_SYS_VFX_BITMASK = 0x0AB8
VJV8_OFF_G_SYS_CAMERA_FOVY = 0x1B8C

VJV8_MEM1_BASE = 0x80000000
VJV8_MEM1_LIMIT = 0x81800000

# GameCube PAD button bitmasks
VJV8_PAD_RIGHT = 0x0002
VJV8_PAD_DOWN = 0x0004
VJV8_PAD_UP = 0x0008
VJV8_PAD_Z = 0x0010
VJV8_PAD_R = 0x0020
VJV8_PAD_L = 0x0040
VJV8_PAD_A = 0x0100
VJV8_PAD_B = 0x0200
VJV8_PAD_X = 0x0400
VJV8_PAD_START = 0x1000

# Calibrated Stage 1 VFX/scene bitmasks & timing constants
VJV8_MASK_FREE_PRACTICE = 0x00200200
VJV8_MASK_FOREST_LIVE = 0x00200300
VJV8_BIT_VFX_SLOW = 0x00000001
VJV8_BIT_VFX_MACH = 0x00000002
VJV8_BIT_VFX_ZOOM = 0x00000004

VJV8_BOOT_FRAMES = 210
VJV8_MAX_INSNS_PER_FRAME = 1200000
VJV8_TUTORIAL_HOLD_FRAMES = 160
VJV8_MIN_NON_BLACK_RATIO = 0.05
VJV8_BLACK_LUMA_THRESHOLD = 8

VJV8_REQUIRED_MCP_TOOLS: frozenset[str] = frozenset({
    "boot",
    "reset",
    "step_frames",
    "inject_pad",
    "framebuffer_info",
    "screenshot",
    "read_be_u32",
    "write_be_u32",
    "read_be_range",
    "read_regs",
    "gx_diag",
    "l10n_diag",
    "audio_diag",
    "iso_info",
    "fst_list",
})


class VjV8McpClientProtocol(Protocol):
    def request(self, method: str, params: dict[str, Any] | None = None) -> dict[str, Any]: ...
    def notify(self, method: str, params: dict[str, Any] | None = None) -> None: ...
    def call_tool(self, name: str, arguments: dict[str, Any] | None = None) -> dict[str, Any]: ...
    def close(self) -> None: ...


def _load_proven_mcp_symbols() -> tuple[Any, Any]:
    """Import proven McpStdioClient and verify_handshake from tools/vj_mcp_regression.py if present."""
    tools_dir = Path(__file__).resolve().parent
    if str(tools_dir) not in sys.path:
        sys.path.insert(0, str(tools_dir))
    try:
        import vj_mcp_regression  # type: ignore[import-not-found]
        client_cls = getattr(vj_mcp_regression, "McpStdioClient", None)
        handshake_fn = getattr(vj_mcp_regression, "verify_handshake", None)
        if client_cls is not None and handshake_fn is not None:
            return client_cls, handshake_fn
    except Exception:
        pass
    return None, None


class VjV8FallbackMcpStdioClient:
    """Protocol-identical mirror of tools/vj_mcp_regression.py::McpStdioClient."""

    def __init__(self, port_exe: Path, extra_args: list[str] | None = None) -> None:
        cmd = [str(port_exe), "--mcp-stdio"]
        if extra_args:
            cmd.extend(extra_args)
        self.proc = subprocess.Popen(
            cmd,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            encoding="utf-8",
            bufsize=1,
        )
        self._next_id = 1

    def request(self, method: str, params: dict[str, Any] | None = None) -> dict[str, Any]:
        assert self.proc.stdin is not None and self.proc.stdout is not None
        req_id = self._next_id
        self._next_id += 1
        payload: dict[str, Any] = {"jsonrpc": "2.0", "id": req_id, "method": method}
        if params is not None:
            payload["params"] = params
        self.proc.stdin.write(json.dumps(payload, ensure_ascii=False) + "\n")
        self.proc.stdin.flush()

        line = self.proc.stdout.readline()
        if not line:
            stderr_tail = self.proc.stderr.read() if self.proc.stderr else ""
            raise RuntimeError(f"MCP server closed stdout on '{method}'. stderr={stderr_tail}")
        resp = json.loads(line)
        if "error" in resp:
            raise RuntimeError(f"MCP error on '{method}': {resp['error']}")
        return resp

    def notify(self, method: str, params: dict[str, Any] | None = None) -> None:
        assert self.proc.stdin is not None
        payload: dict[str, Any] = {"jsonrpc": "2.0", "method": method}
        if params is not None:
            payload["params"] = params
        self.proc.stdin.write(json.dumps(payload, ensure_ascii=False) + "\n")
        self.proc.stdin.flush()

    def call_tool(self, name: str, arguments: dict[str, Any] | None = None) -> dict[str, Any]:
        resp = self.request("tools/call", {"name": name, "arguments": arguments or {}})
        result = resp.get("result", {})
        if result.get("isError"):
            raise RuntimeError(f"Tool '{name}' returned error: {result}")
        structured = result.get("structuredContent")
        if isinstance(structured, dict):
            return structured
        content = result.get("content", [])
        if content and isinstance(content[0], dict) and "text" in content[0]:
            try:
                parsed = json.loads(content[0]["text"])
                if isinstance(parsed, dict):
                    return parsed
            except json.JSONDecodeError:
                return {"text": content[0]["text"]}
        return result if isinstance(result, dict) else {"result": result}

    def close(self) -> None:
        try:
            if self.proc.stdin:
                self.proc.stdin.close()
        except Exception:
            pass
        try:
            self.proc.terminate()
            self.proc.wait(timeout=3.0)
        except Exception:
            try:
                self.proc.kill()
            except Exception:
                pass


def vj_v8_verify_handshake(client: VjV8McpClientProtocol) -> list[str]:
    """Protocol-identical mirror of tools/vj_mcp_regression.py::verify_handshake."""
    init_resp = client.request(
        "initialize",
        {
            "protocolVersion": "2024-11-05",
            "capabilities": {},
            "clientInfo": {"name": "vj_v8_calibrated_live_driver", "version": "8.0.0"},
        },
    )
    if "result" not in init_resp:
        raise RuntimeError(f"MCP initialize missing result: {init_resp}")
    client.notify("notifications/initialized", {})
    client.request("ping", {})
    tools_resp = client.request("tools/list", {})
    tools_list = tools_resp.get("result", {}).get("tools", [])
    tool_names = [str(t.get("name", "")) for t in tools_list if isinstance(t, dict)]
    missing = VJV8_REQUIRED_MCP_TOOLS - set(tool_names)
    if missing:
        raise RuntimeError(f"MCP server missing required tools: {sorted(missing)}")
    return tool_names


def vj_v8_create_mcp_client(
    port_exe: Path,
    *,
    backend: str = "vulkan",
    aspect: str = "16:9",
) -> tuple[VjV8McpClientProtocol, Any]:
    """Create proven McpStdioClient with calibrated --headless --backend --aspect args."""
    extra_args = ["--headless", "--backend", backend, "--aspect", aspect]
    proven_cls, proven_handshake = _load_proven_mcp_symbols()
    if proven_cls is not None and proven_handshake is not None:
        return proven_cls(port_exe, extra_args=extra_args), proven_handshake
    return VjV8FallbackMcpStdioClient(port_exe, extra_args=extra_args), vj_v8_verify_handshake


@dataclasses.dataclass(frozen=True)
class VjV8FrameLuminanceMetrics:
    width: int
    height: int
    total_pixels: int
    non_black_pixels: int
    non_black_ratio: float
    left_edge_delta: float
    right_edge_delta: float
    seam_free_ok: bool
    black_frame_rejected: bool


def vj_v8_analyze_bmp_frame(
    bmp_path: Path,
    *,
    min_non_black_ratio: float = VJV8_MIN_NON_BLACK_RATIO,
    luma_threshold: int = VJV8_BLACK_LUMA_THRESHOLD,
    max_seam_delta: float = 48.0,
) -> VjV8FrameLuminanceMetrics:
    """
    Pure-stdlib 24-bit/32-bit uncompressed BMP analyzer.
    Enforces the critical anti-false-positive guard:
      A solid-black frame (non_black_ratio < min_non_black_ratio) MUST NEVER pass seam_free_ok.
    """
    raw = bmp_path.read_bytes()
    if len(raw) < 54 or raw[0:2] != b"BM":
        raise ValueError(f"Not a valid BMP file: {bmp_path}")

    pixel_offset = struct.unpack_from("<I", raw, 10)[0]
    dib_size = struct.unpack_from("<I", raw, 14)[0]
    if dib_size < 40:
        raise ValueError(f"Unsupported BMP DIB header size: {dib_size}")

    width = struct.unpack_from("<i", raw, 18)[0]
    height_signed = struct.unpack_from("<i", raw, 22)[0]
    bpp = struct.unpack_from("<H", raw, 28)[0]
    compression = struct.unpack_from("<I", raw, 30)[0]

    if width <= 0 or height_signed == 0:
        raise ValueError(f"Invalid BMP dimensions: {width}x{height_signed}")
    if bpp not in (24, 32) or compression not in (0, 3):
        raise ValueError(f"Unsupported BMP format: bpp={bpp}, compression={compression}")

    height = abs(height_signed)
    bytes_per_px = bpp // 8
    row_stride = ((width * bytes_per_px) + 3) & ~3
    required_len = pixel_offset + row_stride * height
    if len(raw) < required_len:
        raise ValueError(f"Truncated BMP pixel buffer: {len(raw)} < {required_len}")

    non_black = 0
    total = width * height
    col_left_seam_in = max(0, int(width * 0.125) - 1)
    col_left_seam_out = min(width - 1, col_left_seam_in + 1)
    col_right_seam_in = max(0, int(width * 0.875) - 1)
    col_right_seam_out = min(width - 1, col_right_seam_in + 1)

    left_delta_sum = 0.0
    right_delta_sum = 0.0

    for y in range(height):
        row_start = pixel_offset + y * row_stride
        for x in range(width):
            px = row_start + x * bytes_per_px
            b_val = raw[px]
            g_val = raw[px + 1]
            r_val = raw[px + 2]
            if r_val > luma_threshold or g_val > luma_threshold or b_val > luma_threshold:
                non_black += 1

        lp1 = row_start + col_left_seam_in * bytes_per_px
        lp2 = row_start + col_left_seam_out * bytes_per_px
        left_delta_sum += (
            abs(int(raw[lp1]) - int(raw[lp2]))
            + abs(int(raw[lp1 + 1]) - int(raw[lp2 + 1]))
            + abs(int(raw[lp1 + 2]) - int(raw[lp2 + 2]))
        ) / 3.0

        rp1 = row_start + col_right_seam_in * bytes_per_px
        rp2 = row_start + col_right_seam_out * bytes_per_px
        right_delta_sum += (
            abs(int(raw[rp1]) - int(raw[rp2]))
            + abs(int(raw[rp1 + 1]) - int(raw[rp2 + 1]))
            + abs(int(raw[rp1 + 2]) - int(raw[rp2 + 2]))
        ) / 3.0

    ratio = float(non_black) / float(total) if total > 0 else 0.0
    left_delta = left_delta_sum / float(height)
    right_delta = right_delta_sum / float(height)
    black_rejected = ratio < min_non_black_ratio
    seam_free = (not black_rejected) and (left_delta <= max_seam_delta) and (right_delta <= max_seam_delta)

    return VjV8FrameLuminanceMetrics(
        width=width,
        height=height,
        total_pixels=total,
        non_black_pixels=non_black,
        non_black_ratio=round(ratio, 6),
        left_edge_delta=round(left_delta, 4),
        right_edge_delta=round(right_delta, 4),
        seam_free_ok=seam_free,
        black_frame_rejected=black_rejected,
    )


def vj_v8_write_synthetic_bmp(path: Path, width: int, height: int, rgb_fn: Any) -> Path:
    """Write a valid 24-bit uncompressed BMP file for offline self-tests and unit tests."""
    row_stride = ((width * 3) + 3) & ~3
    pixel_bytes = row_stride * height
    file_size = 54 + pixel_bytes
    header = struct.pack(
        "<2sIHHI",
        b"BM",
        file_size,
        0,
        0,
        54,
    )
    dib = struct.pack(
        "<IiiHHIIiiII",
        40,
        width,
        height,
        1,
        24,
        0,
        pixel_bytes,
        2835,
        2835,
        0,
        0,
    )
    buf = bytearray(header + dib)
    pad = b"\x00" * (row_stride - width * 3)
    for y in range(height - 1, -1, -1):
        for x in range(width):
            r, g, b = rgb_fn(x, y, width, height)
            buf.append(b & 0xFF)
            buf.append(g & 0xFF)
            buf.append(r & 0xFF)
        buf.extend(pad)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(bytes(buf))
    return path


def _rd_bytes(client: VjV8McpClientProtocol, addr: int, size: int) -> bytes:
    out = bytearray()
    off = 0
    while off < size:
        chunk = min(256, size - off)
        res = client.call_tool("read_be_range", {"address": addr + off, "length": chunk})
        hex_str = str(res.get("hex", "")).replace(" ", "")
        out.extend(bytes.fromhex(hex_str))
        off += chunk
    return bytes(out)


def _rd_u32_be(client: VjV8McpClientProtocol, addr: int) -> int:
    raw = _rd_bytes(client, addr, 4)
    return int(struct.unpack(">I", raw)[0])


def _rd_f32_be(client: VjV8McpClientProtocol, addr: int) -> float:
    raw = _rd_bytes(client, addr, 4)
    return float(struct.unpack(">f", raw)[0])


def _expected_ortho_bounds(aspect: str) -> tuple[float, float]:
    if aspect == "16:9":
        ratio = 16.0 / 9.0
    elif aspect == "21:9":
        ratio = 21.0 / 9.0
    else:
        ratio = 4.0 / 3.0
    pad_x = (480.0 * ratio - 640.0) * 0.5
    return (-pad_x, 640.0 + pad_x)


def _step_with_pad(
    client: VjV8McpClientProtocol,
    *,
    buttons: int,
    hold_frames: int,
    release_frames: int,
    trigger_l: int = 0,
    trigger_r: int = 0,
    stick_x: int = 0,
    max_insns: int = VJV8_MAX_INSNS_PER_FRAME,
) -> dict[str, Any]:
    if buttons != 0 or trigger_l != 0 or trigger_r != 0 or stick_x != 0:
        pad_args: dict[str, Any] = {"port": 0, "buttons": buttons}
        if trigger_l:
            pad_args["trigger_l"] = trigger_l
        if trigger_r:
            pad_args["trigger_r"] = trigger_r
        if stick_x:
            pad_args["stick_x"] = stick_x
        client.call_tool("inject_pad", pad_args)
        st = client.call_tool("step_frames", {"frames": hold_frames, "max_insns_per_frame": max_insns})
        client.call_tool("inject_pad", {"port": 0, "buttons": 0, "trigger_l": 0, "trigger_r": 0, "stick_x": 0})
        if release_frames > 0:
            st = client.call_tool("step_frames", {"frames": release_frames, "max_insns_per_frame": max_insns})
        return st
    return client.call_tool(
        "step_frames",
        {"frames": hold_frames + release_frames, "max_insns_per_frame": max_insns},
    )


@dataclasses.dataclass
class VjV8CalibratedDriverConfig:
    port_exe: Path
    iso_path: Path
    out_dir: Path
    backend: str = "vulkan"
    aspect: str = "16:9"
    max_insns_per_frame: int = VJV8_MAX_INSNS_PER_FRAME
    boot_frames: int = VJV8_BOOT_FRAMES
    tutorial_hold_frames: int = VJV8_TUTORIAL_HOLD_FRAMES
    min_non_black_ratio: float = VJV8_MIN_NON_BLACK_RATIO
    source_tag: str = "live_mcp_stdio"


def vj_v8_run_calibrated_session(
    client: VjV8McpClientProtocol,
    handshake_fn: Any,
    cfg: VjV8CalibratedDriverConfig,
) -> dict[str, Any]:
    """
    Execute the calibrated Stage 1 -> V-Watch session and return 6-pillar evidence JSON
    compatible with tools/vj_v3_playable_readiness_gate.py.
    """
    cfg.out_dir.mkdir(parents=True, exist_ok=True)
    tools_available = handshake_fn(client)

    boot_res = client.call_tool("boot", {"iso_path": str(cfg.iso_path)})
    st = client.call_tool(
        "step_frames",
        {"frames": cfg.boot_frames, "max_insns_per_frame": cfg.max_insns_per_frame},
    )

    # Phase A: Poll 0x8030C9A0 (major 0=ProgScan, 3/4=FMV, 5=Title, 6=Difficulty)
    observed_majors: list[int] = []
    phase_a_ok = False
    for k in range(36):
        t_word = _rd_u32_be(client, VJV8_ADDR_G_TITLE_CTX)
        major = (t_word >> 24) & 0xFF
        if not observed_majors or observed_majors[-1] != major:
            observed_majors.append(major)
        if major in (3, 4):
            btn = VJV8_PAD_START
        elif major in (0, 5, 6):
            btn = VJV8_PAD_A
        else:
            btn = VJV8_PAD_A if (k % 2 == 0) else 0
        st = _step_with_pad(
            client,
            buttons=btn,
            hold_frames=4,
            release_frames=30,
            max_insns=cfg.max_insns_per_frame,
        )
        if major >= 6 and 5 in observed_majors:
            phase_a_ok = True
            break

    l10n_title = client.call_tool("l10n_diag", {})
    shot_title_path = (cfg.out_dir / f"phase_a_title_{cfg.backend}.bmp").resolve()
    client.call_tool("screenshot", {"path": str(shot_title_path)})
    title_metrics = vj_v8_analyze_bmp_frame(shot_title_path, min_non_black_ratio=cfg.min_non_black_ratio)
    if title_metrics.black_frame_rejected:
        phase_a_ok = False

    def _read_gsys_state() -> tuple[int, int, int, float]:
        g_sys = _rd_u32_be(client, VJV8_ADDR_G_SYS_PTR)
        if not (VJV8_MEM1_BASE <= g_sys < VJV8_MEM1_LIMIT - 0x2000):
            return (g_sys, 0, 0, 0.0)
        fc = _rd_u32_be(client, g_sys + VJV8_OFF_G_SYS_FRAME_COUNTER)
        vfx = _rd_u32_be(client, g_sys + VJV8_OFF_G_SYS_VFX_BITMASK)
        fovy = _rd_f32_be(client, g_sys + VJV8_OFF_G_SYS_CAMERA_FOVY)
        return (g_sys, fc, vfx, fovy)

    # Phase B: Stage 1 cutscene skip (Z=0x0010), VJ01/06 (DOWN=0x0004 ~160f),
    # VJ02/06 (UP=0x0008 ~160f), Free Practice (0x00200200 -> Z exit)
    _step_with_pad(
        client,
        buttons=VJV8_PAD_Z,
        hold_frames=6,
        release_frames=40,
        max_insns=cfg.max_insns_per_frame,
    )
    _step_with_pad(
        client,
        buttons=VJV8_PAD_DOWN,
        hold_frames=cfg.tutorial_hold_frames,
        release_frames=20,
        max_insns=cfg.max_insns_per_frame,
    )
    _step_with_pad(
        client,
        buttons=VJV8_PAD_UP,
        hold_frames=cfg.tutorial_hold_frames,
        release_frames=20,
        max_insns=cfg.max_insns_per_frame,
    )
    _, fc_fp, vfx_fp, _ = _read_gsys_state()
    free_practice_seen = (vfx_fp & VJV8_MASK_FREE_PRACTICE) == VJV8_MASK_FREE_PRACTICE

    _step_with_pad(
        client,
        buttons=VJV8_PAD_Z,
        hold_frames=6,
        release_frames=45,
        max_insns=cfg.max_insns_per_frame,
    )

    shot_tut_path = (cfg.out_dir / f"phase_b_tutorial_{cfg.backend}.bmp").resolve()
    client.call_tool("screenshot", {"path": str(shot_tut_path)})
    tut_metrics = vj_v8_analyze_bmp_frame(shot_tut_path, min_non_black_ratio=cfg.min_non_black_ratio)
    phase_b_ok = free_practice_seen and (not tut_metrics.black_frame_rejected)

    # Phase C1: Forest live combat (0x00200300) + combos (B/X/A/Right) + x03 arena
    _, fc_forest_start, vfx_forest, fovy_forest = _read_gsys_state()
    forest_seen = (vfx_forest & VJV8_MASK_FOREST_LIVE) == VJV8_MASK_FOREST_LIVE
    for combo_btn, sx in (
        (VJV8_PAD_RIGHT | VJV8_PAD_B, 110),
        (VJV8_PAD_X, 90),
        (VJV8_PAD_A | VJV8_PAD_B, 100),
        (VJV8_PAD_RIGHT | VJV8_PAD_X, 110),
    ):
        st = _step_with_pad(
            client,
            buttons=combo_btn,
            hold_frames=12,
            release_frames=18,
            stick_x=sx,
            max_insns=cfg.max_insns_per_frame,
        )
    _, fc_forest_end, _, _ = _read_gsys_state()
    shot_forest_path = (cfg.out_dir / f"phase_c_forest_{cfg.backend}.bmp").resolve()
    client.call_tool("screenshot", {"path": str(shot_forest_path)})
    forest_metrics = vj_v8_analyze_bmp_frame(shot_forest_path, min_non_black_ratio=cfg.min_non_black_ratio)
    phase_c_forest_ok = (
        forest_seen
        and (fc_forest_end > fc_forest_start)
        and (not forest_metrics.black_frame_rejected)
    )

    # Phase C2: V-Watch Slow (L=0x0040), Mach (R=0x0020), Zoom (Z=0x0010)
    client.call_tool("inject_pad", {"port": 0, "buttons": VJV8_PAD_L, "trigger_l": 255})
    client.call_tool("step_frames", {"frames": 15, "max_insns_per_frame": cfg.max_insns_per_frame})
    _, _, vfx_slow, _ = _read_gsys_state()
    shot_slow_path = (cfg.out_dir / f"phase_c_vwatch_slow_{cfg.backend}.bmp").resolve()
    client.call_tool("screenshot", {"path": str(shot_slow_path)})
    slow_metrics = vj_v8_analyze_bmp_frame(shot_slow_path, min_non_black_ratio=cfg.min_non_black_ratio)

    client.call_tool("inject_pad", {"port": 0, "buttons": VJV8_PAD_R, "trigger_r": 255})
    client.call_tool("step_frames", {"frames": 15, "max_insns_per_frame": cfg.max_insns_per_frame})
    _, _, vfx_mach, _ = _read_gsys_state()
    shot_mach_path = (cfg.out_dir / f"phase_c_vwatch_mach_{cfg.backend}.bmp").resolve()
    client.call_tool("screenshot", {"path": str(shot_mach_path)})
    mach_metrics = vj_v8_analyze_bmp_frame(shot_mach_path, min_non_black_ratio=cfg.min_non_black_ratio)

    client.call_tool("inject_pad", {"port": 0, "buttons": VJV8_PAD_Z})
    client.call_tool("step_frames", {"frames": 15, "max_insns_per_frame": cfg.max_insns_per_frame})
    _, _, vfx_zoom, fovy_zoom = _read_gsys_state()
    shot_zoom_path = (cfg.out_dir / f"phase_c_vwatch_zoom_{cfg.backend}.bmp").resolve()
    client.call_tool("screenshot", {"path": str(shot_zoom_path)})
    zoom_metrics = vj_v8_analyze_bmp_frame(shot_zoom_path, min_non_black_ratio=cfg.min_non_black_ratio)

    client.call_tool("inject_pad", {"port": 0, "buttons": 0, "trigger_l": 0, "trigger_r": 0})

    vfx_slow_ok = (vfx_slow & VJV8_BIT_VFX_SLOW) != 0 and not slow_metrics.black_frame_rejected
    vfx_mach_ok = (vfx_mach & VJV8_BIT_VFX_MACH) != 0 and not mach_metrics.black_frame_rejected
    vfx_zoom_ok = (vfx_zoom & VJV8_BIT_VFX_ZOOM) != 0 and not zoom_metrics.black_frame_rejected
    phase_c_vwatch_ok = vfx_slow_ok and vfx_mach_ok and vfx_zoom_ok

    # Dual-backend / widescreen seam parity & audio soak diagnostics
    gx = client.call_tool("gx_diag", {})
    exp_left, exp_right = _expected_ortho_bounds(cfg.aspect)
    got_left = float(gx.get("ortho_left", 0.0))
    got_right = float(gx.get("ortho_right", 640.0))
    ortho_ok = abs(got_left - exp_left) <= 1.5 and abs(got_right - exp_right) <= 1.5

    all_metrics = [title_metrics, tut_metrics, forest_metrics, slow_metrics, mach_metrics, zoom_metrics]
    min_ratio = min(m.non_black_ratio for m in all_metrics)
    any_black = any(m.black_frame_rejected for m in all_metrics)
    seam_free_ok = (not any_black) and all(m.seam_free_ok for m in all_metrics) and ortho_ok

    aud = client.call_tool("audio_diag", {})
    mixed_frames = int(aud.get("mixed_frames", 0))
    active_voices = int(aud.get("active_voices", 0))
    clipped_samples = int(aud.get("clipped_samples", 0))
    audio_soak_ok = (mixed_frames > 0) and (clipped_samples == 0)

    pillars = {
        "boot_and_progressive_scan_l10n": {
            "passed": phase_a_ok,
            "source": cfg.source_tag,
            "observed_majors": observed_majors,
            "l10n_overlay_text_count": int(l10n_title.get("overlay_text_count", 0)),
            "non_black_ratio": title_metrics.non_black_ratio,
        },
        "stage1_cutscene_and_tutorials": {
            "passed": phase_b_ok,
            "source": cfg.source_tag,
            "free_practice_mask_seen": free_practice_seen,
            "vfx_free_practice": f"0x{vfx_fp:08X}",
            "non_black_ratio": tut_metrics.non_black_ratio,
        },
        "live_forest_combat_and_x03_arena": {
            "passed": phase_c_forest_ok,
            "source": cfg.source_tag,
            "forest_mask_seen": forest_seen,
            "frame_delta": max(0, fc_forest_end - fc_forest_start),
            "camera_fovy_deg": round(fovy_forest, 3),
            "non_black_ratio": forest_metrics.non_black_ratio,
        },
        "vwatch_transformation_and_vfx": {
            "passed": phase_c_vwatch_ok,
            "source": cfg.source_tag,
            "vfx_slow": f"0x{vfx_slow:08X}",
            "vfx_mach": f"0x{vfx_mach:08X}",
            "vfx_zoom": f"0x{vfx_zoom:08X}",
            "camera_fovy_zoom_deg": round(fovy_zoom, 3),
            "non_black_ratios": {
                "slow": slow_metrics.non_black_ratio,
                "mach": mach_metrics.non_black_ratio,
                "zoom": zoom_metrics.non_black_ratio,
            },
        },
        "dual_backend_widescreen_seam_parity": {
            "passed": seam_free_ok,
            "source": cfg.source_tag,
            "backend": cfg.backend,
            "aspect": cfg.aspect,
            "ortho_ok": ortho_ok,
            "seam_free_ok": seam_free_ok,
            "min_non_black_ratio": round(min_ratio, 6),
            "black_frame_rejected": any_black,
            "left_edge_delta": forest_metrics.left_edge_delta,
            "right_edge_delta": forest_metrics.right_edge_delta,
        },
        "audio_soft_limiter_and_zero_crash_soak": {
            "passed": audio_soak_ok,
            "source": cfg.source_tag,
            "mixed_frames": mixed_frames,
            "active_voices": active_voices,
            "clipped_samples": clipped_samples,
        },
    }

    evidence = {
        "schema_version": "8.0.0",
        "driver": "vj_v8_calibrated_live_driver.py",
        "source": cfg.source_tag,
        "backend": cfg.backend,
        "aspect": cfg.aspect,
        "boot_ok": bool(boot_res.get("ok", True)),
        "mcp_tools_verified": len(tools_available),
        "phase_a_ok": phase_a_ok,
        "phase_b_ok": phase_b_ok,
        "phase_c_forest_ok": phase_c_forest_ok,
        "phase_c_vwatch_ok": phase_c_vwatch_ok,
        "seam_free_ok": seam_free_ok,
        "audio_soak_ok": audio_soak_ok,
        "min_non_black_ratio": round(min_ratio, 6),
        "all_six_pillars_passed": all(bool(p["passed"]) for p in pillars.values()),
        "pillars": pillars,
    }
    evidence_path = cfg.out_dir / "v8_six_pillar_evidence.json"
    evidence_path.write_text(json.dumps(evidence, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    return evidence


class VjV8MockMcpClient:
    """Deterministic in-memory mock MCP server for offline CI --mock-self-test."""

    def __init__(self, *, aspect: str = "16:9", force_black_frames: bool = False) -> None:
        self.aspect = aspect
        self.force_black_frames = force_black_frames
        self.frame_count = 0
        self.major_state = 0
        self.g_sys_addr = VJV8_MEM1_BASE + 0x00300000
        self.vfx_bitmask = 0
        self.fovy_deg = 50.0
        self.pad_buttons = 0
        self.stage_phase = 0  # 0=boot/title, 1=cutscene, 2=vj01, 3=vj02, 4=free_practice, 5=forest
        self.closed = False

    def request(self, method: str, params: dict[str, Any] | None = None) -> dict[str, Any]:
        if method == "initialize":
            return {"jsonrpc": "2.0", "id": 1, "result": {"protocolVersion": "2024-11-05"}}
        if method == "ping":
            return {"jsonrpc": "2.0", "id": 2, "result": {}}
        if method == "tools/list":
            return {
                "jsonrpc": "2.0",
                "id": 3,
                "result": {"tools": [{"name": n} for n in sorted(VJV8_REQUIRED_MCP_TOOLS)]},
            }
        raise RuntimeError(f"Unsupported mock RPC method: {method}")

    def notify(self, method: str, params: dict[str, Any] | None = None) -> None:
        return None

    def call_tool(self, name: str, arguments: dict[str, Any] | None = None) -> dict[str, Any]:
        args = arguments or {}
        if name == "boot":
            self.frame_count = 0
            self.major_state = 0
            self.stage_phase = 0
            return {"ok": True, "game_id": "GVFJ08"}
        if name == "inject_pad":
            self.pad_buttons = int(args.get("buttons", 0))
            return {"ok": True}
        if name == "step_frames":
            frames = int(args.get("frames", 1))
            self.frame_count += frames
            if self.stage_phase == 0:
                if self.pad_buttons & VJV8_PAD_A:
                    if self.major_state == 0:
                        self.major_state = 3
                    elif self.major_state == 5:
                        self.major_state = 6
                    elif self.major_state == 6:
                        self.stage_phase = 1
                elif self.pad_buttons & VJV8_PAD_START:
                    if self.major_state in (3, 4):
                        self.major_state = 5
            elif self.stage_phase == 1 and (self.pad_buttons & VJV8_PAD_Z):
                self.stage_phase = 2
            elif self.stage_phase == 2 and (self.pad_buttons & VJV8_PAD_DOWN) and frames >= 100:
                self.stage_phase = 3
            elif self.stage_phase == 3 and (self.pad_buttons & VJV8_PAD_UP) and frames >= 100:
                self.stage_phase = 4
                self.vfx_bitmask = VJV8_MASK_FREE_PRACTICE
            elif self.stage_phase == 4 and (self.pad_buttons & VJV8_PAD_Z):
                self.stage_phase = 5
                self.vfx_bitmask = VJV8_MASK_FOREST_LIVE
            elif self.stage_phase == 5:
                base = VJV8_MASK_FOREST_LIVE
                if self.pad_buttons & VJV8_PAD_L:
                    self.vfx_bitmask = base | VJV8_BIT_VFX_SLOW
                    self.fovy_deg = 50.0
                elif self.pad_buttons & VJV8_PAD_R:
                    self.vfx_bitmask = base | VJV8_BIT_VFX_MACH
                    self.fovy_deg = 54.0
                elif self.pad_buttons & VJV8_PAD_Z:
                    self.vfx_bitmask = base | VJV8_BIT_VFX_ZOOM
                    self.fovy_deg = 32.0
                else:
                    self.vfx_bitmask = base
                    self.fovy_deg = 50.0
            return {"frame_count": self.frame_count, "summary": f"phase={self.stage_phase}"}
        if name == "read_be_range":
            addr = int(args["address"])
            length = int(args["length"])
            if addr == VJV8_ADDR_G_TITLE_CTX and length == 4:
                val = (self.major_state & 0xFF) << 24
                return {"hex": struct.pack(">I", val).hex()}
            if addr == VJV8_ADDR_G_SYS_PTR and length == 4:
                return {"hex": struct.pack(">I", self.g_sys_addr).hex()}
            if addr == self.g_sys_addr + VJV8_OFF_G_SYS_FRAME_COUNTER and length == 4:
                return {"hex": struct.pack(">I", self.frame_count).hex()}
            if addr == self.g_sys_addr + VJV8_OFF_G_SYS_VFX_BITMASK and length == 4:
                return {"hex": struct.pack(">I", self.vfx_bitmask).hex()}
            if addr == self.g_sys_addr + VJV8_OFF_G_SYS_CAMERA_FOVY and length == 4:
                return {"hex": struct.pack(">f", self.fovy_deg).hex()}
            return {"hex": ("00" * length)}
        if name == "screenshot":
            out_path = Path(str(args["path"]))
            if self.force_black_frames:
                vj_v8_write_synthetic_bmp(out_path, 64, 36, lambda x, y, w, h: (0, 0, 0))
            else:
                vj_v8_write_synthetic_bmp(
                    out_path,
                    64,
                    36,
                    lambda x, y, w, h: (
                        min(255, 60 + (x * 2)),
                        min(255, 40 + (y * 3)),
                        140,
                    ),
                )
            return {"ok": True, "path": str(out_path)}
        if name == "gx_diag":
            left, right = _expected_ortho_bounds(self.aspect)
            return {"ortho_left": left, "ortho_right": right}
        if name == "l10n_diag":
            return {"overlay_text_count": 3}
        if name == "audio_diag":
            return {"mixed_frames": 48000, "active_voices": 6, "clipped_samples": 0}
        return {"ok": True}

    def close(self) -> None:
        self.closed = True


def vj_v8_run_mock_self_test() -> dict[str, Any]:
    with tempfile.TemporaryDirectory(prefix="vj_v8_mock_") as tmp:
        tmp_dir = Path(tmp)
        cfg = VjV8CalibratedDriverConfig(
            port_exe=tmp_dir / "mock_vj_port.exe",
            iso_path=tmp_dir / "mock.iso",
            out_dir=tmp_dir / "out",
            backend="vulkan",
            aspect="16:9",
            source_tag="mock_self_test",
        )
        mock_client = VjV8MockMcpClient(aspect="16:9", force_black_frames=False)
        evidence = vj_v8_run_calibrated_session(mock_client, vj_v8_verify_handshake, cfg)
        mock_client.close()
        if not evidence["all_six_pillars_passed"]:
            raise RuntimeError(f"Mock self-test failed: {evidence}")

        # Negative check: black frame must NEVER pass seam_free_ok
        cfg_black = VjV8CalibratedDriverConfig(
            port_exe=tmp_dir / "mock_vj_port.exe",
            iso_path=tmp_dir / "mock.iso",
            out_dir=tmp_dir / "out_black",
            backend="d3d11",
            aspect="21:9",
            source_tag="mock_self_test_black_guard",
        )
        black_client = VjV8MockMcpClient(aspect="21:9", force_black_frames=True)
        black_evidence = vj_v8_run_calibrated_session(black_client, vj_v8_verify_handshake, cfg_black)
        black_client.close()
        if black_evidence["seam_free_ok"] or black_evidence["all_six_pillars_passed"]:
            raise RuntimeError("Anti-false-positive black-frame guard failed!")
        return {
            "mock_self_test_passed": True,
            "positive_min_non_black_ratio": evidence["min_non_black_ratio"],
            "black_guard_rejected_correctly": not black_evidence["seam_free_ok"],
        }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Viewtiful Joe VjV8 Calibrated Live MCP Driver")
    parser.add_argument("--port-exe", type=Path, default=Path("build/full/Release/vj_port.exe"))
    parser.add_argument("--iso", type=Path, default=None)
    parser.add_argument("--out-dir", type=Path, default=Path("build/v8_live_qa"))
    parser.add_argument("--backend", choices=("vulkan", "d3d11"), default="vulkan")
    parser.add_argument("--aspect", choices=("4:3", "16:9", "21:9"), default="16:9")
    parser.add_argument("--mock-self-test", action="store_true")
    args = parser.parse_args(argv)

    if args.mock_self_test:
        res = vj_v8_run_mock_self_test()
        print(json.dumps(res, indent=2))
        return 0

    if args.iso is None or not args.iso.is_file():
        print("ERROR: --iso path is required and must exist for live mode.", file=sys.stderr)
        return 2

    cfg = VjV8CalibratedDriverConfig(
        port_exe=args.port_exe,
        iso_path=args.iso.resolve(),
        out_dir=args.out_dir.resolve(),
        backend=args.backend,
        aspect=args.aspect,
        source_tag="live_mcp_stdio",
    )
    client, handshake_fn = vj_v8_create_mcp_client(
        cfg.port_exe,
        backend=cfg.backend,
        aspect=cfg.aspect,
    )
    try:
        evidence = vj_v8_run_calibrated_session(client, handshake_fn, cfg)
        print(json.dumps(evidence, indent=2))
        return 0 if evidence["all_six_pillars_passed"] else 1
    finally:
        client.close()


if __name__ == "__main__":
    raise SystemExit(main())

#!/usr/bin/env python3
"""
Battle-Tested 6-Pillar Live Stage 1 -> x03 Arena -> V-Watch MCP Auto-Driver (VjV9).

Pure Python 3.11+ standard library only.
Directly implements the proven dynamic polling sequence from
02_PROVEN_ARENA_VWATCH_PLAYBOOK.txt (DEC-041):
  - Reuses tools/vj_mcp_regression.py::McpStdioClient, verify_handshake, probe_gsys_telemetry
    when present, with protocol-identical built-in fallbacks.
  - Boot -> 12f -> pulse(BTN_A, 4, 125) -> pulse(BTN_A, 4, 20) ->
    poll 0x8030C9A0 == 0x05000000 (tapping START when dvd_reads >= 16) ->
    pulse(BTN_A) -> poll 0x0603xxxx -> pulse(BTN_A) ->
    poll camera_fovy_deg >= 45.0 -> 40f -> pulse(BTN_Z, 6, 40) ->
    poll 10.0 <= fovy <= 38.0 (tapping Z at i==3) ->
    clear_tutorial_card("VJ01/06") -> clear_tutorial_card("VJ02/06") ->
    exit 0x00200200 Free Practice with pulse(BTN_Z, 8, 80) ->
    walk right 95f into 0x00200300 Forest x03 arena ->
    dodge_and_counter rounds -> advance rightward to Captain Blue / V-Watch ->
    probe Slow (BTN_L), Mach (BTN_R), Zoom (BTN_Z).
  - Enforces non_black_ratio >= 0.05 on every captured PNG/BMP frame (rejecting blank frames)
    and runs the 16:9 / 21:9 4:3-pillar seam detector specifically on live 3D Forest/Arena frames.
"""
from __future__ import annotations

import argparse
import dataclasses
import json
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path
from typing import Any, Protocol

# Verified GVFJ08 Rev 0 anchors strictly from re_data/re_anchors_phase4_gameplay.json
VJV9_ADDR_G_SYS_PTR = 0x80338F90
VJV9_ADDR_G_TITLE_CTX = 0x8030C9A0
VJV9_OFF_G_SYS_FRAME_COUNTER = 0x00B4
VJV9_OFF_G_SYS_VFX_BITMASK = 0x0AB8
VJV9_OFF_G_SYS_CAMERA_FOVY = 0x1B8C
VJV9_MEM1_BASE = 0x80000000
VJV9_MEM1_LIMIT = 0x81800000

VJV9_BTN_DOWN = 0x0004
VJV9_BTN_UP = 0x0008
VJV9_BTN_Z = 0x0010
VJV9_BTN_R = 0x0020
VJV9_BTN_L = 0x0040
VJV9_BTN_A = 0x0100
VJV9_BTN_B = 0x0200
VJV9_BTN_X = 0x0400
VJV9_BTN_START = 0x1000

VJV9_MASK_FREE_PRACTICE = 0x00200200
VJV9_MASK_FOREST_LIVE = 0x00200300
VJV9_BIT_VFX_SLOW = 0x00000001
VJV9_BIT_VFX_MACH = 0x00000002
VJV9_BIT_VFX_ZOOM = 0x00000004

VJV9_INSNS_PER_FRAME = 2000000
VJV9_MIN_NON_BLACK_RATIO = 0.05
VJV9_BLACK_LUMA_THRESHOLD = 8
VJV9_MAX_SEAM_DELTA = 48.0

VJV9_REQUIRED_MCP_TOOLS: frozenset[str] = frozenset({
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


class VjV9McpClientProtocol(Protocol):
    def request(self, method: str, params: dict[str, Any] | None = None) -> dict[str, Any]: ...
    def notify(self, method: str, params: dict[str, Any] | None = None) -> None: ...
    def call_tool(self, name: str, arguments: dict[str, Any] | None = None) -> dict[str, Any]: ...
    def close(self) -> None: ...


def _load_proven_regression_symbols() -> tuple[Any, Any, Any]:
    tools_dir = Path(__file__).resolve().parent
    if str(tools_dir) not in sys.path:
        sys.path.insert(0, str(tools_dir))
    try:
        import vj_mcp_regression  # type: ignore[import-not-found]
        return (
            getattr(vj_mcp_regression, "McpStdioClient", None),
            getattr(vj_mcp_regression, "verify_handshake", None),
            getattr(vj_mcp_regression, "probe_gsys_telemetry", None),
        )
    except Exception:
        return (None, None, None)


class VjV9FallbackMcpStdioClient:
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
            err = self.proc.stderr.read() if self.proc.stderr else ""
            raise RuntimeError(f"MCP stdout closed on '{method}': {err}")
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
            raise RuntimeError(f"MCP tool '{name}' failed: {result}")
        sc = result.get("structuredContent")
        if isinstance(sc, dict):
            return sc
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


def vj_v9_verify_handshake(client: VjV9McpClientProtocol) -> list[str]:
    init_resp = client.request(
        "initialize",
        {
            "protocolVersion": "2024-11-05",
            "capabilities": {},
            "clientInfo": {"name": "vj_v9_full_vwatch_live_driver", "version": "9.0.0"},
        },
    )
    if "result" not in init_resp:
        raise RuntimeError(f"MCP initialize missing result: {init_resp}")
    client.notify("notifications/initialized", {})
    client.request("ping", {})
    tools = client.request("tools/list", {}).get("result", {}).get("tools", [])
    names = [str(t.get("name", "")) for t in tools if isinstance(t, dict)]
    missing = VJV9_REQUIRED_MCP_TOOLS - set(names)
    if missing:
        raise RuntimeError(f"Missing required MCP tools: {sorted(missing)}")
    return names


def vj_v9_read_u32(client: VjV9McpClientProtocol, addr: int) -> int:
    r = client.call_tool("read_be_u32", {"address": f"0x{addr & 0xFFFFFFFF:08X}"})
    if isinstance(r.get("value"), int):
        return int(r["value"]) & 0xFFFFFFFF
    return int(str(r.get("value_hex", "0x0")), 16) & 0xFFFFFFFF


def vj_v9_probe_gsys_telemetry(client: VjV9McpClientProtocol) -> dict[str, Any]:
    g_sys = vj_v9_read_u32(client, VJV9_ADDR_G_SYS_PTR)
    if not (VJV9_MEM1_BASE <= g_sys < VJV9_MEM1_LIMIT - 0x2000):
        return {"g_sys_ptr": g_sys, "frame_counter": 0, "vfx_active_bitmask": 0, "camera_fovy_deg": 0.0}
    fc = vj_v9_read_u32(client, g_sys + VJV9_OFF_G_SYS_FRAME_COUNTER)
    vfx = vj_v9_read_u32(client, g_sys + VJV9_OFF_G_SYS_VFX_BITMASK)
    fovy_raw = vj_v9_read_u32(client, g_sys + VJV9_OFF_G_SYS_CAMERA_FOVY)
    fovy = float(struct.unpack(">f", struct.pack(">I", fovy_raw))[0])
    return {
        "g_sys_ptr": g_sys,
        "frame_counter": fc,
        "vfx_active_bitmask": vfx,
        "camera_fovy_deg": fovy,
    }


def _png_chunk(tag: bytes, data: bytes) -> bytes:
    crc = zlib.crc32(tag + data) & 0xFFFFFFFF
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)


def vj_v9_write_synthetic_png(path: Path, width: int, height: int, rgb_fn: Any) -> Path:
    """Write a valid pure-stdlib 24-bit RGB PNG file for offline self-tests."""
    raw = bytearray()
    for y in range(height):
        raw.append(0)  # Filter type 0 (None)
        for x in range(width):
            r, g, b = rgb_fn(x, y, width, height)
            raw.append(r & 0xFF)
            raw.append(g & 0xFF)
            raw.append(b & 0xFF)
    ihdr = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    png_bytes = (
        b"\x89PNG\r\n\x1a\n"
        + _png_chunk(b"IHDR", ihdr)
        + _png_chunk(b"IDAT", zlib.compress(bytes(raw), level=6))
        + _png_chunk(b"IEND", b"")
    )
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(png_bytes)
    return path


def _decode_png_rgb(raw: bytes) -> tuple[int, int, bytearray]:
    if not raw.startswith(b"\x89PNG\r\n\x1a\n"):
        raise ValueError("Invalid PNG signature")
    pos = 8
    width = height = bit_depth = color_type = 0
    idat = bytearray()
    while pos + 8 <= len(raw):
        length, ctype = struct.unpack_from(">I4s", raw, pos)
        data = raw[pos + 8 : pos + 8 + length]
        pos += 12 + length
        if ctype == b"IHDR":
            width, height, bit_depth, color_type, _, _, _ = struct.unpack(">IIBBBBB", data)
        elif ctype == b"IDAT":
            idat.extend(data)
        elif ctype == b"IEND":
            break
    if bit_depth != 8 or color_type not in (2, 6):
        raise ValueError(f"Unsupported PNG format: depth={bit_depth}, color_type={color_type}")
    bpp = 3 if color_type == 2 else 4
    stride = width * bpp
    decomp = zlib.decompress(bytes(idat))
    rgb = bytearray(width * height * 3)
    prev = bytearray(stride)
    idx = 0
    for y in range(height):
        ftype = decomp[idx]
        idx += 1
        row = bytearray(decomp[idx : idx + stride])
        idx += stride
        if ftype == 1:
            for i in range(bpp, stride):
                row[i] = (row[i] + row[i - bpp]) & 0xFF
        elif ftype == 2:
            for i in range(stride):
                row[i] = (row[i] + prev[i]) & 0xFF
        elif ftype == 3:
            for i in range(stride):
                left = row[i - bpp] if i >= bpp else 0
                row[i] = (row[i] + ((left + prev[i]) >> 1)) & 0xFF
        elif ftype == 4:
            for i in range(stride):
                a = row[i - bpp] if i >= bpp else 0
                b = prev[i]
                c = prev[i - bpp] if i >= bpp else 0
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                pr = a if (pa <= pb and pa <= pc) else (b if pb <= pc else c)
                row[i] = (row[i] + pr) & 0xFF
        out_base = y * width * 3
        for x in range(width):
            rgb[out_base + x * 3] = row[x * bpp]
            rgb[out_base + x * 3 + 1] = row[x * bpp + 1]
            rgb[out_base + x * 3 + 2] = row[x * bpp + 2]
        prev = row
    return width, height, rgb


def _decode_bmp_rgb(raw: bytes) -> tuple[int, int, bytearray]:
    pixel_offset = struct.unpack_from("<I", raw, 10)[0]
    width = struct.unpack_from("<i", raw, 18)[0]
    height = abs(struct.unpack_from("<i", raw, 22)[0])
    bpp = struct.unpack_from("<H", raw, 28)[0]
    bpx = bpp // 8
    stride = ((width * bpx) + 3) & ~3
    rgb = bytearray(width * height * 3)
    for y in range(height):
        src_row = pixel_offset + y * stride
        dst_row = y * width * 3
        for x in range(width):
            rgb[dst_row + x * 3] = raw[src_row + x * bpx + 2]
            rgb[dst_row + x * 3 + 1] = raw[src_row + x * bpx + 1]
            rgb[dst_row + x * 3 + 2] = raw[src_row + x * bpx]
    return width, height, rgb


@dataclasses.dataclass(frozen=True)
class VjV9FrameAnalysis:
    width: int
    height: int
    non_black_ratio: float
    left_seam_delta: float
    right_seam_delta: float
    black_frame_rejected: bool
    seam_free_ok: bool


def vj_v9_analyze_frame_image(
    img_path: Path,
    *,
    aspect: str = "16:9",
    min_non_black_ratio: float = VJV9_MIN_NON_BLACK_RATIO,
    max_seam_delta: float = VJV9_MAX_SEAM_DELTA,
) -> VjV9FrameAnalysis:
    raw = img_path.read_bytes()
    if raw.startswith(b"\x89PNG\r\n\x1a\n"):
        width, height, rgb = _decode_png_rgb(raw)
    elif raw.startswith(b"BM"):
        width, height, rgb = _decode_bmp_rgb(raw)
    else:
        raise ValueError(f"Unsupported screenshot image format: {img_path}")

    total = width * height
    non_black = 0
    for i in range(0, len(rgb), 3):
        if rgb[i] > VJV9_BLACK_LUMA_THRESHOLD or rgb[i + 1] > VJV9_BLACK_LUMA_THRESHOLD or rgb[i + 2] > VJV9_BLACK_LUMA_THRESHOLD:
            non_black += 1
    ratio = float(non_black) / float(total) if total > 0 else 0.0

    # 4:3 pillar boundary inside 16:9 (12.5% / 87.5%) or 21:9 (21.4% / 78.6%)
    pillar_frac = 0.2143 if aspect == "21:9" else 0.125
    lx0 = max(0, int(width * pillar_frac) - 1)
    lx1 = min(width - 1, lx0 + 1)
    rx0 = max(0, int(width * (1.0 - pillar_frac)) - 1)
    rx1 = min(width - 1, rx0 + 1)

    l_sum = 0.0
    r_sum = 0.0
    for y in range(height):
        row_off = y * width * 3
        la = row_off + lx0 * 3
        lb = row_off + lx1 * 3
        ra = row_off + rx0 * 3
        rb = row_off + rx1 * 3
        l_sum += (abs(rgb[la] - rgb[lb]) + abs(rgb[la + 1] - rgb[lb + 1]) + abs(rgb[la + 2] - rgb[lb + 2])) / 3.0
        r_sum += (abs(rgb[ra] - rgb[rb]) + abs(rgb[ra + 1] - rgb[rb + 1]) + abs(rgb[ra + 2] - rgb[rb + 2])) / 3.0

    l_delta = l_sum / float(height)
    r_delta = r_sum / float(height)
    black_rejected = ratio < min_non_black_ratio
    seam_ok = (not black_rejected) and (l_delta <= max_seam_delta) and (r_delta <= max_seam_delta)
    return VjV9FrameAnalysis(
        width=width,
        height=height,
        non_black_ratio=round(ratio, 6),
        left_seam_delta=round(l_delta, 4),
        right_seam_delta=round(r_delta, 4),
        black_frame_rejected=black_rejected,
        seam_free_ok=seam_ok,
    )


def _pulse(
    client: VjV9McpClientProtocol,
    btn: int,
    hold: int = 5,
    rest: int = 12,
    sx: int = 0,
    sy: int = 0,
    insns: int = VJV9_INSNS_PER_FRAME,
) -> dict[str, Any]:
    client.call_tool("inject_pad", {"port": 0, "buttons": btn, "stick_x": sx, "stick_y": sy})
    client.call_tool("step_frames", {"frames": hold, "max_insns_per_frame": insns})
    client.call_tool("inject_pad", {"port": 0, "buttons": 0, "stick_x": 0, "stick_y": 0})
    return client.call_tool("step_frames", {"frames": rest, "max_insns_per_frame": insns})


def _clear_tutorial_card(client: VjV9McpClientProtocol, insns: int) -> None:
    client.call_tool("step_frames", {"frames": 100, "max_insns_per_frame": insns})
    _pulse(client, VJV9_BTN_DOWN, hold=12, rest=20, sx=0, sy=-120, insns=insns)
    _pulse(client, VJV9_BTN_UP, hold=12, rest=20, sx=0, sy=120, insns=insns)
    client.call_tool("step_frames", {"frames": 180, "max_insns_per_frame": insns})


def _dodge_and_counter(client: VjV9McpClientProtocol, face_sx: int, insns: int) -> None:
    client.call_tool("inject_pad", {"port": 0, "buttons": 0, "stick_x": face_sx})
    client.call_tool("step_frames", {"frames": 4, "max_insns_per_frame": insns})
    client.call_tool("inject_pad", {"port": 0, "buttons": 0, "stick_y": -120})
    client.call_tool("step_frames", {"frames": 10, "max_insns_per_frame": insns})
    client.call_tool("inject_pad", {"port": 0, "buttons": 0, "stick_y": 120})
    client.call_tool("step_frames", {"frames": 8, "max_insns_per_frame": insns})
    for _ in range(5):
        client.call_tool("inject_pad", {"port": 0, "buttons": VJV9_BTN_X})
        client.call_tool("step_frames", {"frames": 5, "max_insns_per_frame": insns})
        client.call_tool("inject_pad", {"port": 0, "buttons": 0})
        client.call_tool("step_frames", {"frames": 4, "max_insns_per_frame": insns})
        client.call_tool("inject_pad", {"port": 0, "buttons": VJV9_BTN_B})
        client.call_tool("step_frames", {"frames": 5, "max_insns_per_frame": insns})
        client.call_tool("inject_pad", {"port": 0, "buttons": 0})
        client.call_tool("step_frames", {"frames": 5, "max_insns_per_frame": insns})


@dataclasses.dataclass
class VjV9LiveDriverConfig:
    port_exe: Path
    iso_path: Path
    out_dir: Path
    backend: str = "vulkan"
    aspect: str = "16:9"
    lang: str = "zh-CN"
    insns_per_frame: int = VJV9_INSNS_PER_FRAME
    arena_rounds: int = 10
    advance_steps: int = 6
    source_tag: str = "live_mcp_stdio"


def vj_v9_run_full_playbook(
    client: VjV9McpClientProtocol,
    handshake_fn: Any,
    probe_fn: Any,
    cfg: VjV9LiveDriverConfig,
) -> dict[str, Any]:
    cfg.out_dir.mkdir(parents=True, exist_ok=True)
    tools_list = handshake_fn(client)
    insns = cfg.insns_per_frame

    # 1. Boot -> 12f -> ProgScan A pulses -> poll 0x8030C9A0 == 0x05000000
    client.call_tool("boot", {"iso_path": str(cfg.iso_path)})
    client.call_tool("step_frames", {"frames": 12, "max_insns_per_frame": 300000})
    _pulse(client, VJV9_BTN_A, 4, 125, insns=insns)
    _pulse(client, VJV9_BTN_A, 4, 20, insns=insns)

    title_reached = False
    for _ in range(16):
        if vj_v9_read_u32(client, VJV9_ADDR_G_TITLE_CTX) == 0x05000000:
            title_reached = True
            break
        st = client.call_tool("step_frames", {"frames": 25, "max_insns_per_frame": insns})
        summary = str(st.get("summary", ""))
        if "dvd_reads=" in summary:
            try:
                reads = int(summary.split("dvd_reads=")[1].split(" ")[0])
                if reads >= 16:
                    _pulse(client, VJV9_BTN_START, 4, 6, insns=insns)
            except ValueError:
                pass

    l10n_title = client.call_tool("l10n_diag", {})
    title_png = (cfg.out_dir / f"01_title_{cfg.backend}.png").resolve()
    client.call_tool("screenshot", {"path": str(title_png)})
    title_an = vj_v9_analyze_frame_image(title_png, aspect=cfg.aspect)
    pillar1_ok = title_reached and (not title_an.black_frame_rejected)

    # 2. Title A -> poll 0x0603xxxx -> A -> poll fovy >= 45.0 -> 40f -> Z -> poll 10<=fovy<=38
    _pulse(client, VJV9_BTN_A, 4, 10, insns=insns)
    for _ in range(25):
        ctx = vj_v9_read_u32(client, VJV9_ADDR_G_TITLE_CTX)
        if ((ctx >> 24) == 0x06) and (((ctx >> 16) & 0xFF) == 0x03):
            break
        client.call_tool("step_frames", {"frames": 10, "max_insns_per_frame": insns})
    _pulse(client, VJV9_BTN_A, 4, 10, insns=insns)

    fovy_ge_45 = False
    for _ in range(25):
        client.call_tool("step_frames", {"frames": 30, "max_insns_per_frame": insns})
        if float(probe_fn(client).get("camera_fovy_deg") or 0.0) >= 45.0:
            fovy_ge_45 = True
            break

    client.call_tool("step_frames", {"frames": 40, "max_insns_per_frame": insns})
    _pulse(client, VJV9_BTN_Z, 6, 40, insns=insns)
    tut_fovy_seen = False
    for i in range(20):
        client.call_tool("step_frames", {"frames": 45, "max_insns_per_frame": insns})
        if i == 3:
            _pulse(client, VJV9_BTN_Z, 5, 15, insns=insns)
        fovy = probe_fn(client).get("camera_fovy_deg")
        if fovy is not None and 10.0 <= float(fovy) <= 38.0 and i >= 5:
            tut_fovy_seen = True
            break

    _clear_tutorial_card(client, insns)
    _clear_tutorial_card(client, insns)
    free_practice_exited = False
    for _ in range(3):
        mask = int(probe_fn(client).get("vfx_active_bitmask") or 0)
        if mask == VJV9_MASK_FREE_PRACTICE:
            _pulse(client, VJV9_BTN_Z, hold=8, rest=80, insns=insns)
            free_practice_exited = True
        else:
            break

    tut_png = (cfg.out_dir / f"02_tutorials_{cfg.backend}.png").resolve()
    client.call_tool("screenshot", {"path": str(tut_png)})
    tut_an = vj_v9_analyze_frame_image(tut_png, aspect=cfg.aspect)
    pillar2_ok = fovy_ge_45 and tut_fovy_seen and free_practice_exited and (not tut_an.black_frame_rejected)

    # 3. Walk right 95f into 0x00200300 Forest x03 arena -> dodge_and_counter rounds
    client.call_tool("inject_pad", {"port": 0, "buttons": 0, "stick_x": 120})
    client.call_tool("step_frames", {"frames": 95, "max_insns_per_frame": insns})
    client.call_tool("inject_pad", {"port": 0, "buttons": 0})
    client.call_tool("step_frames", {"frames": 40, "max_insns_per_frame": insns})

    arena_enter_png = (cfg.out_dir / f"03_arena_enter_{cfg.backend}.png").resolve()
    client.call_tool("screenshot", {"path": str(arena_enter_png)})
    arena_enter_an = vj_v9_analyze_frame_image(arena_enter_png, aspect=cfg.aspect)

    tel_start = probe_fn(client)
    forest_mask_seen = (int(tel_start.get("vfx_active_bitmask") or 0) & VJV9_MASK_FOREST_LIVE) == VJV9_MASK_FOREST_LIVE
    fc_start = int(tel_start.get("frame_counter") or 0)

    for rnd in range(cfg.arena_rounds):
        _dodge_and_counter(client, 120 if (rnd % 2 == 0) else -120, insns)
        client.call_tool("step_frames", {"frames": 15, "max_insns_per_frame": insns})

    arena_clear_png = (cfg.out_dir / f"04_arena_clear_{cfg.backend}.png").resolve()
    client.call_tool("screenshot", {"path": str(arena_clear_png)})
    arena_clear_an = vj_v9_analyze_frame_image(arena_clear_png, aspect=cfg.aspect)
    fc_end = int(probe_fn(client).get("frame_counter") or 0)
    pillar3_ok = forest_mask_seen and (fc_end > fc_start) and (not arena_clear_an.black_frame_rejected)

    # 4. Advance rightward to Captain Blue / V-Watch -> probe Slow (L), Mach (R), Zoom (Z)
    for _ in range(cfg.advance_steps):
        client.call_tool("inject_pad", {"port": 0, "buttons": VJV9_BTN_A, "stick_x": 120})
        client.call_tool("step_frames", {"frames": 10, "max_insns_per_frame": insns})
        client.call_tool("inject_pad", {"port": 0, "buttons": 0, "stick_x": 120})
        client.call_tool("step_frames", {"frames": 12, "max_insns_per_frame": insns})
        client.call_tool("inject_pad", {"port": 0, "buttons": VJV9_BTN_A, "stick_x": 120})
        client.call_tool("step_frames", {"frames": 10, "max_insns_per_frame": insns})
        client.call_tool("inject_pad", {"port": 0, "buttons": 0, "stick_x": 120})
        client.call_tool("step_frames", {"frames": 45, "max_insns_per_frame": insns})

    client.call_tool("inject_pad", {"port": 0, "buttons": VJV9_BTN_L, "trigger_l": 255})
    client.call_tool("step_frames", {"frames": 15, "max_insns_per_frame": insns})
    vfx_slow = int(probe_fn(client).get("vfx_active_bitmask") or 0)
    slow_png = (cfg.out_dir / f"05_vwatch_slow_{cfg.backend}.png").resolve()
    client.call_tool("screenshot", {"path": str(slow_png)})
    slow_an = vj_v9_analyze_frame_image(slow_png, aspect=cfg.aspect)

    client.call_tool("inject_pad", {"port": 0, "buttons": VJV9_BTN_R, "trigger_r": 255})
    client.call_tool("step_frames", {"frames": 15, "max_insns_per_frame": insns})
    vfx_mach = int(probe_fn(client).get("vfx_active_bitmask") or 0)
    mach_png = (cfg.out_dir / f"06_vwatch_mach_{cfg.backend}.png").resolve()
    client.call_tool("screenshot", {"path": str(mach_png)})
    mach_an = vj_v9_analyze_frame_image(mach_png, aspect=cfg.aspect)

    client.call_tool("inject_pad", {"port": 0, "buttons": VJV9_BTN_Z})
    client.call_tool("step_frames", {"frames": 15, "max_insns_per_frame": insns})
    vfx_zoom = int(probe_fn(client).get("vfx_active_bitmask") or 0)
    zoom_png = (cfg.out_dir / f"07_vwatch_zoom_{cfg.backend}.png").resolve()
    client.call_tool("screenshot", {"path": str(zoom_png)})
    zoom_an = vj_v9_analyze_frame_image(zoom_png, aspect=cfg.aspect)
    client.call_tool("inject_pad", {"port": 0, "buttons": 0, "trigger_l": 0, "trigger_r": 0})

    pillar4_ok = (
        ((vfx_slow & VJV9_BIT_VFX_SLOW) != 0)
        and ((vfx_mach & VJV9_BIT_VFX_MACH) != 0)
        and ((vfx_zoom & VJV9_BIT_VFX_ZOOM) != 0)
        and (not slow_an.black_frame_rejected)
        and (not mach_an.black_frame_rejected)
        and (not zoom_an.black_frame_rejected)
    )

    # 5. Pillar 5: 16:9 / 21:9 4:3-pillar seam detector specifically on live 3D Forest/Arena frames!
    live_3d_frames = [arena_enter_an, arena_clear_an, slow_an, mach_an, zoom_an]
    min_3d_ratio = min(f.non_black_ratio for f in live_3d_frames)
    any_3d_black = any(f.black_frame_rejected for f in live_3d_frames)
    seam_free_3d_ok = (not any_3d_black) and all(f.seam_free_ok for f in live_3d_frames)

    # 6. Pillar 6: Audio soft-limiter & zero-crash soak
    aud = client.call_tool("audio_diag", {})
    mixed_frames = int(aud.get("mixed_frames", 0))
    clipped_samples = int(aud.get("clipped_samples", 0))
    pillar6_ok = (mixed_frames > 0) and (clipped_samples == 0)

    pillars = {
        "boot_and_progressive_scan_l10n": {
            "passed": pillar1_ok,
            "source": cfg.source_tag,
            "title_reached": title_reached,
            "l10n_overlay_text_count": int(l10n_title.get("overlay_text_count", 0)),
            "non_black_ratio": title_an.non_black_ratio,
        },
        "stage1_cutscene_and_tutorials": {
            "passed": pillar2_ok,
            "source": cfg.source_tag,
            "fovy_ge_45": fovy_ge_45,
            "tutorial_fovy_seen": tut_fovy_seen,
            "free_practice_exited": free_practice_exited,
            "non_black_ratio": tut_an.non_black_ratio,
        },
        "live_forest_combat_and_x03_arena": {
            "passed": pillar3_ok,
            "source": cfg.source_tag,
            "forest_mask_seen": forest_mask_seen,
            "frame_delta": max(0, fc_end - fc_start),
            "non_black_ratio": arena_clear_an.non_black_ratio,
        },
        "vwatch_transformation_and_vfx": {
            "passed": pillar4_ok,
            "source": cfg.source_tag,
            "vfx_slow": f"0x{vfx_slow:08X}",
            "vfx_mach": f"0x{vfx_mach:08X}",
            "vfx_zoom": f"0x{vfx_zoom:08X}",
            "min_vfx_non_black_ratio": min(slow_an.non_black_ratio, mach_an.non_black_ratio, zoom_an.non_black_ratio),
        },
        "dual_backend_widescreen_seam_parity": {
            "passed": seam_free_3d_ok,
            "source": cfg.source_tag,
            "backend": cfg.backend,
            "aspect": cfg.aspect,
            "evaluated_on_live_3d_frames_only": True,
            "seam_free_ok": seam_free_3d_ok,
            "min_non_black_ratio": min_3d_ratio,
            "left_seam_delta": arena_clear_an.left_seam_delta,
            "right_seam_delta": arena_clear_an.right_seam_delta,
        },
        "audio_soft_limiter_and_zero_crash_soak": {
            "passed": pillar6_ok,
            "source": cfg.source_tag,
            "mixed_frames": mixed_frames,
            "clipped_samples": clipped_samples,
        },
    }

    evidence = {
        "schema_version": "9.0.0",
        "driver": "vj_v9_full_vwatch_live_driver.py",
        "source": cfg.source_tag,
        "backend": cfg.backend,
        "aspect": cfg.aspect,
        "mcp_tools_verified": len(tools_list),
        "all_six_pillars_passed": all(bool(p["passed"]) for p in pillars.values()),
        "pillars": pillars,
    }
    (cfg.out_dir / "v9_six_pillar_evidence.json").write_text(
        json.dumps(evidence, indent=2, ensure_ascii=False) + "\n", encoding="utf-8"
    )
    return evidence


class VjV9MockMcpClient:
    """Deterministic mock implementing the exact dynamic 0x8030C9A0 + fovy playbook."""

    def __init__(self, *, force_black_frames: bool = False) -> None:
        self.force_black_frames = force_black_frames
        self.frame_count = 0
        self.title_ctx = 0x00010000
        self.g_sys_addr = VJV9_MEM1_BASE + 0x00300000
        self.fovy = 0.0
        self.vfx = 0
        self.pad_btn = 0
        self.stick_x = 0
        self.stage = 0  # 0=boot,1=title,2=diff,3=theater,4=tut_fovy,5=free_prac,6=forest,7=vwatch
        self.dvd_reads = 0

    def request(self, method: str, params: dict[str, Any] | None = None) -> dict[str, Any]:
        if method == "initialize":
            return {"jsonrpc": "2.0", "id": 1, "result": {"protocolVersion": "2024-11-05"}}
        if method == "ping":
            return {"jsonrpc": "2.0", "id": 2, "result": {}}
        if method == "tools/list":
            return {"jsonrpc": "2.0", "id": 3, "result": {"tools": [{"name": n} for n in sorted(VJV9_REQUIRED_MCP_TOOLS)]}}
        raise RuntimeError(f"Unsupported RPC: {method}")

    def notify(self, method: str, params: dict[str, Any] | None = None) -> None:
        return None

    def call_tool(self, name: str, arguments: dict[str, Any] | None = None) -> dict[str, Any]:
        args = arguments or {}
        if name == "boot":
            self.frame_count = 0
            self.title_ctx = 0x00010000
            self.stage = 0
            return {"ok": True}
        if name == "inject_pad":
            self.pad_btn = int(args.get("buttons", 0))
            self.stick_x = int(args.get("stick_x", 0))
            return {"ok": True}
        if name == "step_frames":
            fr = int(args.get("frames", 1))
            self.frame_count += fr
            self.dvd_reads += 4
            if self.stage == 0 and (self.pad_btn & VJV9_BTN_START):
                self.stage = 1
                self.title_ctx = 0x05000000
            elif self.stage == 1 and (self.pad_btn & VJV9_BTN_A):
                self.stage = 2
                self.title_ctx = 0x06030000
            elif self.stage == 2 and (self.pad_btn & VJV9_BTN_A):
                self.stage = 3
                self.fovy = 50.0
            elif self.stage == 3 and (self.pad_btn & VJV9_BTN_Z):
                self.stage = 4
                self.fovy = 28.0
                self.vfx = VJV9_MASK_FREE_PRACTICE
            elif self.stage == 4 and (self.pad_btn & VJV9_BTN_Z) and fr == 8:
                self.stage = 5
                self.vfx = VJV9_MASK_FOREST_LIVE
            elif self.stage == 5 and self.stick_x >= 100 and fr >= 90:
                self.stage = 6
                self.vfx = VJV9_MASK_FOREST_LIVE
            elif self.stage == 6:
                if self.pad_btn & VJV9_BTN_L:
                    self.vfx = VJV9_MASK_FOREST_LIVE | VJV9_BIT_VFX_SLOW
                elif self.pad_btn & VJV9_BTN_R:
                    self.vfx = VJV9_MASK_FOREST_LIVE | VJV9_BIT_VFX_MACH
                elif self.pad_btn & VJV9_BTN_Z:
                    self.vfx = VJV9_MASK_FOREST_LIVE | VJV9_BIT_VFX_ZOOM
                else:
                    self.vfx = VJV9_MASK_FOREST_LIVE
            return {"frame_count": self.frame_count, "summary": f"dvd_reads={self.dvd_reads} stage={self.stage}"}
        if name == "read_be_u32":
            addr = int(str(args["address"]), 16)
            if addr == VJV9_ADDR_G_TITLE_CTX:
                return {"value": self.title_ctx}
            if addr == VJV9_ADDR_G_SYS_PTR:
                return {"value": self.g_sys_addr}
            if addr == self.g_sys_addr + VJV9_OFF_G_SYS_FRAME_COUNTER:
                return {"value": self.frame_count}
            if addr == self.g_sys_addr + VJV9_OFF_G_SYS_VFX_BITMASK:
                return {"value": self.vfx}
            if addr == self.g_sys_addr + VJV9_OFF_G_SYS_CAMERA_FOVY:
                return {"value": struct.unpack(">I", struct.pack(">f", self.fovy))[0]}
            return {"value": 0}
        if name == "screenshot":
            p = Path(str(args["path"]))
            if self.force_black_frames:
                vj_v9_write_synthetic_png(p, 64, 36, lambda x, y, w, h: (0, 0, 0))
            else:
                vj_v9_write_synthetic_png(p, 64, 36, lambda x, y, w, h: (min(255, 60 + x * 2), min(255, 50 + y * 3), 130))
            return {"ok": True}
        if name == "l10n_diag":
            return {"overlay_text_count": 4}
        if name == "audio_diag":
            return {"mixed_frames": 64000, "clipped_samples": 0}
        return {"ok": True}

    def close(self) -> None:
        return None


def vj_v9_run_mock_self_test() -> dict[str, Any]:
    with tempfile.TemporaryDirectory(prefix="vj_v9_live_") as tmp:
        d = Path(tmp)
        cfg = VjV9LiveDriverConfig(
            port_exe=d / "vj_port.exe",
            iso_path=d / "mock.iso",
            out_dir=d / "ok",
            backend="vulkan",
            aspect="16:9",
            arena_rounds=2,
            advance_steps=2,
            source_tag="mock_self_test",
        )
        ev = vj_v9_run_full_playbook(VjV9MockMcpClient(force_black_frames=False), vj_v9_verify_handshake, vj_v9_probe_gsys_telemetry, cfg)
        if not ev["all_six_pillars_passed"]:
            raise RuntimeError(f"Mock playbook failed: {ev}")

        cfg_b = VjV9LiveDriverConfig(
            port_exe=d / "vj_port.exe",
            iso_path=d / "mock.iso",
            out_dir=d / "black",
            backend="d3d11",
            aspect="21:9",
            arena_rounds=1,
            advance_steps=1,
            source_tag="mock_self_test_black",
        )
        ev_b = vj_v9_run_full_playbook(VjV9MockMcpClient(force_black_frames=True), vj_v9_verify_handshake, vj_v9_probe_gsys_telemetry, cfg_b)
        if ev_b["all_six_pillars_passed"] or ev_b["pillars"]["dual_backend_widescreen_seam_parity"]["passed"]:
            raise RuntimeError("Black frame guard failed to reject blank frames!")

        return {
            "mock_self_test_passed": True,
            "six_pillars_passed": ev["all_six_pillars_passed"],
            "black_frame_guard_rejected": not ev_b["pillars"]["dual_backend_widescreen_seam_parity"]["passed"],
        }


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Viewtiful Joe VjV9 Battle-Tested 6-Pillar Live Driver")
    ap.add_argument("--port-exe", type=Path, default=Path("build/full/Release/vj_port.exe"))
    ap.add_argument("--iso", type=Path, default=None)
    ap.add_argument("--out-dir", type=Path, default=Path("build/v9_live_qa"))
    ap.add_argument("--backend", choices=("vulkan", "d3d11"), default="vulkan")
    ap.add_argument("--aspect", choices=("4:3", "16:9", "21:9"), default="16:9")
    ap.add_argument("--lang", default="zh-CN")
    ap.add_argument("--mock-self-test", action="store_true")
    args = ap.parse_args(argv)

    if args.mock_self_test:
        print(json.dumps(vj_v9_run_mock_self_test(), indent=2))
        return 0

    if args.iso is None or not args.iso.is_file():
        print("ERROR: --iso is required and must exist for live mode.", file=sys.stderr)
        return 2

    cfg = VjV9LiveDriverConfig(
        port_exe=args.port_exe,
        iso_path=args.iso.resolve(),
        out_dir=args.out_dir.resolve(),
        backend=args.backend,
        aspect=args.aspect,
        lang=args.lang,
        source_tag="live_mcp_stdio",
    )
    proven_cls, proven_hs, proven_probe = _load_proven_regression_symbols()
    extra = ["--headless", "--backend", cfg.backend, "--aspect", cfg.aspect, "--lang", cfg.lang]
    client = proven_cls(cfg.port_exe, extra_args=extra) if proven_cls else VjV9FallbackMcpStdioClient(cfg.port_exe, extra_args=extra)
    hs_fn = proven_hs or vj_v9_verify_handshake
    pr_fn = proven_probe or vj_v9_probe_gsys_telemetry
    try:
        ev = vj_v9_run_full_playbook(client, hs_fn, pr_fn, cfg)
        print(json.dumps(ev, indent=2))
        return 0 if ev["all_six_pillars_passed"] else 1
    finally:
        client.close()


if __name__ == "__main__":
    raise SystemExit(main())

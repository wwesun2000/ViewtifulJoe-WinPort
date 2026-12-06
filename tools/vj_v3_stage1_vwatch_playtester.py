#!/usr/bin/env python3
"""
Telemetry-aware Stage 1 -> x03 Arena -> Captain Blue / V-Watch -> Slow/Mach/Zoom
dual-backend (--mcp-stdio) playtester, 4:3 pillar seam detector, and Vulkan vs D3D11
visual parity verifier for Viewtiful Joe (GVFJ08 Rev 0).

Pure Python 3.11+ standard library only (zero third-party packages).
Read-Only Shadow safety: reads verified MEM1 telemetry anchors via read_be_u32
and injects GameCube PAD inputs via inject_pad; never mutates Guest MEM1 RAM.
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
import zlib
from pathlib import Path
from typing import Any, Protocol

# Verified GVFJ08 Rev 0 Memory Anchors (re_data/re_anchors_phase4_gameplay.json)
VJV3_G_SYS_PTR_ADDR = 0x80338F90
VJV3_G_TITLE_CTX_ADDR = 0x8030C9A0
VJV3_PORT0_HELD_ADDR = 0x8026F7B4
VJV3_PORT0_TRIG_ADDR = 0x8026F7B8

VJV3_G_SYS_OFF_FRAME_COUNTER = 0x00B4
VJV3_G_SYS_OFF_DIFFICULTY_UNLOCK = 0x00D4
VJV3_G_SYS_OFF_VFX_BITMASK = 0x0AB8
VJV3_G_SYS_OFF_CAMERA_FOVY = 0x1B8C

VJV3_MEM1_BASE = 0x80000000
VJV3_MEM1_LIMIT = 0x81800000

# Verified g_sys+0xAB8 state bitmasks (DEC-037)
VJV3_MASK_FOREST_LIVE = 0x00008000
VJV3_MASK_TUTORIAL_CARD = 0x00200300
VJV3_MASK_FREE_PRACTICE = 0x00200200

# GameCube PAD button bitmasks
VJV3_PAD_LEFT = 0x0001
VJV3_PAD_RIGHT = 0x0002
VJV3_PAD_DOWN = 0x0004
VJV3_PAD_UP = 0x0008
VJV3_PAD_Z = 0x0010
VJV3_PAD_R = 0x0020
VJV3_PAD_L = 0x0040
VJV3_PAD_A = 0x0100
VJV3_PAD_B = 0x0200
VJV3_PAD_X = 0x0400
VJV3_PAD_Y = 0x0800
VJV3_PAD_START = 0x1000

VJV3_REQUIRED_MCP_TOOLS = frozenset({
    "boot",
    "reset",
    "step_frames",
    "inject_pad",
    "framebuffer_info",
    "screenshot",
    "read_be_u32",
    "read_be_range",
    "read_regs",
    "gx_diag",
    "l10n_diag",
    "audio_diag",
    "iso_info",
    "fst_list",
})


def vj_v3_hex32(addr: int) -> str:
    return f"0x{addr & 0xFFFFFFFF:08X}"


def vj_v3_parse_be_f32_from_u32(raw_u32: int) -> float:
    return float(struct.unpack(">f", struct.pack(">I", raw_u32 & 0xFFFFFFFF))[0])


def vj_v3_expected_ortho_bounds(aspect: str) -> tuple[float, float]:
    if aspect == "16:9":
        ratio = 16.0 / 9.0
    elif aspect == "21:9":
        ratio = 21.0 / 9.0
    else:
        ratio = 4.0 / 3.0
    expanded_w = 480.0 * ratio
    pad_x = (expanded_w - 640.0) * 0.5
    return (-pad_x, 640.0 + pad_x)


def vj_v3_pillar_boundary_fractions(aspect: str) -> tuple[float, float] | None:
    if aspect == "16:9":
        return (0.125, 0.875)
    if aspect == "21:9":
        return (0.1875, 0.8125)
    return None


# ---------------------------------------------------------------------------
# Pure stdlib 24-bit BMP reader/writer and lossless RGB PNG encoder (zlib)
# ---------------------------------------------------------------------------

def vj_v3_write_bmp24(width: int, height: int, rgb_bytes: bytes, out_path: Path) -> None:
    if width <= 0 or height <= 0:
        raise ValueError(f"Invalid BMP dimensions: {width}x{height}")
    expected_len = width * height * 3
    if len(rgb_bytes) != expected_len:
        raise ValueError(f"RGB buffer size mismatch: got {len(rgb_bytes)}, expected {expected_len}")

    row_raw_bytes = width * 3
    row_pad = (4 - (row_raw_bytes % 4)) % 4
    stride = row_raw_bytes + row_pad
    pixel_array_size = stride * height
    file_size = 14 + 40 + pixel_array_size

    file_header = struct.pack("<2sIHHI", b"BM", file_size, 0, 0, 54)
    dib_header = struct.pack(
        "<IIIHHIIIIII",
        40,
        width,
        height,
        1,
        24,
        0,
        pixel_array_size,
        2835,
        2835,
        0,
        0,
    )

    out_path.parent.mkdir(parents=True, exist_ok=True)
    pad_bytes = b"\x00" * row_pad
    rows: list[bytes] = []
    # Bottom-up 24-bit BGR scanlines
    for y in range(height - 1, -1, -1):
        row_start = y * row_raw_bytes
        row_rgb = rgb_bytes[row_start : row_start + row_raw_bytes]
        bgr = bytearray(row_raw_bytes)
        bgr[0::3] = row_rgb[2::3]
        bgr[1::3] = row_rgb[1::3]
        bgr[2::3] = row_rgb[0::3]
        rows.append(bytes(bgr) + pad_bytes)

    out_path.write_bytes(file_header + dib_header + b"".join(rows))


def vj_v3_decode_bmp24(bmp_path: Path) -> tuple[int, int, bytes]:
    data = bmp_path.read_bytes()
    if len(data) < 54 or data[0:2] != b"BM":
        raise ValueError(f"Not a valid BMP file: {bmp_path}")
    pixel_offset = struct.unpack_from("<I", data, 10)[0]
    dib_size = struct.unpack_from("<I", data, 14)[0]
    if dib_size < 40:
        raise ValueError(f"Unsupported BMP DIB header size: {dib_size}")
    width, signed_height = struct.unpack_from("<ii", data, 18)
    planes, bpp, compression = struct.unpack_from("<HHI", data, 26)
    if planes != 1 or bpp != 24 or compression != 0:
        raise ValueError(f"Unsupported BMP format: planes={planes}, bpp={bpp}, comp={compression}")
    if width <= 0 or signed_height == 0:
        raise ValueError(f"Invalid BMP dimensions: {width}x{signed_height}")

    top_down = signed_height < 0
    height = abs(signed_height)
    row_raw_bytes = width * 3
    row_pad = (4 - (row_raw_bytes % 4)) % 4
    stride = row_raw_bytes + row_pad
    if pixel_offset + stride * height > len(data):
        raise ValueError("Truncated BMP pixel payload")

    rgb_out = bytearray(width * height * 3)
    for dst_y in range(height):
        src_y = dst_y if top_down else (height - 1 - dst_y)
        src_off = pixel_offset + src_y * stride
        dst_off = dst_y * row_raw_bytes
        row_bgr = data[src_off : src_off + row_raw_bytes]
        rgb_out[dst_off : dst_off + row_raw_bytes : 3] = row_bgr[2::3]
        rgb_out[dst_off + 1 : dst_off + row_raw_bytes : 3] = row_bgr[1::3]
        rgb_out[dst_off + 2 : dst_off + row_raw_bytes : 3] = row_bgr[0::3]
    return width, height, bytes(rgb_out)


def _vj_v3_png_chunk(chunk_type: bytes, payload: bytes) -> bytes:
    crc = zlib.crc32(chunk_type + payload) & 0xFFFFFFFF
    return struct.pack(">I", len(payload)) + chunk_type + payload + struct.pack(">I", crc)


def vj_v3_encode_png_rgb(width: int, height: int, rgb_bytes: bytes, out_png_path: Path) -> bytes:
    if width <= 0 or height <= 0:
        raise ValueError(f"Invalid PNG dimensions: {width}x{height}")
    row_bytes = width * 3
    if len(rgb_bytes) != row_bytes * height:
        raise ValueError("RGB payload length does not match width * height * 3")

    raw_scanlines = bytearray()
    for y in range(height):
        raw_scanlines.append(0)  # Filter type 0 (None)
        start = y * row_bytes
        raw_scanlines.extend(rgb_bytes[start : start + row_bytes])

    ihdr = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    idat = zlib.compress(bytes(raw_scanlines), level=6)
    png_bytes = (
        b"\x89PNG\r\n\x1a\n"
        + _vj_v3_png_chunk(b"IHDR", ihdr)
        + _vj_v3_png_chunk(b"IDAT", idat)
        + _vj_v3_png_chunk(b"IEND", b"")
    )
    out_png_path.parent.mkdir(parents=True, exist_ok=True)
    out_png_path.write_bytes(png_bytes)
    return png_bytes


# ---------------------------------------------------------------------------
# 4:3 Pillar Vertical Seam Detector & Dual-Backend MAE / PSNR Parity Scorer
# ---------------------------------------------------------------------------

@dataclasses.dataclass(frozen=True)
class VjV3SeamMetrics:
    aspect: str
    width: int
    height: int
    left_boundary_x: int
    right_boundary_x: int
    outside_variance: float
    inside_variance: float
    variance_ratio: float
    edge_step_luma: float
    seam_score: float
    seam_detected: bool
    threshold_used: float


@dataclasses.dataclass(frozen=True)
class VjV3ParityScore:
    width: int
    height: int
    mae: float
    rmse: float
    psnr_db: float
    max_abs_diff: int
    parity_passed: bool
    mae_limit: float
    min_psnr_db: float


def _vj_v3_luma(r: int, g: int, b: int) -> float:
    return 0.299 * float(r) + 0.587 * float(g) + 0.114 * float(b)


def _vj_v3_strip_luma_stats(
    rgb: bytes,
    width: int,
    x_start: int,
    x_end: int,
    y_start: int,
    y_end: int,
) -> tuple[float, float]:
    values: list[float] = []
    for y in range(y_start, y_end):
        row_off = y * width * 3
        for x in range(x_start, x_end):
            idx = row_off + x * 3
            values.append(_vj_v3_luma(rgb[idx], rgb[idx + 1], rgb[idx + 2]))
    if not values:
        return (0.0, 0.0)
    mean_v = sum(values) / float(len(values))
    var_v = sum((v - mean_v) ** 2 for v in values) / float(len(values))
    return (mean_v, var_v)


def vj_v3_detect_pillar_seam(
    width: int,
    height: int,
    rgb_bytes: bytes,
    aspect: str,
    *,
    strip_half_width: int = 8,
    seam_threshold: float = 0.35,
) -> VjV3SeamMetrics:
    bounds = vj_v3_pillar_boundary_fractions(aspect)
    if bounds is None or width < 32 or height < 16:
        return VjV3SeamMetrics(
            aspect=aspect,
            width=width,
            height=height,
            left_boundary_x=0,
            right_boundary_x=width,
            outside_variance=0.0,
            inside_variance=0.0,
            variance_ratio=1.0,
            edge_step_luma=0.0,
            seam_score=0.0,
            seam_detected=False,
            threshold_used=seam_threshold,
        )

    left_x = int(round(bounds[0] * float(width)))
    right_x = int(round(bounds[1] * float(width)))
    strip_w = max(2, min(strip_half_width, left_x - 1, width - right_x - 1))
    y_start = int(round(0.20 * float(height)))
    y_end = max(y_start + 1, int(round(0.80 * float(height))))

    l_out_mean, l_out_var = _vj_v3_strip_luma_stats(rgb_bytes, width, left_x - strip_w, left_x, y_start, y_end)
    l_in_mean, l_in_var = _vj_v3_strip_luma_stats(rgb_bytes, width, left_x, left_x + strip_w, y_start, y_end)
    r_in_mean, r_in_var = _vj_v3_strip_luma_stats(rgb_bytes, width, right_x - strip_w, right_x, y_start, y_end)
    r_out_mean, r_out_var = _vj_v3_strip_luma_stats(rgb_bytes, width, right_x, right_x + strip_w, y_start, y_end)

    outside_var = 0.5 * (l_out_var + r_out_var)
    inside_var = 0.5 * (l_in_var + r_in_var)
    variance_ratio = (inside_var + 1.0) / (outside_var + 1.0)
    edge_step = 0.5 * (abs(l_in_mean - l_out_mean) + abs(r_in_mean - r_out_mean))

    # Normalized seam score combining high-frequency noise variance asymmetry and luminance step.
    var_asym = abs(inside_var - outside_var) / (max(inside_var, outside_var) + 12.0)
    step_norm = min(1.0, edge_step / 24.0)
    seam_score = round(0.65 * var_asym + 0.35 * step_norm, 5)
    seam_detected = seam_score >= seam_threshold

    return VjV3SeamMetrics(
        aspect=aspect,
        width=width,
        height=height,
        left_boundary_x=left_x,
        right_boundary_x=right_x,
        outside_variance=round(outside_var, 4),
        inside_variance=round(inside_var, 4),
        variance_ratio=round(variance_ratio, 4),
        edge_step_luma=round(edge_step, 4),
        seam_score=seam_score,
        seam_detected=seam_detected,
        threshold_used=seam_threshold,
    )


def vj_v3_compare_backend_images(
    vk_width: int,
    vk_height: int,
    vk_rgb: bytes,
    dx_width: int,
    dx_height: int,
    dx_rgb: bytes,
    *,
    mae_limit: float = 4.0,
    min_psnr_db: float = 34.0,
) -> VjV3ParityScore:
    if (vk_width, vk_height) != (dx_width, dx_height):
        raise ValueError(
            f"Backend screenshot dimension mismatch: vulkan={vk_width}x{vk_height}, d3d11={dx_width}x{dx_height}"
        )
    if len(vk_rgb) != len(dx_rgb) or len(vk_rgb) == 0:
        raise ValueError("Backend screenshot byte buffers are empty or mismatched")

    total_channels = len(vk_rgb)
    abs_sum = 0
    sq_sum = 0
    max_diff = 0
    for a, b in zip(vk_rgb, dx_rgb):
        d = abs(a - b)
        abs_sum += d
        sq_sum += d * d
        if d > max_diff:
            max_diff = d

    mae = abs_sum / float(total_channels)
    mse = sq_sum / float(total_channels)
    rmse = math.sqrt(mse)
    if mse <= 1e-12:
        psnr_db = 99.99
    else:
        psnr_db = min(99.99, 20.0 * math.log10(255.0 / rmse))

    passed = (mae <= mae_limit) and (psnr_db >= min_psnr_db)
    return VjV3ParityScore(
        width=vk_width,
        height=vk_height,
        mae=round(mae, 5),
        rmse=round(rmse, 5),
        psnr_db=round(psnr_db, 4),
        max_abs_diff=max_diff,
        parity_passed=passed,
        mae_limit=mae_limit,
        min_psnr_db=min_psnr_db,
    )


# ---------------------------------------------------------------------------
# MCP Client Protocol, Live Subprocess Client, and Deterministic Mock Client
# ---------------------------------------------------------------------------

class VjV3McpClientProtocol(Protocol):
    def request(self, method: str, params: dict[str, Any] | None = None) -> dict[str, Any]: ...
    def notify(self, method: str, params: dict[str, Any] | None = None) -> None: ...
    def call_tool(self, name: str, arguments: dict[str, Any] | None = None) -> dict[str, Any]: ...
    def close(self) -> None: ...


class VjV3McpStdioClient:
    def __init__(self, port_exe: Path, extra_args: list[str] | None = None) -> None:
        cmd = [str(port_exe), "--headless", "--mcp-stdio"]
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
            return json.loads(content[0]["text"])
        return result

    def close(self) -> None:
        if self.proc.stdin:
            try:
                self.proc.stdin.close()
            except OSError:
                pass
        try:
            self.proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            self.proc.wait(timeout=5)


def vj_v3_generate_synthetic_rgb(
    width: int,
    height: int,
    aspect: str,
    *,
    inject_43_seam: bool = False,
    backend_bias: int = 0,
) -> bytes:
    bounds = vj_v3_pillar_boundary_fractions(aspect)
    lx = int(round(bounds[0] * width)) if bounds else 0
    rx = int(round(bounds[1] * width)) if bounds else width
    buf = bytearray(width * height * 3)
    for y in range(height):
        for x in range(width):
            base_r = 46 + ((x * 7 + y * 3) & 15)
            base_g = 72 + ((x * 5 + y * 9) & 15)
            base_b = 54 + ((x * 3 + y * 11) & 15)
            # Uniform film-grain hash across entire widescreen frame when fixed,
            # or confined to centered 4:3 pillar box when inject_43_seam=True.
            grain = (((x * 37 + y * 17) ^ (x >> 1)) & 31) - 16
            in_43_box = (lx <= x < rx)
            if inject_43_seam:
                if in_43_box:
                    r = base_r + grain * 2 + 22
                    g = base_g + grain * 2 + 18
                    b = base_b + grain * 2 + 16
                else:
                    r, g, b = base_r, base_g, base_b
            else:
                r = base_r + grain + backend_bias
                g = base_g + grain + backend_bias
                b = base_b + grain + backend_bias
            idx = (y * width + x) * 3
            buf[idx] = max(0, min(255, r))
            buf[idx + 1] = max(0, min(255, g))
            buf[idx + 2] = max(0, min(255, b))
    return bytes(buf)


class VjV3MockMcpClient:
    """Deterministic in-memory mock MCP server for CI --mock-self-test and unit tests."""

    def __init__(
        self,
        *,
        backend: str = "vulkan",
        aspect: str = "16:9",
        inject_43_seam: bool = False,
        backend_pixel_bias: int = 0,
    ) -> None:
        self.backend = backend
        self.aspect = aspect
        self.inject_43_seam = inject_43_seam
        self.backend_pixel_bias = backend_pixel_bias
        self.closed = False
        self.iso_loaded = False
        self.frame_counter = 0
        self.stage_phase = "BOOT"
        self.title_ctx_u32 = 0x01000100
        self.g_sys_ptr = 0x8026FB80
        self.vfx_bitmask = 0x00000000
        self.camera_fovy = 50.0
        self.current_buttons = 0
        self.combat_strikes = 0
        self.vwatch_unlocked = False
        self.write_attempts = 0
        self.last_screenshot_path: str | None = None

    def request(self, method: str, params: dict[str, Any] | None = None) -> dict[str, Any]:
        if method == "initialize":
            return {
                "jsonrpc": "2.0",
                "id": 1,
                "result": {
                    "protocolVersion": "2025-03-26",
                    "serverInfo": {"name": f"mock-vj-port-{self.backend}", "version": "3.0.0"},
                },
            }
        if method == "ping":
            return {"jsonrpc": "2.0", "id": 2, "result": {}}
        if method == "tools/list":
            tools = [{"name": n} for n in sorted(VJV3_REQUIRED_MCP_TOOLS | {"runtime_diag"})]
            return {"jsonrpc": "2.0", "id": 3, "result": {"tools": tools}}
        raise RuntimeError(f"Unsupported mock method: {method}")

    def notify(self, method: str, params: dict[str, Any] | None = None) -> None:
        return None

    def _advance_mock_state(self, frames: int) -> None:
        self.frame_counter += frames
        btn = self.current_buttons
        if self.stage_phase == "BOOT" and (btn & VJV3_PAD_A):
            self.stage_phase = "TITLE"
            self.title_ctx_u32 = 0x05000000
        elif self.stage_phase == "TITLE" and (btn & (VJV3_PAD_START | VJV3_PAD_A)):
            self.stage_phase = "DIFFICULTY"
            self.title_ctx_u32 = 0x06030000
        elif self.stage_phase == "DIFFICULTY" and (btn & VJV3_PAD_A):
            self.stage_phase = "THEATER"
            self.title_ctx_u32 = 0x07000000
            self.camera_fovy = 50.0
        elif self.stage_phase == "THEATER" and (btn & VJV3_PAD_Z):
            self.stage_phase = "VJ01"
            self.vfx_bitmask = VJV3_MASK_TUTORIAL_CARD
            self.camera_fovy = 30.0
        elif self.stage_phase == "VJ01" and (btn & VJV3_PAD_DOWN):
            self.stage_phase = "VJ01_EXIT"
        elif self.stage_phase == "VJ01_EXIT" and frames >= 120:
            self.stage_phase = "VJ02"
            self.vfx_bitmask = VJV3_MASK_TUTORIAL_CARD
            self.camera_fovy = 30.0
        elif self.stage_phase == "VJ02" and (btn & VJV3_PAD_UP):
            self.stage_phase = "VJ02_EXIT"
        elif self.stage_phase == "VJ02_EXIT" and frames >= 120:
            self.stage_phase = "FREE_PRACTICE"
            self.vfx_bitmask = VJV3_MASK_FREE_PRACTICE
            self.camera_fovy = 50.0
        elif self.stage_phase == "FREE_PRACTICE" and (btn & VJV3_PAD_Z):
            self.stage_phase = "FOREST_X03"
            self.vfx_bitmask = VJV3_MASK_FOREST_LIVE
            self.camera_fovy = 50.0
        elif self.stage_phase == "FOREST_X03":
            if btn & (VJV3_PAD_X | VJV3_PAD_Y):
                self.combat_strikes += 1
            if self.combat_strikes >= 4:
                self.stage_phase = "VWATCH_READY"
                self.vwatch_unlocked = True
                self.vfx_bitmask = VJV3_MASK_FOREST_LIVE | 0x00000100
        elif self.stage_phase == "VWATCH_READY":
            base = VJV3_MASK_FOREST_LIVE | 0x00000100
            if btn & VJV3_PAD_L:
                self.vfx_bitmask = base | 0x00000001  # Slow active bit
            elif btn & VJV3_PAD_R:
                self.vfx_bitmask = base | 0x00000002  # Mach Speed active bit
            elif btn & VJV3_PAD_Z:
                self.vfx_bitmask = base | 0x00000004  # Zoom active bit
            else:
                self.vfx_bitmask = base

    def call_tool(self, name: str, arguments: dict[str, Any] | None = None) -> dict[str, Any]:
        args = arguments or {}
        if name == "write_be_u32":
            self.write_attempts += 1
            raise RuntimeError("Read-Only Shadow violation: write_be_u32 is forbidden")
        if name == "boot":
            self.iso_loaded = True
            self.stage_phase = "BOOT"
            self.frame_counter = 60
            return {"ok": True, "iso_loaded": True}
        if name == "inject_pad":
            self.current_buttons = int(args.get("buttons", 0))
            return {"ok": True, "buttons": self.current_buttons}
        if name == "step_frames":
            frames = int(args.get("frames", 1))
            self._advance_mock_state(frames)
            return {"ok": True, "frames_stepped": frames, "frame_counter": self.frame_counter}
        if name == "read_be_u32":
            addr = int(str(args.get("address", "0x0")), 16)
            val = 0
            if addr == VJV3_G_SYS_PTR_ADDR:
                val = self.g_sys_ptr
            elif addr == VJV3_G_TITLE_CTX_ADDR:
                val = self.title_ctx_u32
            elif addr == self.g_sys_ptr + VJV3_G_SYS_OFF_FRAME_COUNTER:
                val = self.frame_counter
            elif addr == self.g_sys_ptr + VJV3_G_SYS_OFF_VFX_BITMASK:
                val = self.vfx_bitmask
            elif addr == self.g_sys_ptr + VJV3_G_SYS_OFF_CAMERA_FOVY:
                val = struct.unpack(">I", struct.pack(">f", self.camera_fovy))[0]
            return {"ok": True, "value": val, "value_hex": vj_v3_hex32(val)}
        if name == "gx_diag":
            left, right = vj_v3_expected_ortho_bounds(self.aspect)
            return {
                "ok": True,
                "backend": self.backend,
                "ortho_left": left,
                "ortho_right": right,
                "draws": self.frame_counter * 120,
            }
        if name == "runtime_diag":
            return {
                "ok": True,
                "phase": self.stage_phase,
                "vwatch_unlocked": self.vwatch_unlocked,
                "x03_enemies_remaining": max(0, 3 - (self.combat_strikes // 2)),
            }
        if name == "l10n_diag":
            return {"active_locale": "en_US", "overlay_text_count": 1, "iso_loaded": self.iso_loaded}
        if name == "audio_diag":
            return {"sample_rate_hz": 32000, "muted": False, "ax_nonzero": 4480000}
        if name == "screenshot":
            out_path = Path(str(args.get("path", "mock.bmp")))
            w = 320 if self.aspect == "16:9" else (384 if self.aspect == "21:9" else 256)
            h = 180 if self.aspect == "16:9" else (164 if self.aspect == "21:9" else 192)
            rgb = vj_v3_generate_synthetic_rgb(
                w, h, self.aspect,
                inject_43_seam=self.inject_43_seam,
                backend_bias=self.backend_pixel_bias,
            )
            vj_v3_write_bmp24(w, h, rgb, out_path)
            self.last_screenshot_path = str(out_path)
            return {"ok": True, "path": str(out_path), "width": w, "height": h}
        return {"ok": True}

    def close(self) -> None:
        self.closed = True


# ---------------------------------------------------------------------------
# Stateful Stage 1 -> x03 Arena -> Captain Blue / V-Watch Playtester
# ---------------------------------------------------------------------------

@dataclasses.dataclass
class VjV3PlaytestConfig:
    backend: str = "vulkan"
    aspect: str = "16:9"
    max_insns_per_frame: int = 2000000
    tutorial_settle_frames: int = 180
    max_arena_cycles: int = 12
    seam_threshold: float = 0.35


class VjV3Stage1VwatchPlaytester:
    def __init__(self, client: VjV3McpClientProtocol, config: VjV3PlaytestConfig) -> None:
        self.client = client
        self.config = config
        self.milestones: list[str] = []

    def _read_u32(self, addr: int) -> int:
        res = self.client.call_tool("read_be_u32", {"address": vj_v3_hex32(addr)})
        if not res.get("ok"):
            raise RuntimeError(f"read_be_u32({vj_v3_hex32(addr)}) failed: {res}")
        if isinstance(res.get("value"), int):
            return int(res["value"]) & 0xFFFFFFFF
        return int(str(res.get("value_hex", "0x0")), 16) & 0xFFFFFFFF

    def probe_telemetry(self) -> dict[str, Any]:
        g_sys_ptr = self._read_u32(VJV3_G_SYS_PTR_ADDR)
        title_ctx = self._read_u32(VJV3_G_TITLE_CTX_ADDR)
        out: dict[str, Any] = {
            "g_sys_ptr": vj_v3_hex32(g_sys_ptr),
            "g_sys_valid": False,
            "title_ctx": vj_v3_hex32(title_ctx),
            "frame_counter": 0,
            "vfx_bitmask": 0,
            "camera_fovy_deg": None,
        }
        if VJV3_MEM1_BASE <= g_sys_ptr < (VJV3_MEM1_LIMIT - 0x2000):
            out["g_sys_valid"] = True
            out["frame_counter"] = self._read_u32(g_sys_ptr + VJV3_G_SYS_OFF_FRAME_COUNTER)
            out["vfx_bitmask"] = self._read_u32(g_sys_ptr + VJV3_G_SYS_OFF_VFX_BITMASK)
            raw_fovy = self._read_u32(g_sys_ptr + VJV3_G_SYS_OFF_CAMERA_FOVY)
            fovy = vj_v3_parse_be_f32_from_u32(raw_fovy)
            out["camera_fovy_deg"] = round(fovy, 4) if math.isfinite(fovy) else None
        return out

    def _pulse(self, buttons: int, hold_frames: int = 4, release_frames: int = 2) -> None:
        self.client.call_tool("inject_pad", {"port": 0, "buttons": buttons})
        self.client.call_tool(
            "step_frames",
            {"frames": hold_frames, "max_insns_per_frame": self.config.max_insns_per_frame},
        )
        self.client.call_tool("inject_pad", {"port": 0, "buttons": 0})
        if release_frames > 0:
            self.client.call_tool(
                "step_frames",
                {"frames": release_frames, "max_insns_per_frame": self.config.max_insns_per_frame},
            )

    def _step(self, frames: int) -> None:
        self.client.call_tool(
            "step_frames",
            {"frames": frames, "max_insns_per_frame": self.config.max_insns_per_frame},
        )

    def verify_handshake(self) -> dict[str, Any]:
        init_resp = self.client.request(
            "initialize",
            {
                "protocolVersion": "2025-03-26",
                "capabilities": {},
                "clientInfo": {"name": "vj-v3-stage1-vwatch-playtester", "version": "3.0.0"},
            },
        )
        self.client.notify("notifications/initialized")
        self.client.request("ping")
        tools_resp = self.client.request("tools/list")
        tools = {t.get("name") for t in tools_resp.get("result", {}).get("tools", []) if isinstance(t, dict)}
        missing = sorted(VJV3_REQUIRED_MCP_TOOLS - tools)
        if missing:
            raise RuntimeError(f"Missing required MCP tools: {missing}")
        self.milestones.append("HANDSHAKE_OK")
        return {
            "server_info": init_resp.get("result", {}).get("serverInfo", {}),
            "tool_count": len(tools),
            "has_runtime_diag": "runtime_diag" in tools,
        }

    def run_to_vwatch_and_capture(self, iso_path: Path | None, out_dir: Path) -> dict[str, Any]:
        out_dir.mkdir(parents=True, exist_ok=True)
        handshake = self.verify_handshake()

        boot_args: dict[str, Any] = {}
        if iso_path is not None:
            boot_args["iso_path"] = str(iso_path)
        self.client.call_tool("boot", boot_args)
        self.milestones.append("BOOT_OK")

        # 1. Progressive Scan -> Title Screen (0x05000000)
        self._step(30)
        self._pulse(VJV3_PAD_A, hold_frames=6, release_frames=10)
        tel = self.probe_telemetry()
        self.milestones.append(f"TITLE_REACHED:{tel['title_ctx']}")

        # 2. Title -> Difficulty Select (0x06xxxxxx) -> New Game -> Theater 3D
        self._pulse(VJV3_PAD_START, hold_frames=6, release_frames=10)
        self._pulse(VJV3_PAD_A, hold_frames=6, release_frames=10)
        self.milestones.append("THEATER_REACHED")

        # 3. Theater 3D cutscene skip via Z (0x0010) -> VJ01/06
        self._pulse(VJV3_PAD_Z, hold_frames=6, release_frames=10)
        tel_vj01 = self.probe_telemetry()
        self.milestones.append(f"VJ01_ENTERED:{vj_v3_hex32(tel_vj01['vfx_bitmask'])}")

        # 4. VJ01/06 (DOWN 0x0004 + 180f settle) -> VJ02/06
        self._pulse(VJV3_PAD_DOWN, hold_frames=8, release_frames=0)
        self._step(self.config.tutorial_settle_frames)
        tel_vj02 = self.probe_telemetry()
        self.milestones.append(f"VJ02_ENTERED:{vj_v3_hex32(tel_vj02['vfx_bitmask'])}")

        # 5. VJ02/06 (UP 0x0008 + 180f settle) -> Free Practice Room (0x00200200)
        self._pulse(VJV3_PAD_UP, hold_frames=8, release_frames=0)
        self._step(self.config.tutorial_settle_frames)
        tel_prac = self.probe_telemetry()
        self.milestones.append(f"FREE_PRACTICE_ENTERED:{vj_v3_hex32(tel_prac['vfx_bitmask'])}")

        # 6. Free Practice Room exit via Z (0x0010) -> Live Stage 1 Forest (0x00008000)
        self._pulse(VJV3_PAD_Z, hold_frames=6, release_frames=10)
        tel_forest = self.probe_telemetry()
        self.milestones.append(f"FOREST_LIVE:{vj_v3_hex32(tel_forest['vfx_bitmask'])}")

        # 7. Stateful x03 Bia-ky lock-in arena combat & Captain Blue / V-Watch progression:
        #    Alternates facing right/left with dodge-counter cadence and short thorn-avoidance retreats.
        vwatch_detected = False
        arena_cycles_executed = 0
        for cycle in range(self.config.max_arena_cycles):
            arena_cycles_executed = cycle + 1
            face_btn = VJV3_PAD_RIGHT if (cycle % 2 == 0) else VJV3_PAD_LEFT
            dodge_btn = VJV3_PAD_DOWN if (cycle % 2 == 0) else VJV3_PAD_UP
            # Dodge high/low Bia-ky swing, then counter-strike with punch/kick cadence
            self._pulse(dodge_btn, hold_frames=6, release_frames=2)
            self._pulse(face_btn | VJV3_PAD_X, hold_frames=6, release_frames=4)
            self._pulse(face_btn | VJV3_PAD_Y, hold_frames=6, release_frames=4)
            # Periodic left retreat step every 3rd cycle to avoid stalling on right-side thorns
            if cycle % 3 == 2:
                self._pulse(VJV3_PAD_LEFT, hold_frames=10, release_frames=4)

            tel_now = self.probe_telemetry()
            rt_diag: dict[str, Any] = {}
            if handshake["has_runtime_diag"]:
                rt_diag = self.client.call_tool("runtime_diag", {})
            if bool(rt_diag.get("vwatch_unlocked")) or (
                tel_now["vfx_bitmask"] != VJV3_MASK_FOREST_LIVE
                and (tel_now["vfx_bitmask"] & VJV3_MASK_FOREST_LIVE) != 0
            ):
                vwatch_detected = True
                break

        self.milestones.append(f"VWATCH_DETECTED:{vwatch_detected}:cycles={arena_cycles_executed}")

        # 8. Probe Slow (L), Mach Speed (R), Zoom (Z) VFX bitmasks & capture screenshots
        vfx_probes: dict[str, dict[str, Any]] = {}
        capture_paths: dict[str, str] = {}
        seam_results: dict[str, dict[str, Any]] = {}

        for label, pad_mask in (
            ("forest_base", 0),
            ("vfx_slow_L", VJV3_PAD_L),
            ("vfx_mach_R", VJV3_PAD_R),
            ("vfx_zoom_Z", VJV3_PAD_Z),
        ):
            self.client.call_tool("inject_pad", {"port": 0, "buttons": pad_mask})
            self._step(8)
            tel_vfx = self.probe_telemetry()
            bmp_path = out_dir / f"{self.config.backend}_{self.config.aspect.replace(':', 'x')}_{label}.bmp"
            png_path = bmp_path.with_suffix(".png")
            self.client.call_tool("screenshot", {"path": str(bmp_path)})
            w, h, rgb = vj_v3_decode_bmp24(bmp_path)
            vj_v3_encode_png_rgb(w, h, rgb, png_path)
            seam = vj_v3_detect_pillar_seam(
                w, h, rgb, self.config.aspect, seam_threshold=self.config.seam_threshold
            )
            vfx_probes[label] = {
                "vfx_bitmask": vj_v3_hex32(tel_vfx["vfx_bitmask"]),
                "frame_counter": tel_vfx["frame_counter"],
                "camera_fovy_deg": tel_vfx["camera_fovy_deg"],
            }
            capture_paths[label] = str(png_path)
            seam_results[label] = dataclasses.asdict(seam)
            self.client.call_tool("inject_pad", {"port": 0, "buttons": 0})

        gx_diag = self.client.call_tool("gx_diag", {})
        exp_left, exp_right = vj_v3_expected_ortho_bounds(self.config.aspect)
        ortho_ok = (
            abs(float(gx_diag.get("ortho_left", 0.0)) - exp_left) <= 1.5
            and abs(float(gx_diag.get("ortho_right", 640.0)) - exp_right) <= 1.5
        )

        any_seam_detected = any(bool(s["seam_detected"]) for s in seam_results.values())
        return {
            "backend": self.config.backend,
            "aspect": self.config.aspect,
            "handshake": handshake,
            "milestones": list(self.milestones),
            "vwatch_detected": vwatch_detected,
            "arena_cycles_executed": arena_cycles_executed,
            "vfx_probes": vfx_probes,
            "ortho_bounds_ok": ortho_ok,
            "any_seam_detected": any_seam_detected,
            "seam_results": seam_results,
            "capture_pngs": capture_paths,
        }


def vj_v3_run_mock_self_test(out_dir: Path) -> dict[str, Any]:
    aspect_reports: dict[str, Any] = {}
    all_passed = True

    for aspect in ("16:9", "21:9"):
        vk_client = VjV3MockMcpClient(backend="vulkan", aspect=aspect, inject_43_seam=False, backend_pixel_bias=0)
        dx_client = VjV3MockMcpClient(backend="d3d11", aspect=aspect, inject_43_seam=False, backend_pixel_bias=1)

        vk_res = VjV3Stage1VwatchPlaytester(
            vk_client, VjV3PlaytestConfig(backend="vulkan", aspect=aspect)
        ).run_to_vwatch_and_capture(None, out_dir / f"mock_{aspect.replace(':', 'x')}_vk")
        dx_res = VjV3Stage1VwatchPlaytester(
            dx_client, VjV3PlaytestConfig(backend="d3d11", aspect=aspect)
        ).run_to_vwatch_and_capture(None, out_dir / f"mock_{aspect.replace(':', 'x')}_dx")

        vk_client.close()
        dx_client.close()

        # Compare Vulkan vs D3D11 BMP captures for forest_base
        vk_bmp = Path(vk_res["capture_pngs"]["forest_base"]).with_suffix(".bmp")
        dx_bmp = Path(dx_res["capture_pngs"]["forest_base"]).with_suffix(".bmp")
        vw, vh, vrgb = vj_v3_decode_bmp24(vk_bmp)
        dw, dh, drgb = vj_v3_decode_bmp24(dx_bmp)
        parity = vj_v3_compare_backend_images(vw, vh, vrgb, dw, dh, drgb)

        # Negative control: intentionally injected 4:3 seam MUST be detected
        seam_rgb = vj_v3_generate_synthetic_rgb(vw, vh, aspect, inject_43_seam=True)
        neg_seam = vj_v3_detect_pillar_seam(vw, vh, seam_rgb, aspect)

        aspect_ok = (
            vk_res["vwatch_detected"]
            and dx_res["vwatch_detected"]
            and vk_res["ortho_bounds_ok"]
            and dx_res["ortho_bounds_ok"]
            and not vk_res["any_seam_detected"]
            and not dx_res["any_seam_detected"]
            and parity.parity_passed
            and neg_seam.seam_detected
        )
        if not aspect_ok:
            all_passed = False

        aspect_reports[aspect] = {
            "ok": aspect_ok,
            "vulkan": vk_res,
            "d3d11": dx_res,
            "dual_backend_parity": dataclasses.asdict(parity),
            "negative_control_seam_detected": neg_seam.seam_detected,
            "negative_control_seam_score": neg_seam.seam_score,
        }

    report = {
        "mode": "mock_self_test",
        "overall_ok": all_passed,
        "aspects": aspect_reports,
    }
    report_path = out_dir / "vj_v3_playtester_mock_report.json"
    report_path.write_text(json.dumps(report, indent=2, allow_nan=False) + "\n", encoding="utf-8")
    return report


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Viewtiful Joe v3 Stage 1 -> x03 Arena -> V-Watch dual-backend MCP playtester & seam verifier"
    )
    parser.add_argument("--port-exe", type=Path, default=None, help="Path to vj_port.exe")
    parser.add_argument("--iso", type=Path, default=None, help="Path to legal GVFJ08 ISO image")
    parser.add_argument("--backends", nargs="+", default=["d3d11", "vulkan"], choices=["d3d11", "vulkan"])
    parser.add_argument("--aspects", nargs="+", default=["16:9", "21:9"], choices=["4:3", "16:9", "21:9"])
    parser.add_argument("--out-dir", type=Path, default=None, help="Directory for PNG captures and JSON report")
    parser.add_argument("--mock-self-test", action="store_true", help="Run full offline CI self-test without ISO")
    args = parser.parse_args(argv)

    if args.mock_self_test:
        if args.out_dir is not None:
            report = vj_v3_run_mock_self_test(args.out_dir)
        else:
            with tempfile.TemporaryDirectory(prefix="vj_v3_mock_") as tmp:
                report = vj_v3_run_mock_self_test(Path(tmp))
        print(json.dumps({"mode": "mock_self_test", "overall_ok": report["overall_ok"]}, indent=2))
        return 0 if report["overall_ok"] else 1

    if args.port_exe is None or args.iso is None:
        parser.error("Live mode requires both --port-exe and --iso (or pass --mock-self-test for offline CI).")

    out_dir = args.out_dir if args.out_dir is not None else Path("vj_v3_playtest_output")
    out_dir.mkdir(parents=True, exist_ok=True)
    summary: dict[str, Any] = {"mode": "live_mcp", "runs": {}, "parity": {}}
    overall_ok = True

    for aspect in args.aspects:
        per_backend: dict[str, dict[str, Any]] = {}
        for backend in args.backends:
            client = VjV3McpStdioClient(args.port_exe, ["--backend", backend, "--aspect", aspect])
            try:
                runner = VjV3Stage1VwatchPlaytester(
                    client, VjV3PlaytestConfig(backend=backend, aspect=aspect)
                )
                res = runner.run_to_vwatch_and_capture(args.iso, out_dir / f"{backend}_{aspect.replace(':', 'x')}")
                per_backend[backend] = res
                if not res["ortho_bounds_ok"] or res["any_seam_detected"]:
                    overall_ok = False
            finally:
                client.close()
        summary["runs"][aspect] = per_backend

        if "vulkan" in per_backend and "d3d11" in per_backend:
            vk_bmp = Path(per_backend["vulkan"]["capture_pngs"]["forest_base"]).with_suffix(".bmp")
            dx_bmp = Path(per_backend["d3d11"]["capture_pngs"]["forest_base"]).with_suffix(".bmp")
            vw, vh, vrgb = vj_v3_decode_bmp24(vk_bmp)
            dw, dh, drgb = vj_v3_decode_bmp24(dx_bmp)
            parity = vj_v3_compare_backend_images(vw, vh, vrgb, dw, dh, drgb)
            summary["parity"][aspect] = dataclasses.asdict(parity)
            if not parity.parity_passed:
                overall_ok = False

    summary["overall_ok"] = overall_ok
    (out_dir / "vj_v3_live_playtest_report.json").write_text(
        json.dumps(summary, indent=2, allow_nan=False) + "\n", encoding="utf-8"
    )
    print(json.dumps({"mode": "live_mcp", "overall_ok": overall_ok}, indent=2))
    return 0 if overall_ok else 1


if __name__ == "__main__":
    raise SystemExit(main())

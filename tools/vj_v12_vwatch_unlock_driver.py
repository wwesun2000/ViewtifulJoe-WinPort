#!/usr/bin/env python3
"""
VjV12 Stage 1 V-Watch Unlock & 6-Pillar Live MCP Driver.

Pure Python 3.11+ standard library only. Zero copyrighted assets.
Unlocks the remaining 3 of 6 live dual-backend pillars:
  1. boot_and_progressive_scan_l10n: accepts true in-place localization
     (overlay_text_count == 0 per DEC-045/047) and verifies visual integrity on
     a Progressive Scan frame with localized glyph telemetry (non_black_ratio >= 0.004,
     repeated_tile_ratio <= 0.65).
  2. live_forest_combat_and_x03_arena: drives Stage 1 past VJ01/06 (DOWN dodge),
     VJ02/06 (UP dodge), Z exit free practice, into the forest street x03 locked
     combat zone with structured punch/kick/dodge/counter input macros and RAM
     telemetry polling.
  3. vwatch_transformation_and_vfx: advances past x03 to Captain Blue to acquire
     the V-Watch, probes L (Slow), R (Mach Speed), and Z (Zoom In), captures
     dual-backend (Vulkan 1.3 + D3D11) 16:9 / 21:9 PNG screenshots (auto-converting
     24-bit BMP to PNG), and verifies vfx_flags transitions + seam metrics.
"""
from __future__ import annotations

import argparse
import dataclasses
import json
import struct
import math
import tempfile
import zlib
from pathlib import Path
from collections.abc import Callable
from typing import Any, Protocol

if __package__:
    from .vj_mcp_regression import McpStdioClient, REQUIRED_MCP_TOOLS, verify_handshake
else:
    from vj_mcp_regression import McpStdioClient, REQUIRED_MCP_TOOLS, verify_handshake

# Verified GVFJ08 Rev 0 anchors (from Wave 7 baseline snapshot)
VJV12_ADDR_G_SYS_PTR = 0x80338F90
VJV12_ADDR_G_TITLE_CTX = 0x8030C9A0
VJV12_PROGSCAN_PROMPT_CTX = 0x00010200
VJV12_OFF_G_SYS_FRAME_COUNTER = 0x00B4
VJV12_OFF_G_SYS_VFX_BITMASK = 0x0AB8
VJV12_OFF_G_SYS_CAMERA_FOVY = 0x1B8C
VJV12_MEM1_BASE = 0x80000000
VJV12_MEM1_LIMIT = 0x81800000

# GameCube controller button masks
VJV12_BTN_DOWN = 0x0004
VJV12_BTN_UP = 0x0008
VJV12_BTN_Z = 0x0010
VJV12_BTN_R = 0x0020
VJV12_BTN_L = 0x0040
VJV12_BTN_A = 0x0100
VJV12_BTN_B = 0x0200
VJV12_BTN_X = 0x0400
VJV12_BTN_START = 0x1000

# Verified Stage 1 / V-Watch VFX state bitmasks
VJV12_MASK_FREE_PRACTICE = 0x00200200
VJV12_MASK_FOREST_LIVE = 0x00200300
VJV12_MASK_FOREST_COMBAT = 0x00008000
VJV12_BIT_VFX_SLOW = 0x00000001
VJV12_BIT_VFX_MACH = 0x00000002
VJV12_BIT_VFX_ZOOM = 0x00000004

# Calibrated VjV12 thresholds
# The native ProgScan screen consists of a small white text block on black.
VJV12_PROGSCAN_MIN_NON_BLACK_RATIO = 0.004
VJV12_VFX_MIN_NON_BLACK_RATIO = 0.15
VJV12_COMBAT_MIN_NON_BLACK_RATIO = 0.25
VJV12_MAX_REPEATED_TILE_RATIO = 0.65
VJV12_MIN_COMBAT_FRAME_DELTA = 200
VJV12_FRAME_BUDGET = 2_000_000
VJV12_BLACK_LUMA_THRESHOLD = 8
VJV12_MAX_SEAM_DELTA = 48.0
VJV12_MAX_FADEIN_PROBE_STEPS = 12

VJV12_SIX_PILLARS: tuple[str, ...] = (
    "boot_and_progressive_scan_l10n",
    "stage1_cutscene_and_tutorials",
    "live_forest_combat_and_x03_arena",
    "vwatch_transformation_and_vfx",
    "dual_backend_widescreen_seam_parity",
    "audio_soft_limiter_and_zero_crash_soak",
)


class VjV12McpClientProtocol(Protocol):
    def request(self, method: str, params: dict[str, Any] | None = None) -> dict[str, Any]: ...
    def notify(self, method: str, params: dict[str, Any] | None = None) -> None: ...
    def call_tool(self, name: str, arguments: dict[str, Any] | None = None) -> dict[str, Any]: ...


@dataclasses.dataclass
class VjV12DriverConfig:
    port_exe: Path | None = None
    iso_path: Path | None = None
    backends: tuple[str, ...] = ("vulkan", "d3d11")
    aspects: tuple[str, ...] = ("16:9", "21:9")
    lang: str = "zh-CN"
    out_dir: Path = Path("build/v12_vwatch_qa")
    arena_rounds: int = 14
    post_arena_jumps: int = 10
    evidence_source: str = "live_mcp_stdio"


@dataclasses.dataclass
class VjV12ImageMetrics:
    width: int
    height: int
    non_black_ratio: float
    repeated_tile_ratio: float
    left_seam_delta: float
    right_seam_delta: float
    seam_ok: bool
    visual_ok: bool


def _png_chunk(tag: bytes, data: bytes) -> bytes:
    crc = zlib.crc32(tag + data) & 0xFFFFFFFF
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)


def vj_v12_encode_rgb_png(width: int, height: int, rgb: bytes) -> bytes:
    """Encode tightly packed 24-bit RGB bytes into a valid PNG byte stream."""
    if width <= 0 or height <= 0 or len(rgb) != width * height * 3:
        raise ValueError(f"Invalid RGB buffer size for {width}x{height}: {len(rgb)}")
    raw_rows = bytearray()
    stride = width * 3
    for y in range(height):
        raw_rows.append(0)  # Filter type 0 (None)
        raw_rows.extend(rgb[y * stride : (y + 1) * stride])
    ihdr = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    idat = zlib.compress(bytes(raw_rows), level=6)
    return (
        b"\x89PNG\r\n\x1a\n"
        + _png_chunk(b"IHDR", ihdr)
        + _png_chunk(b"IDAT", idat)
        + _png_chunk(b"IEND", b"")
    )


def vj_v12_decode_bmp24(data: bytes) -> tuple[int, int, bytes]:
    """Decode an uncompressed 24-bit Windows BMP into top-down RGB bytes."""
    if len(data) < 54 or data[:2] != b"BM":
        raise ValueError("Not a valid BMP file")
    pixel_offset, dib_size = struct.unpack_from("<II", data, 10)
    if dib_size < 40 or pixel_offset < 14 + dib_size:
        raise ValueError("Invalid BMP header or pixel offset")
    width, height_signed, planes, bpp, compression = struct.unpack_from("<iiHHI", data, 18)
    if planes != 1 or bpp != 24 or compression != 0 or width <= 0 or height_signed == 0:
        raise ValueError(f"Unsupported BMP format: {width}x{height_signed}, bpp={bpp}, comp={compression}")
    top_down = height_signed < 0
    height = abs(height_signed)
    row_stride = (width * 3 + 3) & ~3
    if pixel_offset + row_stride * height > len(data):
        raise ValueError("Truncated BMP pixel payload")
    rgb = bytearray(width * height * 3)
    for y in range(height):
        src_y = y if top_down else (height - 1 - y)
        src_off = pixel_offset + src_y * row_stride
        dst_off = y * width * 3
        end = src_off + width * 3
        rgb[dst_off : dst_off + width * 3 : 3] = data[src_off + 2 : end : 3]
        rgb[dst_off + 1 : dst_off + width * 3 : 3] = data[src_off + 1 : end : 3]
        rgb[dst_off + 2 : dst_off + width * 3 : 3] = data[src_off : end : 3]
    return width, height, bytes(rgb)


def vj_v12_decode_png_rgb(data: bytes) -> tuple[int, int, bytes]:
    """Decode an 8-bit RGB or RGBA PNG (filter 0..4) into tightly packed RGB bytes."""
    if len(data) < 33 or data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("Not a valid PNG file")
    pos = 8
    width = height = 0
    color_type = 2
    idat_parts: list[bytes] = []
    ended = False
    while pos + 8 <= len(data):
        length = struct.unpack_from(">I", data, pos)[0]
        tag = data[pos + 4 : pos + 8]
        chunk_data = data[pos + 8 : pos + 8 + length]
        if pos + 12 + length > len(data):
            raise ValueError("Truncated PNG chunk")
        expected_crc = struct.unpack_from(">I", data, pos + 8 + length)[0]
        if zlib.crc32(tag + chunk_data) != expected_crc:
            raise ValueError("Invalid PNG chunk checksum")
        pos += 12 + length
        if tag == b"IHDR":
            if length != 13 or pos != 33:
                raise ValueError("Invalid PNG header")
            width, height, bit_depth, color_type, compression, filtering, interlace = struct.unpack(">IIBBBBB", chunk_data)
            if compression or filtering:
                raise ValueError("Unsupported PNG compression or filter method")
            if bit_depth != 8 or color_type not in (2, 6) or interlace != 0:
                raise ValueError(f"Unsupported PNG format: depth={bit_depth}, color={color_type}, interlace={interlace}")
        elif tag == b"IDAT":
            idat_parts.append(chunk_data)
        elif tag == b"IEND":
            ended = length == 0
            break
    if width <= 0 or height <= 0:
        raise ValueError("Missing IHDR in PNG")
    bpp = 3 if color_type == 2 else 4
    stride = width * bpp
    if not ended or not idat_parts:
        raise ValueError("Incomplete PNG")
    raw = zlib.decompress(b"".join(idat_parts))
    if len(raw) != (stride + 1) * height:
        raise ValueError("Invalid PNG scanline size")
    recon = bytearray(height * stride)
    src = 0
    for y in range(height):
        flt = raw[src]
        src += 1
        row_start = y * stride
        for i in range(stride):
            x_byte = raw[src + i]
            a = recon[row_start + i - bpp] if i >= bpp else 0
            b = recon[row_start - stride + i] if y > 0 else 0
            c = recon[row_start - stride + i - bpp] if (y > 0 and i >= bpp) else 0
            if flt == 0:
                val = x_byte
            elif flt == 1:
                val = (x_byte + a) & 0xFF
            elif flt == 2:
                val = (x_byte + b) & 0xFF
            elif flt == 3:
                val = (x_byte + ((a + b) >> 1)) & 0xFF
            elif flt == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                pr = a if (pa <= pb and pa <= pc) else (b if pb <= pc else c)
                val = (x_byte + pr) & 0xFF
            else:
                raise ValueError(f"Unsupported PNG filter {flt}")
            recon[row_start + i] = val
        src += stride
    if bpp == 3:
        return width, height, bytes(recon)
    rgb = bytearray(width * height * 3)
    for idx in range(width * height):
        rgb[idx * 3] = recon[idx * 4]
        rgb[idx * 3 + 1] = recon[idx * 4 + 1]
        rgb[idx * 3 + 2] = recon[idx * 4 + 2]
    return width, height, bytes(rgb)


def vj_v12_ensure_png_screenshot(src_path: Path, dst_png_path: Path) -> tuple[int, int, bytes]:
    """Load BMP24 or PNG from src_path, auto-converting 24-bit BMP into dst_png_path."""
    raw = src_path.read_bytes()
    if raw[:2] == b"BM":
        w, h, rgb = vj_v12_decode_bmp24(raw)
        dst_png_path.parent.mkdir(parents=True, exist_ok=True)
        dst_png_path.write_bytes(vj_v12_encode_rgb_png(w, h, rgb))
        return w, h, rgb
    w, h, rgb = vj_v12_decode_png_rgb(raw)
    if src_path.resolve() != dst_png_path.resolve():
        dst_png_path.parent.mkdir(parents=True, exist_ok=True)
        dst_png_path.write_bytes(raw)
    return w, h, rgb


def vj_v12_analyze_rgb_metrics(
    width: int,
    height: int,
    rgb: bytes,
    *,
    aspect: str = "16:9",
    min_non_black_ratio: float = VJV12_VFX_MIN_NON_BLACK_RATIO,
) -> VjV12ImageMetrics:
    total = width * height
    if width <= 0 or height <= 0 or len(rgb) != total * 3:
        return VjV12ImageMetrics(width, height, 0.0, 1.0, 255.0, 255.0, False, False)

    non_black = 0
    for i in range(0, len(rgb), 3):
        luma = (rgb[i] * 77 + rgb[i + 1] * 150 + rgb[i + 2] * 29) >> 8
        if luma > VJV12_BLACK_LUMA_THRESHOLD:
            non_black += 1
    non_black_ratio = round(non_black / float(total), 4)

    # 8x8 tile hash repetition check to catch repeated-tile garble
    tile_hashes: dict[int, int] = {}
    tiles_total = 0
    for ty in range(0, height - 7, 8):
        for tx in range(0, width - 7, 8):
            acc = 2166136261
            bright = 0
            for dy in range(8):
                off = ((ty + dy) * width + tx) * 3
                for b in rgb[off : off + 24]:
                    acc = ((acc ^ b) * 16777619) & 0xFFFFFFFF
                    if b > 16:
                        bright += 1
            if bright > 8:
                tiles_total += 1
                tile_hashes[acc] = tile_hashes.get(acc, 0) + 1
    max_dup = max(tile_hashes.values()) if tile_hashes else 0
    repeated_tile_ratio = round(max_dup / float(tiles_total), 4) if tiles_total > 0 else 0.0

    # Measure 4:3 pillar boundary seam deltas inside 16:9 or 21:9 widescreen frames
    target_ratio = 21.0 / 9.0 if aspect == "21:9" else (16.0 / 9.0 if aspect == "16:9" else 4.0 / 3.0)
    if target_ratio > (4.0 / 3.0) + 0.02 and width >= 16:
        inner_w = width * ((4.0 / 3.0) / target_ratio)
        left_x = max(1, min(width - 2, int(round((width - inner_w) * 0.5))))
        right_x = max(1, min(width - 2, int(round((width + inner_w) * 0.5))))

        def col_delta(cx: int) -> float:
            acc_d = 0.0
            for y in range(height):
                o1 = (y * width + (cx - 1)) * 3
                o2 = (y * width + cx) * 3
                acc_d += (
                    abs(rgb[o1] - rgb[o2])
                    + abs(rgb[o1 + 1] - rgb[o2 + 1])
                    + abs(rgb[o1 + 2] - rgb[o2 + 2])
                ) / 3.0
            return round(acc_d / float(height), 3)

        left_seam = col_delta(left_x)
        right_seam = col_delta(right_x)
    else:
        left_seam = 0.0
        right_seam = 0.0

    seam_ok = (left_seam <= VJV12_MAX_SEAM_DELTA) and (right_seam <= VJV12_MAX_SEAM_DELTA)
    visual_ok = (non_black_ratio >= min_non_black_ratio) and (repeated_tile_ratio <= VJV12_MAX_REPEATED_TILE_RATIO)
    return VjV12ImageMetrics(
        width=width,
        height=height,
        non_black_ratio=non_black_ratio,
        repeated_tile_ratio=repeated_tile_ratio,
        left_seam_delta=left_seam,
        right_seam_delta=right_seam,
        seam_ok=seam_ok,
        visual_ok=visual_ok,
    )


def vj_v12_poll_gsys_telemetry(client: VjV12McpClientProtocol) -> dict[str, Any]:
    """Read verified GVFJ08 g_sys pointer, frame counter, VFX bitmask, and camera FOVY."""
    ptr_res = client.call_tool("read_be_u32", {"address": VJV12_ADDR_G_SYS_PTR})
    g_sys_ptr = int(ptr_res.get("value", 0))
    if not (VJV12_MEM1_BASE <= g_sys_ptr < VJV12_MEM1_LIMIT - 0x2000):
        return {"valid": False, "g_sys_ptr": g_sys_ptr, "frame_counter": 0, "vfx_bitmask": 0, "camera_fovy": 0.0}
    fc_res = client.call_tool("read_be_u32", {"address": g_sys_ptr + VJV12_OFF_G_SYS_FRAME_COUNTER})
    vfx_res = client.call_tool("read_be_u32", {"address": g_sys_ptr + VJV12_OFF_G_SYS_VFX_BITMASK})
    fovy_res = client.call_tool("read_be_u32", {"address": g_sys_ptr + VJV12_OFF_G_SYS_CAMERA_FOVY})
    fovy_bits = int(fovy_res.get("value", 0)) & 0xFFFFFFFF
    camera_fovy = struct.unpack(">f", struct.pack(">I", fovy_bits))[0]
    return {
        "valid": True,
        "g_sys_ptr": g_sys_ptr,
        "frame_counter": int(fc_res.get("value", 0)),
        "vfx_bitmask": int(vfx_res.get("value", 0)),
        "camera_fovy": round(camera_fovy, 3) if math.isfinite(camera_fovy) else None,
    }


def _capture_and_grade(
    client: VjV12McpClientProtocol,
    out_png: Path,
    *,
    aspect: str,
    min_non_black_ratio: float,
) -> VjV12ImageMetrics:
    out_png.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=out_png.parent) as temp:
        raw_bmp = Path(temp).resolve() / out_png.with_suffix(".bmp").name
        resp = client.call_tool("screenshot", {"path": str(raw_bmp)})
        if resp.get("ok") is not True:
            raise RuntimeError(f"Screenshot failed: {resp}")
        w, h, rgb = vj_v12_ensure_png_screenshot(Path(resp["path"]), out_png)
    return vj_v12_analyze_rgb_metrics(w, h, rgb, aspect=aspect, min_non_black_ratio=min_non_black_ratio)


def vj_v12_step(client: VjV12McpClientProtocol, frames: int, budget: int = VJV12_FRAME_BUDGET) -> dict[str, Any]:
    result = client.call_tool("step_frames", {"frames": frames, "max_insns_per_frame": budget})
    if result["frames_stepped"] != frames or int(result["pc"], 0) == 0:
        raise RuntimeError(f"Guest stopped or failed to advance: {result}")
    return result


def vj_v12_pulse(client: VjV12McpClientProtocol, buttons: int, hold: int, rest: int, *, stick_x: int = 0) -> None:
    client.call_tool("inject_pad", {"port": 0, "buttons": buttons, "stick_x": stick_x})
    vj_v12_step(client, hold)
    client.call_tool("inject_pad", {"port": 0, "buttons": 0, "stick_x": stick_x})
    if rest:
        vj_v12_step(client, rest)
    if stick_x:
        client.call_tool("inject_pad", {"port": 0, "buttons": 0})


def vj_v12_boot(client: VjV12McpClientProtocol, iso_path: Path | None) -> None:
    verify_handshake(client)
    client.call_tool("boot", {"iso_path": str(iso_path.resolve())} if iso_path is not None else {})
    iso = client.call_tool("iso_info")
    if (iso.get("loaded"), iso.get("game_id"), iso.get("revision")) != (True, "GVFJ08", 0):
        raise RuntimeError("Wave 8 telemetry requires a mounted GVFJ08 revision 0 image")


def vj_v12_enter_stage1(client: VjV12McpClientProtocol, observe: Callable[[str], None]) -> None:
    def title_context() -> int:
        return int(client.call_tool("read_be_u32", {"address": VJV12_ADDR_G_TITLE_CTX})["value"])

    vj_v12_pulse(client, VJV12_BTN_A, 4, 125)
    vj_v12_pulse(client, VJV12_BTN_A, 4, 20)
    for _ in range(24):
        if title_context() == 0x05000000:
            observe("title_screen")
            break
        vj_v12_pulse(client, VJV12_BTN_START, 4, 25)
    else:
        return

    vj_v12_pulse(client, VJV12_BTN_A, 4, 10)
    for _ in range(25):
        if title_context() & 0xFFFF0000 == 0x06030000:
            break
        vj_v12_step(client, 10)
    else:
        return
    vj_v12_pulse(client, VJV12_BTN_A, 4, 10)
    for _ in range(30):
        vj_v12_step(client, 30)
        if (vj_v12_poll_gsys_telemetry(client)["camera_fovy"] or 0) >= 45:
            observe("stage1_theater")
            break
    else:
        return

    vj_v12_step(client, 40)
    vj_v12_pulse(client, VJV12_BTN_Z, 6, 40)
    saw_loading = False
    for i in range(30):
        vj_v12_step(client, 30)
        if i == 3:
            vj_v12_pulse(client, VJV12_BTN_Z, 5, 15)
        fovy = vj_v12_poll_gsys_telemetry(client)["camera_fovy"]
        if fovy == 0:
            saw_loading = True
        if saw_loading and fovy is not None and fovy > 0:
            observe("forest_street")
            break
    else:
        return

    # Approach the tutorial trigger before attempting the two dodge prompts.
    for _ in range(10):
        vj_v12_pulse(client, VJV12_BTN_A, 10, 35, stick_x=120)
        if vj_v12_poll_gsys_telemetry(client)["vfx_bitmask"] == VJV12_MASK_FOREST_LIVE:
            break
    if vj_v12_poll_gsys_telemetry(client)["vfx_bitmask"] != VJV12_MASK_FOREST_LIVE:
        return
    observe("interactive_tutorial")
    practice_seen = False
    for button in (VJV12_BTN_DOWN, VJV12_BTN_UP) * 4:
        vj_v12_pulse(client, button, 8, 172)
        if vj_v12_poll_gsys_telemetry(client)["vfx_bitmask"] == VJV12_MASK_FREE_PRACTICE:
            practice_seen = True
            observe("free_practice")
            break
    if not practice_seen:
        return

    for _ in range(4):
        vj_v12_pulse(client, VJV12_BTN_Z, 12, 45)
        tel = vj_v12_poll_gsys_telemetry(client)
        if tel["valid"] and tel["vfx_bitmask"] in (VJV12_MASK_FOREST_LIVE, VJV12_MASK_FOREST_COMBAT):
            observe("combat_hud")
            return


def vj_v12_probe_progscan(
    client: VjV12McpClientProtocol,
    *,
    backend: str,
    aspect: str,
    config: VjV12DriverConfig,
) -> tuple[dict[str, Any], dict[str, Any]]:
    tag = f"{backend}_{aspect.replace(':', 'x')}"
    shot_dir = config.out_dir / "screenshots" / tag
    vj_v12_boot(client, config.iso_path)

    prog_metrics = VjV12ImageMetrics(0, 0, 0.0, 1.0, 255.0, 255.0, False, False)
    gx: dict[str, Any] = {}
    skipped_black = 0
    for probe in range(VJV12_MAX_FADEIN_PROBE_STEPS):
        vj_v12_step(client, 12 if probe == 0 else 4, 300_000)
        gx = client.call_tool("gx_diag")
        if gx.get("live_game_frame") is True:
            prog_metrics = _capture_and_grade(client, shot_dir / "01_progscan.png", aspect=aspect,
                                             min_non_black_ratio=VJV12_PROGSCAN_MIN_NON_BLACK_RATIO)
            if prog_metrics.non_black_ratio >= VJV12_PROGSCAN_MIN_NON_BLACK_RATIO:
                break
        skipped_black += 1

    expected_gpu = {"vulkan": "Vulkan13", "d3d11": "Direct3D11"}[backend]
    expected_aspect = {"16:9": 16 / 9, "21:9": 21 / 9, "4:3": 4 / 3}[aspect]
    identity_ok = (gx.get("gpu_backend") == expected_gpu
                   and math.isclose(gx.get("target_aspect", 0), expected_aspect, abs_tol=0.001))
    l10n = client.call_tool("l10n_diag")
    overlay_text_count = l10n.get("overlay_text_count")
    title_ctx = client.call_tool("read_be_u32", {"address": VJV12_ADDR_G_TITLE_CTX})["value"]
    passed = (identity_ok and prog_metrics.visual_ok and overlay_text_count == 0
             and l10n.get("active_locale") == config.lang.replace("-", "_")
             and l10n.get("translated_font_texels", 0) > 0
             and title_ctx == VJV12_PROGSCAN_PROMPT_CTX)
    return {"passed": passed, "l10n_diag": l10n, "skipped_black_frames": skipped_black,
            "title_ctx": f"0x{title_ctx:08X}", "identity_ok": identity_ok,
            "screenshot": str(shot_dir / "01_progscan.png") if prog_metrics.width else None,
            "metrics": dataclasses.asdict(prog_metrics), "source": config.evidence_source}, gx


def vj_v12_run_single_backend(
    client: VjV12McpClientProtocol,
    *,
    backend: str,
    aspect: str,
    config: VjV12DriverConfig,
) -> dict[str, Any]:
    tag = f"{backend}_{aspect.replace(':', 'x')}"
    shot_dir = config.out_dir / "screenshots" / tag
    progscan, gx = vj_v12_probe_progscan(client, backend=backend, aspect=aspect, config=config)
    identity_ok = progscan["identity_ok"]

    phases: dict[str, Any] = {}
    def observe(name: str) -> None:
        phases[name] = vj_v12_poll_gsys_telemetry(client)

    vj_v12_enter_stage1(client, observe)
    p2_ok = identity_ok and "combat_hud" in phases
    combat_start = vj_v12_poll_gsys_telemetry(client)
    combat_metrics = None
    combat_frame_delta = 0
    masks: set[int] = set()
    if "forest_street" in phases:
        for i in range(config.arena_rounds):
            dodge = VJV12_BTN_DOWN if i % 2 == 0 else VJV12_BTN_UP
            vj_v12_pulse(client, dodge, 8, 6, stick_x=40)
            vj_v12_pulse(client, VJV12_BTN_A | VJV12_BTN_X, 8, 10, stick_x=110)
            masks.add(vj_v12_poll_gsys_telemetry(client)["vfx_bitmask"])
        combat_end = vj_v12_poll_gsys_telemetry(client)
        combat_frame_delta = combat_end["frame_counter"] - combat_start["frame_counter"]
        combat_metrics = _capture_and_grade(client, shot_dir / "02_forest.png", aspect=aspect,
                                           min_non_black_ratio=VJV12_COMBAT_MIN_NON_BLACK_RATIO)
        for _ in range(config.post_arena_jumps):
            vj_v12_pulse(client, VJV12_BTN_B, 8, 6, stick_x=120)
            vj_v12_pulse(client, VJV12_BTN_B, 10, 12, stick_x=120)
        vj_v12_pulse(client, VJV12_BTN_Z, 8, 30)

    vfx_probes: dict[str, dict[str, Any]] = {}
    if "forest_street" in phases:
        for name, btn, expected_bit, filename in (
            ("slow", VJV12_BTN_L, VJV12_BIT_VFX_SLOW, "03_vfx_slow.png"),
            ("mach", VJV12_BTN_R, VJV12_BIT_VFX_MACH, "04_vfx_mach.png"),
            ("zoom", VJV12_BTN_Z, VJV12_BIT_VFX_ZOOM, "05_vfx_zoom.png"),
        ):
            baseline = vj_v12_poll_gsys_telemetry(client)
            client.call_tool("inject_pad", {"port": 0, "buttons": btn,
                                           "trigger_l": 255 if btn == VJV12_BTN_L else 0,
                                           "trigger_r": 255 if btn == VJV12_BTN_R else 0})
            tel = baseline
            for _ in range(3):
                vj_v12_step(client, 6)
                tel = vj_v12_poll_gsys_telemetry(client)
                if tel["vfx_bitmask"] & expected_bit:
                    break
            img = _capture_and_grade(client, shot_dir / filename, aspect=aspect,
                                        min_non_black_ratio=VJV12_VFX_MIN_NON_BLACK_RATIO)
            client.call_tool("inject_pad", {"port": 0, "buttons": 0})
            vj_v12_step(client, 10)
            released = vj_v12_poll_gsys_telemetry(client)
            mode_ok = (tel["valid"] and baseline["valid"] and released["valid"]
                       and bool(tel["vfx_bitmask"] & expected_bit)
                       and not (baseline["vfx_bitmask"] & expected_bit)
                       and not (released["vfx_bitmask"] & expected_bit))
            vfx_probes[name] = {"baseline": baseline, "held": tel, "released": released, "mode_ok": mode_ok,
                                "screenshot": str(shot_dir / filename), "metrics": dataclasses.asdict(img)}

    p4_ok = identity_ok and len(vfx_probes) == 3 and all(
        p["mode_ok"] and p["metrics"]["visual_ok"] and p["metrics"]["seam_ok"] for p in vfx_probes.values()
    )
    saw_forest_mask = bool(masks & {VJV12_MASK_FOREST_COMBAT, VJV12_MASK_FOREST_LIVE})
    forest_observed = saw_forest_mask and combat_frame_delta >= VJV12_MIN_COMBAT_FRAME_DELTA
    progressed_to_vwatch = p2_ok and forest_observed and p4_ok
    audio = client.call_tool("audio_diag")
    p6_ok = (audio.get("mixed_frames", 0) > 0 and audio.get("nonzero_samples", 0) > 0
             and audio.get("crash_count") == 0 and audio.get("soft_limiter_active") is True
             and 0.0 < audio.get("peak_linear", 0) <= 1.0)

    pillars = {
        "boot_and_progressive_scan_l10n": progscan,
        "stage1_cutscene_and_tutorials": {"passed": p2_ok, "observed_phases": phases},
        "live_forest_combat_and_x03_arena": {
            "passed": progressed_to_vwatch and bool(combat_metrics and combat_metrics.visual_ok),
            "forest_progress_observed": forest_observed, "progressed_to_vwatch": progressed_to_vwatch,
            "frame_delta": combat_frame_delta, "masks_seen": sorted(masks),
            "metrics": dataclasses.asdict(combat_metrics) if combat_metrics else None,
        },
        "vwatch_transformation_and_vfx": {"passed": p4_ok, "probes": vfx_probes},
        "dual_backend_widescreen_seam_parity": {
            "passed": bool(identity_ok and forest_observed and combat_metrics and
                           combat_metrics.visual_ok and combat_metrics.seam_ok),
            "guest_frame": combat_start["frame_counter"] + combat_frame_delta,
            "metrics": dataclasses.asdict(combat_metrics) if combat_metrics else None,
        },
        "audio_soft_limiter_and_zero_crash_soak": {"passed": p6_ok, "audio_diag": audio},
    }
    for pillar in pillars.values():
        pillar["source"] = config.evidence_source
    return {"backend": backend, "aspect": aspect, "gx_diag": gx, "evidence_source": config.evidence_source,
            "overall_ok": all(p["passed"] for p in pillars.values()), "pillars": pillars}


def vj_v12_merge_dual_backend_results(runs: list[dict[str, Any]]) -> dict[str, Any]:
    merged: dict[str, dict[str, Any]] = {}
    blockers: list[str] = []
    for pillar in VJV12_SIX_PILLARS:
        per_run = [bool(r["pillars"][pillar]["passed"]) for r in runs if pillar in r.get("pillars", {})]
        ok = bool(runs) and len(per_run) == len(runs) and all(per_run)
        merged[pillar] = {"passed": ok, "run_count": len(per_run)}
        if not ok:
            for r in runs:
                if not r.get("pillars", {}).get(pillar, {}).get("passed", False):
                    blockers.append(f"[{r['backend']}/{r['aspect']}] pillar '{pillar}' failed")
    required_matrix = {(b, a) for b in ("vulkan", "d3d11") for a in ("16:9", "21:9")}
    actual_matrix = {(r["backend"], r["aspect"]) for r in runs}
    matrix_complete = actual_matrix == required_matrix and len(runs) == len(required_matrix)
    if not matrix_complete:
        blockers.append("Expected both backends at 16:9 and 21:9")
    parity = "dual_backend_widescreen_seam_parity"
    if merged[parity]["passed"] and matrix_complete:
        for aspect in ("16:9", "21:9"):
            a, b = [r["pillars"][parity] for r in runs if r["aspect"] == aspect]
            comparable = a["guest_frame"] == b["guest_frame"] and all(
                abs(a["metrics"][side] - b["metrics"][side]) <= 5.0
                for side in ("left_seam_delta", "right_seam_delta")
            )
            if not comparable:
                merged[parity]["passed"] = False
                blockers.append(f"[{aspect}] No matching guest frame with comparable backend seam scores")
    merged[parity]["passed"] &= matrix_complete
    overall_ok = matrix_complete and all(m["passed"] for m in merged.values())
    return {
        "schema_version": "12.0",
        "overall_ok": overall_ok,
        "evidence_source": "live_mcp_stdio" if runs and all(r.get("evidence_source") == "live_mcp_stdio" for r in runs) else "mock_or_unspecified",
        "merged_pillars": merged,
        "runs": runs,
        "blockers": blockers,
    }


def vj_v12_render_vwatch_markdown(report: dict[str, Any]) -> str:
    lines = [
        "# Viewtiful Joe VjV12 — Stage 1 V-Watch Unlock & 6-Pillar Report",
        "",
        f"- **Overall Verdict**: `{'PASS' if report['overall_ok'] else 'FAIL'}`",
        f"- **Total Matrix Runs**: `{len(report['runs'])}`",
        "",
        "| Pillar | Runs | Merged Status |",
        "| :--- | ---: | :---: |",
    ]
    for pillar, st in report["merged_pillars"].items():
        lines.append(f"| `{pillar}` | {st['run_count']} | {'PASS' if st['passed'] else 'FAIL'} |")
    if report["blockers"]:
        lines.extend(["", "## Blockers", ""])
        for b in report["blockers"]:
            lines.append(f"- {b}")
    for run in report["runs"]:
        if "error" in run:
            lines.append(f"- [{run['backend']}/{run['aspect']}] {run['error']}")
    lines.append("")
    return "\n".join(lines)


class _VjV12MockMcpClient:
    """Deterministic offline MCP mock for --mock-self-test and unit tests."""

    def __init__(
        self,
        *,
        overlay_text_count: int = 0,
        allow_vwatch_vfx: bool = True,
        allow_combat_mask: bool = True,
        force_black_progscan: bool = False,
        emit_bmp24: bool = True,
    ) -> None:
        self.overlay_text_count = overlay_text_count
        self.allow_vwatch_vfx = allow_vwatch_vfx
        self.allow_combat_mask = allow_combat_mask
        self.force_black_progscan = force_black_progscan
        self.emit_bmp24 = emit_bmp24
        self._frame_counter = 100
        self._vfx_bitmask = VJV12_MASK_FREE_PRACTICE
        self._camera_fovy = 50.0
        self._phase = "boot"
        self._presses = 0
        self._last_btn = 0
        self.backend = "vulkan"
        self.aspect = "16:9"
        self._progscan_polls = 0
        self._combat_steps = 0

    def request(self, method: str, params: dict[str, Any] | None = None) -> dict[str, Any]:
        return {"result": {"tools": [{"name": name} for name in sorted(REQUIRED_MCP_TOOLS)]}}

    def notify(self, method: str, params: dict[str, Any] | None = None) -> None:
        return None

    def _write_synthetic_frame(self, path: Path, *, black: bool) -> Path:
        w, h = 64, 36
        rgb = bytearray(w * h * 3)
        if not black:
            for y in range(h):
                for x in range(w):
                    off = (y * w + x) * 3
                    rgb[off] = (40 + x * 3 + y * 2) % 250
                    rgb[off + 1] = (60 + x * 2 + y * 3) % 250
                    rgb[off + 2] = (80 + x + y * 4) % 250
        path.parent.mkdir(parents=True, exist_ok=True)
        if self.emit_bmp24 and path.suffix.lower() == ".bmp":
            row_stride = (w * 3 + 3) & ~3
            pix_size = row_stride * h
            hdr = struct.pack("<2sIHHI", b"BM", 54 + pix_size, 0, 0, 54)
            dib = struct.pack("<IiiHHIIiiII", 40, w, h, 1, 24, 0, pix_size, 2835, 2835, 0, 0)
            body = bytearray(pix_size)
            for y in range(h):
                src_y = h - 1 - y
                for x in range(w):
                    so = (src_y * w + x) * 3
                    do = y * row_stride + x * 3
                    body[do] = rgb[so + 2]
                    body[do + 1] = rgb[so + 1]
                    body[do + 2] = rgb[so]
            path.write_bytes(hdr + dib + bytes(body))
            return path
        png_path = path.with_suffix(".png")
        png_path.write_bytes(vj_v12_encode_rgb_png(w, h, bytes(rgb)))
        return png_path

    def call_tool(self, name: str, arguments: dict[str, Any] | None = None) -> dict[str, Any]:
        args = arguments or {}
        if name == "boot":
            self._frame_counter = 120
            return {"ok": True}
        if name == "iso_info":
            return {"loaded": True, "game_id": "GVFJ08", "revision": 0}
        if name == "gx_diag":
            return {"gpu_backend": {"vulkan": "Vulkan13", "d3d11": "Direct3D11"}[self.backend],
                    "target_aspect": {"16:9": 16 / 9, "21:9": 21 / 9}[self.aspect], "live_game_frame": True}
        if name == "step_frames":
            frames = args["frames"]
            self._frame_counter += frames
            if self._phase == "loading" and self._last_btn == 0:
                self._presses += 1
                if self._presses >= 3:
                    self._phase, self._camera_fovy = "forest", 30.0
            return {"frame_count": self._frame_counter, "frames_stepped": frames, "pc": "0x1"}
        if name == "inject_pad":
            btn = args["buttons"]
            self._last_btn = btn
            if self._phase == "boot" and btn == VJV12_BTN_A:
                self._presses += 1
                if self._presses == 2:
                    self._phase = "title"
            elif self._phase == "title" and btn == VJV12_BTN_A:
                self._phase = "difficulty"
            elif self._phase == "difficulty" and btn == VJV12_BTN_A:
                self._phase = "theater"
            elif self._phase == "theater" and btn == VJV12_BTN_Z:
                self._phase, self._camera_fovy, self._presses = "loading", 0.0, 0
            elif self._phase == "forest" and btn == VJV12_BTN_A:
                self._phase, self._vfx_bitmask = "lesson_down", VJV12_MASK_FOREST_LIVE
            elif self._phase == "lesson_down" and btn == VJV12_BTN_DOWN:
                self._phase = "lesson_up"
            elif self._phase == "lesson_up" and btn == VJV12_BTN_UP:
                self._phase, self._vfx_bitmask = "practice", VJV12_MASK_FREE_PRACTICE
            elif self._phase == "practice" and btn == VJV12_BTN_Z:
                self._phase, self._vfx_bitmask = "combat", VJV12_MASK_FOREST_LIVE
            elif self._phase == "combat":
                if btn == (VJV12_BTN_A | VJV12_BTN_X):
                    self._combat_steps += 1
                    self._vfx_bitmask = VJV12_MASK_FOREST_COMBAT if self.allow_combat_mask else 0
                elif btn == VJV12_BTN_Z and self._combat_steps:
                    self._phase = "vwatch"
            elif self._phase == "vwatch" and self.allow_vwatch_vfx:
                mode = {VJV12_BTN_L: VJV12_BIT_VFX_SLOW, VJV12_BTN_R: VJV12_BIT_VFX_MACH,
                        VJV12_BTN_Z: VJV12_BIT_VFX_ZOOM}.get(btn, 0)
                self._vfx_bitmask = VJV12_MASK_FOREST_LIVE | mode
            return {"ok": True}
        if name == "read_be_u32":
            addr = int(args.get("address", 0))
            if addr == VJV12_ADDR_G_TITLE_CTX:
                return {"value": {"boot": VJV12_PROGSCAN_PROMPT_CTX, "title": 0x05000000,
                                  "difficulty": 0x06030000}.get(self._phase, 0)}
            g_sys = 0x80400000
            if addr == VJV12_ADDR_G_SYS_PTR:
                return {"value": g_sys}
            if addr == g_sys + VJV12_OFF_G_SYS_FRAME_COUNTER:
                return {"value": self._frame_counter}
            if addr == g_sys + VJV12_OFF_G_SYS_VFX_BITMASK:
                return {"value": self._vfx_bitmask}
            if addr == g_sys + VJV12_OFF_G_SYS_CAMERA_FOVY:
                return {"value": struct.unpack(">I", struct.pack(">f", self._camera_fovy))[0]}
            return {"value": 0}
        if name == "l10n_diag":
            return {"overlay_text_count": self.overlay_text_count, "active_locale": "zh_CN", "translated_font_texels": 100}
        if name == "audio_diag":
            return {"mixed_frames": 10, "nonzero_samples": 20, "crash_count": 0, "peak_linear": 0.89, "soft_limiter_active": True}
        if name == "screenshot":
            p = Path(str(args.get("path", "shot.bmp")))
            is_prog = "01_progscan" in p.name
            if is_prog:
                self._progscan_polls += 1
                black = self.force_black_progscan or (self._progscan_polls == 1)
            else:
                black = False
            written = self._write_synthetic_frame(p, black=black)
            return {"ok": True, "path": str(written)}
        return {}

    def close(self) -> None:
        return None


def vj_v12_run_mock_self_test(out_dir: Path | None = None) -> tuple[int, dict[str, Any]]:
    tmp_ctx = tempfile.TemporaryDirectory() if out_dir is None else None
    try:
        target_dir = Path(tmp_ctx.name) if tmp_ctx is not None else out_dir
        assert target_dir is not None
        cfg = VjV12DriverConfig(
            backends=("vulkan", "d3d11"),
            aspects=("16:9", "21:9"),
            out_dir=target_dir,
            evidence_source="mock_self_test",
        )
        runs: list[dict[str, Any]] = []
        for backend in cfg.backends:
            for aspect in cfg.aspects:
                client = _VjV12MockMcpClient()
                client.backend, client.aspect = backend, aspect
                runs.append(vj_v12_run_single_backend(client, backend=backend, aspect=aspect, config=cfg))
        report = vj_v12_merge_dual_backend_results(runs)
        target_dir.mkdir(parents=True, exist_ok=True)
        (target_dir / "v12_vwatch_report.json").write_text(
            json.dumps(report, indent=2, ensure_ascii=False) + "\n", encoding="utf-8"
        )
        (target_dir / "v12_vwatch_report.md").write_text(
            vj_v12_render_vwatch_markdown(report), encoding="utf-8"
        )
        return (0 if report["overall_ok"] else 2), report
    finally:
        if tmp_ctx is not None:
            tmp_ctx.cleanup()


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="VjV12 Stage 1 V-Watch Unlock & 6-Pillar Live MCP Driver")
    parser.add_argument("--port-exe", type=Path, default=None)
    parser.add_argument("--iso", type=Path, default=None)
    parser.add_argument("--backends", type=str, default="vulkan,d3d11")
    parser.add_argument("--aspects", type=str, default="16:9,21:9")
    parser.add_argument("--lang", type=str, default="zh-CN")
    parser.add_argument("--scale", type=int, choices=range(1, 7), default=1)
    parser.add_argument("--out-dir", type=Path, default=Path("build/v12_vwatch_qa"))
    parser.add_argument("--arena-rounds", type=int, default=14)
    parser.add_argument("--post-arena-jumps", type=int, default=10)
    parser.add_argument("--mock-self-test", action="store_true")
    args = parser.parse_args(argv)

    if args.mock_self_test:
        rc, report = vj_v12_run_mock_self_test()
        print(json.dumps(report, indent=2, ensure_ascii=False))
        return rc

    if args.port_exe is None:
        parser.error("--port-exe is required unless --mock-self-test is set")

    backends = tuple(b.strip() for b in args.backends.split(",") if b.strip())
    aspects = tuple(a.strip() for a in args.aspects.split(",") if a.strip())
    if not backends or len(set(backends)) != len(backends) or set(backends) - {"vulkan", "d3d11"}:
        parser.error("--backends must select vulkan and/or d3d11 without duplicates")
    if not aspects or len(set(aspects)) != len(aspects) or set(aspects) - {"16:9", "21:9", "4:3"}:
        parser.error("--aspects must select supported ratios without duplicates")
    if not 0 <= args.arena_rounds <= 40 or not 0 <= args.post_arena_jumps <= 20:
        parser.error("Use 0?40 arena rounds and 0?20 post-arena jumps")
    cfg = VjV12DriverConfig(
        port_exe=args.port_exe,
        iso_path=args.iso,
        backends=backends,
        aspects=aspects,
        lang=args.lang,
        out_dir=args.out_dir,
        arena_rounds=args.arena_rounds,
        post_arena_jumps=args.post_arena_jumps,
    )
    runs: list[dict[str, Any]] = []
    for backend in cfg.backends:
        for aspect in cfg.aspects:
            client = McpStdioClient(args.port_exe, [
                "--headless", "--backend", backend, "--aspect", aspect, "--lang", cfg.lang, "--scale", str(args.scale),
                "--log-dir", str(cfg.out_dir / "logs" / f"{backend}_{aspect.replace(':', 'x')}"),
            ])
            try:
                runs.append(vj_v12_run_single_backend(client, backend=backend, aspect=aspect, config=cfg))
            except (OSError, RuntimeError, ValueError, KeyError) as exc:
                runs.append({"backend": backend, "aspect": aspect, "overall_ok": False, "error": str(exc),
                             "evidence_source": cfg.evidence_source, "pillars": {}})
            finally:
                client.close()

    report = vj_v12_merge_dual_backend_results(runs)
    cfg.out_dir.mkdir(parents=True, exist_ok=True)
    (cfg.out_dir / "v12_vwatch_report.json").write_text(
        json.dumps(report, indent=2, ensure_ascii=False) + "\n", encoding="utf-8"
    )
    (cfg.out_dir / "v12_vwatch_report.md").write_text(
        vj_v12_render_vwatch_markdown(report), encoding="utf-8"
    )
    print(json.dumps(report, indent=2, ensure_ascii=False))
    return 0 if report["overall_ok"] else 2


if __name__ == "__main__":
    raise SystemExit(main())

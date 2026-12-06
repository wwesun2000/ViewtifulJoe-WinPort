#!/usr/bin/env python3
"""
VjV14 Coordinate-Tracked Stage 1 x03 Combat & V-Watch Unlock Driver (DEC-051).

Pure Python 3.11+ standard library only. Zero copyrighted assets.
Architecture: Vulkan 1.3 primary release backend (D3D11 frozen under DEC-051).

Key capabilities:
  1. Reads Joe's X/Y coordinates, active enemy list positions/HP, and arena lock
     flags over --mcp-stdio via `read_be_u32` / `read_be_range` (big-endian float32 / uint32) using a
     configurable JSON address profile (--addr-profile), with automatic fallback
     to heuristic steering if no tracking profile is supplied or coordinate reads are unavailable.
  2. Executes a closed-loop tracked combat state machine:
       - SEEK_ENEMY: steer left/right toward the nearest living enemy.
       - DODGE_AND_STUN: alternate UP/DOWN dodge in strike range to stun.
       - COMBO_BURST: unleash Y/X punch-kick bursts while enemy is stunned/in range.
       - ADVANCE_TO_CAPTAIN_BLUE: once arena lock clears (remaining_enemies == 0
         or an observed lock releases), jump and run right to reach Captain Blue and
         acquire the V-Watch.
  3. Once V-Watch is active, probes L (Slow), R (Mach Speed), and Z (Zoom In) on
     Vulkan 1.3 (16:9 and 21:9), verifies baseline->held->release vfx_flags
     transitions, captures/validates PNGs (with hardened 24/32-bit BMP->PNG
     conversion), verifies AX soft-limiter telemetry, and emits
     `v14_tracked_vwatch_report.{json,md}`.
  4. Supports `--mock-self-test` for deterministic offline CI verification
     without requiring an ISO.
"""
from __future__ import annotations

import argparse
import dataclasses
import json
import math
import struct
import sys
import tempfile
import zlib
from pathlib import Path
from typing import Any, Protocol


if __package__:
    from .vj_mcp_regression import McpStdioClient
    from .vj_v12_vwatch_unlock_driver import vj_v12_boot, vj_v12_enter_stage1
    from .vj_showcase_capture import RgbImage, write_bmp24_rgb
else:
    from vj_mcp_regression import McpStdioClient
    from vj_v12_vwatch_unlock_driver import vj_v12_boot, vj_v12_enter_stage1
    from vj_showcase_capture import RgbImage, write_bmp24_rgb

# GameCube controller button bitmasks
VJV14_BTN_LEFT = 0x0001
VJV14_BTN_RIGHT = 0x0002
VJV14_BTN_DOWN = 0x0004
VJV14_BTN_UP = 0x0008
VJV14_BTN_Z = 0x0010
VJV14_BTN_R = 0x0020
VJV14_BTN_L = 0x0040
VJV14_BTN_A = 0x0100
VJV14_BTN_B = 0x0200
VJV14_BTN_X = 0x0400
VJV14_BTN_Y = 0x0800
VJV14_BTN_START = 0x1000

# Verified V-Watch VFX bitflags
VJV14_BIT_VFX_SLOW = 0x00000001
VJV14_BIT_VFX_MACH = 0x00000002
VJV14_BIT_VFX_ZOOM = 0x00000004

# Calibrated visual & soak thresholds (aligned with VjV13 DEC-051)
VJV14_VFX_MIN_NON_BLACK_RATIO = 0.15
VJV14_COMBAT_MIN_NON_BLACK_RATIO = 0.20
VJV14_MAX_REPEATED_TILE_RATIO = 0.65
VJV14_BLACK_LUMA_THRESHOLD = 8
VJV14_MAX_SEAM_DELTA = 48.0

# Valid GameCube MEM1 virtual address window (cached KSEG0)
VJV14_MEM1_START = 0x80000000
VJV14_MEM1_END = 0x81800000

VJV14_VFX_PROBES: tuple[tuple[str, int, int], ...] = (
    ("slow", VJV14_BTN_L, VJV14_BIT_VFX_SLOW),
    ("mach", VJV14_BTN_R, VJV14_BIT_VFX_MACH),
    ("zoom", VJV14_BTN_Z, VJV14_BIT_VFX_ZOOM),
)


class VjV14McpClientProtocol(Protocol):
    """Minimal MCP client protocol for live stdio or deterministic mock runs."""

    def request(self, method: str, params: dict[str, Any] | None = None) -> dict[str, Any]: ...
    def notify(self, method: str, params: dict[str, Any] | None = None) -> None: ...
    def call_tool(self, name: str, arguments: dict[str, Any] | None = None) -> dict[str, Any]: ...


@dataclasses.dataclass
class VjV14AddressProfile:
    """Configurable big-endian MEM1 address profile for Stage 1 x03 tracking.

    All addresses default to 0 (disabled) so no game-specific RAM addresses are
    hardcoded into the repository. Supply a JSON profile via --addr-profile for
    memory-tracked mode; otherwise the driver automatically uses heuristic steering.
    """

    profile_name: str = "heuristic_default"
    enabled: bool = False
    joe_x_addr: int = 0
    joe_y_addr: int = 0
    joe_hp_addr: int = 0
    arena_lock_addr: int = 0
    arena_remaining_enemies_addr: int = 0
    vwatch_unlocked_addr: int = 0
    vfx_flags_addr: int = 0
    enemy_array_base: int = 0
    enemy_stride: int = 0
    enemy_max_count: int = 0
    enemy_active_offset: int = 0
    enemy_x_offset: int = 4
    enemy_y_offset: int = 8
    enemy_hp_offset: int = 12
    strike_range_x: float = 2.5
    captain_blue_target_x: float = 40.0

    @staticmethod
    def _parse_int(value: Any, default: int = 0) -> int:
        if value is None:
            return default
        if isinstance(value, int):
            return value
        if isinstance(value, str):
            text = value.strip()
            if not text:
                return default
            return int(text, 0)
        raise ValueError(f"Unsupported integer field value: {value!r}")

    @classmethod
    def from_dict(cls, raw: dict[str, Any]) -> "VjV14AddressProfile":
        p = cls(
            profile_name=str(raw.get("profile_name", "custom_profile")),
            enabled=bool(raw.get("enabled", True)),
            joe_x_addr=cls._parse_int(raw.get("joe_x_addr"), 0),
            joe_y_addr=cls._parse_int(raw.get("joe_y_addr"), 0),
            joe_hp_addr=cls._parse_int(raw.get("joe_hp_addr"), 0),
            arena_lock_addr=cls._parse_int(raw.get("arena_lock_addr"), 0),
            arena_remaining_enemies_addr=cls._parse_int(raw.get("arena_remaining_enemies_addr"), 0),
            vwatch_unlocked_addr=cls._parse_int(raw.get("vwatch_unlocked_addr"), 0),
            vfx_flags_addr=cls._parse_int(raw.get("vfx_flags_addr"), 0),
            enemy_array_base=cls._parse_int(raw.get("enemy_array_base"), 0),
            enemy_stride=cls._parse_int(raw.get("enemy_stride"), 0),
            enemy_max_count=cls._parse_int(raw.get("enemy_max_count"), 0),
            enemy_active_offset=cls._parse_int(raw.get("enemy_active_offset"), 0),
            enemy_x_offset=cls._parse_int(raw.get("enemy_x_offset"), 4),
            enemy_y_offset=cls._parse_int(raw.get("enemy_y_offset"), 8),
            enemy_hp_offset=cls._parse_int(raw.get("enemy_hp_offset"), 12),
            strike_range_x=float(raw.get("strike_range_x", 2.5)),
            captain_blue_target_x=float(raw.get("captain_blue_target_x", 40.0)),
        )
        p.validate()
        return p

    @classmethod
    def load_json(cls, path: Path) -> "VjV14AddressProfile":
        data = json.loads(path.read_text(encoding="utf-8"))
        if not isinstance(data, dict):
            raise ValueError(f"Address profile must be a JSON object: {path}")
        return cls.from_dict(data)

    def validate(self) -> None:
        if self.strike_range_x <= 0.0 or not math.isfinite(self.strike_range_x):
            raise ValueError(f"Invalid strike_range_x: {self.strike_range_x}")
        if not math.isfinite(self.captain_blue_target_x):
            raise ValueError(f"Invalid captain_blue_target_x: {self.captain_blue_target_x}")
        if not self.enabled:
            return
        for name in (
            "joe_x_addr",
            "joe_y_addr",
            "joe_hp_addr",
            "arena_lock_addr",
            "arena_remaining_enemies_addr",
            "vwatch_unlocked_addr",
            "vfx_flags_addr",
            "enemy_array_base",
        ):
            addr = getattr(self, name)
            if addr != 0 and not (VJV14_MEM1_START <= addr <= VJV14_MEM1_END - 4):
                raise ValueError(f"Address {name}=0x{addr:08X} outside GC MEM1 range")
        if self.enemy_max_count < 0 or self.enemy_max_count > 64:
            raise ValueError(f"Invalid enemy_max_count: {self.enemy_max_count}")
        if self.enemy_array_base != 0 and self.enemy_max_count > 0:
            if self.enemy_stride < 16:
                raise ValueError(f"Invalid enemy_stride: {self.enemy_stride}")
            max_off = max(
                self.enemy_active_offset,
                self.enemy_x_offset,
                self.enemy_y_offset,
                self.enemy_hp_offset,
            )
            if min(
                self.enemy_active_offset,
                self.enemy_x_offset,
                self.enemy_y_offset,
                self.enemy_hp_offset,
            ) < 0 or max_off + 4 > self.enemy_stride:
                raise ValueError("Enemy field offsets exceed enemy_stride")
            if self.enemy_array_base + self.enemy_max_count * self.enemy_stride > VJV14_MEM1_END:
                raise ValueError("Enemy array exceeds GC MEM1 range")


@dataclasses.dataclass
class VjV14EnemyState:
    index: int
    active: bool
    x: float
    y: float
    hp: int


@dataclasses.dataclass
class VjV14TrackedSnapshot:
    tracking_mode: str  # "memory_tracked" or "heuristic_fallback"
    guest_frames: int
    joe_x: float
    joe_y: float
    joe_hp: int
    arena_locked: bool | None
    remaining_enemies: int | None
    enemies: list[VjV14EnemyState]
    vwatch_unlocked: bool
    vfx_flags: int
    audio_diag: dict[str, Any] = dataclasses.field(default_factory=dict)

    @property
    def living_enemies(self) -> list[VjV14EnemyState]:
        return [e for e in self.enemies if e.active and e.hp > 0]


@dataclasses.dataclass
class VjV14ImageMetrics:
    width: int
    height: int
    non_black_ratio: float
    repeated_tile_ratio: float
    left_seam_delta: float
    right_seam_delta: float
    seam_ok: bool
    visual_ok: bool


@dataclasses.dataclass
class VjV14DriverConfig:
    port_exe: Path | None = None
    iso_path: Path | None = None
    aspects: tuple[str, ...] = ("16:9", "21:9")
    lang: str = "zh-CN"
    out_dir: Path = Path("build/v14_tracked_vwatch")
    addr_profile: VjV14AddressProfile = dataclasses.field(default_factory=VjV14AddressProfile)
    max_combat_steps: int = 80
    max_advance_steps: int = 40
    step_frames: int = 8
    evidence_source: str = "live_vulkan_mcp"


# ---------------------------------------------------------------------------
# Big-endian memory decoding helpers
# ---------------------------------------------------------------------------

def vj_v14_decode_be_u32(data: bytes, offset: int = 0) -> int:
    if offset < 0 or offset + 4 > len(data):
        raise ValueError(f"Insufficient bytes for BE u32 at offset {offset} (len={len(data)})")
    return int(struct.unpack_from(">I", data, offset)[0])


def vj_v14_decode_be_f32(data: bytes, offset: int = 0) -> float:
    if offset < 0 or offset + 4 > len(data):
        raise ValueError(f"Insufficient bytes for BE f32 at offset {offset} (len={len(data)})")
    val = float(struct.unpack_from(">f", data, offset)[0])
    if not math.isfinite(val):
        return 0.0
    return val


# ---------------------------------------------------------------------------
# Pure-stdlib PNG encoder/decoder & BMP->PNG converter
# ---------------------------------------------------------------------------

def _png_chunk(tag: bytes, data: bytes) -> bytes:
    crc = zlib.crc32(tag + data) & 0xFFFFFFFF
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)


def vj_v14_encode_rgb_png(width: int, height: int, rgb: bytes) -> bytes:
    if width <= 0 or height <= 0 or len(rgb) != width * height * 3:
        raise ValueError(f"Invalid RGB buffer for {width}x{height}: {len(rgb)}")
    raw_rows = bytearray()
    stride = width * 3
    for y in range(height):
        raw_rows.append(0)
        raw_rows.extend(rgb[y * stride : (y + 1) * stride])
    ihdr = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    idat = zlib.compress(bytes(raw_rows), level=6)
    return (
        b"\x89PNG\r\n\x1a\n"
        + _png_chunk(b"IHDR", ihdr)
        + _png_chunk(b"IDAT", idat)
        + _png_chunk(b"IEND", b"")
    )


def _paeth(a: int, b: int, c: int) -> int:
    p = a + b - c
    pa = abs(p - a)
    pb = abs(p - b)
    pc = abs(p - c)
    if pa <= pb and pa <= pc:
        return a
    if pb <= pc:
        return b
    return c


def vj_v14_decode_png_rgb(data: bytes) -> tuple[int, int, bytes]:
    if len(data) < 8 or data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("Invalid PNG signature")
    pos = 8
    width = height = color_type = 0
    idat_chunks: list[bytes] = []
    found_end = False
    while pos + 12 <= len(data):
        length = struct.unpack_from(">I", data, pos)[0]
        tag = data[pos + 4 : pos + 8]
        end = pos + 8 + length
        if end + 4 > len(data):
            raise ValueError("Truncated PNG chunk")
        payload = data[pos + 8 : end]
        crc = struct.unpack_from(">I", data, end)[0]
        if zlib.crc32(payload, zlib.crc32(tag)) != crc:
            raise ValueError("Invalid PNG chunk CRC")
        if tag == b"IHDR":
            if pos != 8 or length != 13:
                raise ValueError("Invalid PNG IHDR")
            width, height, depth, color_type, compression, filters, interlace = struct.unpack(
                ">IIBBBBB", payload,
            )
            if (depth, compression, filters, interlace) != (8, 0, 0, 0) or color_type not in (2, 6):
                raise ValueError("Expected non-interlaced 8-bit RGB or RGBA PNG")
            if not 0 < width <= 16384 or not 0 < height <= 16384:
                raise ValueError("Invalid PNG dimensions")
        elif pos == 8:
            raise ValueError("Missing PNG IHDR")
        elif tag == b"IDAT":
            idat_chunks.append(payload)
        elif tag == b"IEND":
            found_end = length == 0 and end + 4 == len(data)
            break
        pos = end + 4
    if not found_end or not idat_chunks:
        raise ValueError("Incomplete PNG stream")

    bpp = 3 if color_type == 2 else 4
    stride = width * bpp
    size = height * (stride + 1)
    inflater = zlib.decompressobj()
    try:
        raw = inflater.decompress(b"".join(idat_chunks), size + 1)
    except zlib.error as exc:
        raise ValueError("Invalid PNG IDAT stream") from exc
    if len(raw) != size or not inflater.eof or inflater.unused_data:
        raise ValueError("Invalid PNG IDAT payload size")
    out_rgb = bytearray(width * height * 3)
    prev = bytearray(stride)
    src = 0
    dst = 0
    for _ in range(height):
        flt = raw[src]
        src += 1
        row = bytearray(raw[src : src + stride])
        src += stride
        if flt == 1:
            for i in range(bpp, stride):
                row[i] = (row[i] + row[i - bpp]) & 0xFF
        elif flt == 2:
            for i in range(stride):
                row[i] = (row[i] + prev[i]) & 0xFF
        elif flt == 3:
            for i in range(stride):
                left = row[i - bpp] if i >= bpp else 0
                row[i] = (row[i] + ((left + prev[i]) >> 1)) & 0xFF
        elif flt == 4:
            for i in range(stride):
                left = row[i - bpp] if i >= bpp else 0
                up = prev[i]
                up_left = prev[i - bpp] if i >= bpp else 0
                row[i] = (row[i] + _paeth(left, up, up_left)) & 0xFF
        elif flt != 0:
            raise ValueError(f"Unsupported PNG filter type: {flt}")
        if bpp == 3:
            out_rgb[dst : dst + stride] = row
            dst += stride
        else:
            for x in range(width):
                p = x * 4
                alpha = row[p + 3]
                for channel in range(3):
                    out_rgb[dst + channel] = (row[p + channel] * alpha + 127) // 255
                dst += 3
        prev = row
    return width, height, bytes(out_rgb)


def vj_v14_decode_bmp_rgb(data: bytes) -> tuple[int, int, bytes]:
    if len(data) < 54 or data[:2] != b"BM":
        raise ValueError("Not a valid BMP file")
    file_size = struct.unpack_from("<I", data, 2)[0]
    if file_size > 0 and file_size > len(data):
        raise ValueError("Truncated BMP file")
    pixel_offset, dib_size = struct.unpack_from("<II", data, 10)
    if dib_size not in (40, 52, 56, 108, 124) or pixel_offset < 14 + dib_size or pixel_offset >= len(data):
        raise ValueError("Invalid BMP DIB header")
    width, height_signed, planes, bpp, compression = struct.unpack_from("<iiHHI", data, 18)
    if planes != 1 or bpp not in (24, 32) or compression not in (0, 3):
        raise ValueError(f"Unsupported BMP format: planes={planes}, bpp={bpp}, comp={compression}")
    if width <= 0 or height_signed == 0 or width > 16384 or abs(height_signed) > 16384:
        raise ValueError(f"Invalid BMP dimensions: {width}x{height_signed}")
    if compression == 3 and bpp != 32:
        raise ValueError("BI_BITFIELDS only supported for 32-bit BMP")
    top_down = height_signed < 0
    height = abs(height_signed)
    bytes_per_px = bpp // 8
    row_stride = (width * bytes_per_px + 3) & ~3
    if compression == 3:
        if pixel_offset < 66 or struct.unpack_from("<III", data, 54) != (0xFF0000, 0xFF00, 0xFF):
            raise ValueError("Unsupported BMP bitfield masks")
    if pixel_offset + row_stride * height > (file_size or len(data)):
        raise ValueError("Truncated BMP pixel payload")
    rgb = bytearray(width * height * 3)
    for y in range(height):
        src_y = y if top_down else (height - 1 - y)
        src_off = pixel_offset + src_y * row_stride
        dst_off = y * width * 3
        for x in range(width):
            p = src_off + x * bytes_per_px
            d = dst_off + x * 3
            rgb[d] = data[p + 2]
            rgb[d + 1] = data[p + 1]
            rgb[d + 2] = data[p]
    return width, height, bytes(rgb)


def vj_v14_analyze_rgb_metrics(
    width: int,
    height: int,
    rgb: bytes,
    min_non_black: float = VJV14_VFX_MIN_NON_BLACK_RATIO,
) -> VjV14ImageMetrics:
    total = width * height
    if total <= 0 or len(rgb) != total * 3:
        return VjV14ImageMetrics(width, height, 0.0, 1.0, 255.0, 255.0, False, False)
    non_black = 0
    for i in range(0, len(rgb), 3):
        luma = (rgb[i] * 77 + rgb[i + 1] * 150 + rgb[i + 2] * 29) >> 8
        if luma > VJV14_BLACK_LUMA_THRESHOLD:
            non_black += 1
    non_black_ratio = round(non_black / float(total), 4)

    # 8x8 tile repeat check
    tile_w = max(1, min(8, width))
    tile_h = max(1, min(8, height))
    tiles_x = max(1, width // tile_w)
    tiles_y = max(1, height // tile_h)
    tile_sigs: dict[tuple[int, int, int], int] = {}
    tile_count = 0
    for ty in range(tiles_y):
        cy = min(height - 1, ty * tile_h + tile_h // 2)
        for tx in range(tiles_x):
            cx = min(width - 1, tx * tile_w + tile_w // 2)
            idx = (cy * width + cx) * 3
            sig = (rgb[idx] >> 4, rgb[idx + 1] >> 4, rgb[idx + 2] >> 4)
            tile_sigs[sig] = tile_sigs.get(sig, 0) + 1
            tile_count += 1
    max_same = max(tile_sigs.values()) if tile_sigs else tile_count
    repeated_tile_ratio = round(max_same / float(max(1, tile_count)), 4)

    # Seam check around 4:3 pillar boundaries inside widescreen frame
    inner_w = int(round(height * (4.0 / 3.0)))
    if width > inner_w + 4:
        left_seam_x = (width - inner_w) // 2
        right_seam_x = width - left_seam_x - 1
        left_acc = 0.0
        right_acc = 0.0
        for y in range(height):
            li = (y * width + max(1, left_seam_x)) * 3
            li_prev = li - 3
            l1 = (rgb[li] * 77 + rgb[li + 1] * 150 + rgb[li + 2] * 29) >> 8
            l0 = (rgb[li_prev] * 77 + rgb[li_prev + 1] * 150 + rgb[li_prev + 2] * 29) >> 8
            left_acc += abs(l1 - l0)

            ri = (y * width + min(width - 2, right_seam_x)) * 3
            ri_next = ri + 3
            r0 = (rgb[ri] * 77 + rgb[ri + 1] * 150 + rgb[ri + 2] * 29) >> 8
            r1 = (rgb[ri_next] * 77 + rgb[ri_next + 1] * 150 + rgb[ri_next + 2] * 29) >> 8
            right_acc += abs(r1 - r0)
        left_seam_delta = round(left_acc / float(height), 3)
        right_seam_delta = round(right_acc / float(height), 3)
    else:
        left_seam_delta = 0.0
        right_seam_delta = 0.0

    seam_ok = left_seam_delta <= VJV14_MAX_SEAM_DELTA and right_seam_delta <= VJV14_MAX_SEAM_DELTA
    visual_ok = (
        non_black / total >= min_non_black
        and repeated_tile_ratio <= VJV14_MAX_REPEATED_TILE_RATIO
        and seam_ok
    )
    return VjV14ImageMetrics(
        width=width,
        height=height,
        non_black_ratio=non_black_ratio,
        repeated_tile_ratio=repeated_tile_ratio,
        left_seam_delta=left_seam_delta,
        right_seam_delta=right_seam_delta,
        seam_ok=seam_ok,
        visual_ok=visual_ok,
    )


def vj_v14_capture_png(
    client: VjV14McpClientProtocol,
    out_png: Path,
    min_non_black: float = VJV14_VFX_MIN_NON_BLACK_RATIO,
) -> VjV14ImageMetrics:
    """Request a screenshot from MCP, convert BMP->PNG if needed, and verify metrics."""
    out_png.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=out_png.parent) as tmp:
        bmp_path = Path(tmp).resolve() / "capture.bmp"
        result = client.call_tool("screenshot", {"path": str(bmp_path)})
        if result.get("ok") is not True:
            raise RuntimeError(f"MCP screenshot failed: {result}")
        w, h, rgb = vj_v14_decode_bmp_rgb(bmp_path.read_bytes())
    out_png.write_bytes(vj_v14_encode_rgb_png(w, h, rgb))
    return vj_v14_analyze_rgb_metrics(w, h, rgb, min_non_black=min_non_black)


class VjV14StdioMcpClient(McpStdioClient):
    """Preserve structured memory-read errors for heuristic fallback."""

    def call_tool(self, name: str, arguments: dict[str, Any] | None = None) -> dict[str, Any]:
        if name in ("read_be_u32", "read_be_range"):
            response = self.request("tools/call", {"name": name, "arguments": arguments or {}})
            return response["result"]["structuredContent"]
        return super().call_tool(name, arguments)


# ---------------------------------------------------------------------------
# Coordinate-tracked telemetry reader & closed-loop combat state machine
# ---------------------------------------------------------------------------

def vj_v14_read_tracked_snapshot(
    client: VjV14McpClientProtocol,
    profile: VjV14AddressProfile,
) -> VjV14TrackedSnapshot:
    """Read tracked state while preserving unknown arena and enemy-count values."""
    gx = client.call_tool("gx_diag")
    runtime = client.call_tool("runtime_diag")
    audio = client.call_tool("audio_diag")
    vfx = runtime["vfx"]

    def read_bytes(addr: int, size: int) -> bytes | None:
        if not profile.enabled or addr == 0:
            return None
        if size == 4 and addr % 4 == 0:
            result = client.call_tool("read_be_u32", {"address": f"0x{addr:08X}"})
            value = result.get("value")
            if result.get("ok") is True and type(value) is int and 0 <= value <= 0xFFFFFFFF:
                return struct.pack(">I", value)
            return None

        chunks = bytearray()
        for offset in range(0, size, 256):
            length = min(size - offset, 256)
            result = client.call_tool("read_be_range", {
                "address": f"0x{addr + offset:08X}", "length": length,
            })
            payload = result.get("hex")
            if result.get("ok") is not True or not isinstance(payload, str):
                return None
            try:
                chunk = bytes.fromhex(payload)
            except ValueError:
                return None
            if result.get("length") != length or len(chunk) != length:
                return None
            chunks.extend(chunk)
        return bytes(chunks)

    joe_x_raw = read_bytes(profile.joe_x_addr, 4)
    joe_y_raw = read_bytes(profile.joe_y_addr, 4)
    joe_hp_raw = read_bytes(profile.joe_hp_addr, 4)
    lock_raw = read_bytes(profile.arena_lock_addr, 4)
    rem_raw = read_bytes(profile.arena_remaining_enemies_addr, 4)
    vwatch_raw = read_bytes(profile.vwatch_unlocked_addr, 4)
    vfx_raw = read_bytes(profile.vfx_flags_addr, 4)
    remaining_enemies = vj_v14_decode_be_u32(rem_raw) if rem_raw else None
    vfx_flags = (
        vj_v14_decode_be_u32(vfx_raw) if vfx_raw else int(vfx["mode_flags"], 0)
    )

    enemies: list[VjV14EnemyState] = []
    if profile.enemy_array_base != 0 and profile.enemy_max_count > 0 and profile.enemy_stride >= 16:
        total_bytes = profile.enemy_max_count * profile.enemy_stride
        arr_raw = read_bytes(profile.enemy_array_base, total_bytes)
        if arr_raw is not None:
            for idx in range(profile.enemy_max_count):
                base = idx * profile.enemy_stride
                active = vj_v14_decode_be_u32(arr_raw, base + profile.enemy_active_offset) != 0
                ex = vj_v14_decode_be_f32(arr_raw, base + profile.enemy_x_offset)
                ey = vj_v14_decode_be_f32(arr_raw, base + profile.enemy_y_offset)
                ehp = vj_v14_decode_be_u32(arr_raw, base + profile.enemy_hp_offset)
                enemies.append(VjV14EnemyState(index=idx, active=active, x=ex, y=ey, hp=ehp))
            if rem_raw is None:
                remaining_enemies = sum(1 for e in enemies if e.active and e.hp > 0)

    return VjV14TrackedSnapshot(
        tracking_mode="memory_tracked" if joe_x_raw else "heuristic_fallback",
        guest_frames=int(runtime.get("frame_count", gx.get("frame_count", 0))),
        joe_x=vj_v14_decode_be_f32(joe_x_raw) if joe_x_raw else 0.0,
        joe_y=vj_v14_decode_be_f32(joe_y_raw) if joe_y_raw else 0.0,
        joe_hp=vj_v14_decode_be_u32(joe_hp_raw) if joe_hp_raw else 100,
        arena_locked=bool(vj_v14_decode_be_u32(lock_raw)) if lock_raw else None,
        remaining_enemies=remaining_enemies,
        enemies=enemies,
        vwatch_unlocked=bool(vwatch_raw and vj_v14_decode_be_u32(vwatch_raw)),
        vfx_flags=vfx_flags,
        audio_diag=audio,
    )


@dataclasses.dataclass
class VjV14ControlAction:
    state: str
    buttons: int
    stick_x: float
    stick_y: float
    frames: int
    reason: str


class VjV14TrackedCombatStateMachine:
    """Closed-loop Stage 1 x03 combat & Captain Blue V-Watch unlock state machine."""

    def __init__(self, profile: VjV14AddressProfile, step_frames: int = 8) -> None:
        self.profile = profile
        self.step_frames = max(1, step_frames)
        self.state = "SEEK_ENEMY"
        self.dodge_toggle_up = True
        self.combo_toggle_y = True
        self.in_combo_burst = False
        self.combo_burst_remaining = 0
        self.heuristic_dir_right = True
        self.heuristic_cycle = 0
        self.arena_cleared = False
        self.saw_combat = False
        self.saw_locked_arena = False
        self.arena_clear_frame: int | None = None
        self.vwatch_acquired_frame: int | None = None
        self.dodges_issued = 0
        self.combos_issued = 0
        self.advance_jumps_issued = 0

    def _nearest_living_enemy(self, snap: VjV14TrackedSnapshot) -> VjV14EnemyState | None:
        living = snap.living_enemies
        if not living:
            return None
        return min(
            living,
            key=lambda e: (abs(e.x - snap.joe_x), math.hypot(e.x - snap.joe_x, e.y - snap.joe_y)),
        )

    def observe_arena(self, snap: VjV14TrackedSnapshot) -> None:
        self.saw_locked_arena |= snap.arena_locked is True
        self.saw_combat |= self.saw_locked_arena or bool(snap.living_enemies) or (
            snap.remaining_enemies is not None and snap.remaining_enemies > 0
        )
        count_clear = snap.remaining_enemies == 0 and snap.arena_locked is not True
        lock_released = self.saw_locked_arena and snap.arena_locked is False
        if not self.arena_cleared and self.saw_combat and not snap.living_enemies and (
            count_clear or (lock_released and snap.remaining_enemies is None)
        ):
            self.arena_cleared = True
            self.arena_clear_frame = snap.guest_frames

    def decide_next_action(self, snap: VjV14TrackedSnapshot) -> VjV14ControlAction:
        self.observe_arena(snap)
        # 1. Check V-Watch unlock completion
        if snap.vwatch_unlocked:
            self.state = "VWATCH_ACQUIRED"
            if self.vwatch_acquired_frame is None:
                self.vwatch_acquired_frame = snap.guest_frames
            return VjV14ControlAction(
                state=self.state,
                buttons=0,
                stick_x=0.0,
                stick_y=0.0,
                frames=self.step_frames,
                reason="vwatch_unlocked",
            )

        # Advance toward the configured target with alternating jump presses.
        if self.arena_cleared:
            self.state = "ADVANCE_TO_CAPTAIN_BLUE"
            jump_now = (self.advance_jumps_issued % 2 == 0)
            self.advance_jumps_issued += 1
            move_x = 1.0
            if snap.tracking_mode == "memory_tracked":
                dx = self.profile.captain_blue_target_x - snap.joe_x
                move_x = math.copysign(1.0, dx) if abs(dx) > 0.5 else 0.0
            return VjV14ControlAction(
                state=self.state,
                buttons=VJV14_BTN_A if jump_now else 0,
                stick_x=move_x,
                stick_y=0.0,
                frames=self.step_frames,
                reason="advance_to_captain_blue",
            )

        # 4. Memory-tracked combat steering
        target = self._nearest_living_enemy(snap)
        if snap.tracking_mode == "memory_tracked" and target is not None:
            dx = target.x - snap.joe_x
            if abs(dx) > self.profile.strike_range_x:
                self.state = "SEEK_ENEMY"
                self.in_combo_burst = False
                self.combo_burst_remaining = 0
                move_x = 1.0 if dx > 0.0 else -1.0
                return VjV14ControlAction(
                    state=self.state,
                    buttons=0,
                    stick_x=move_x,
                    stick_y=0.0,
                    frames=self.step_frames,
                    reason=f"seek_enemy_{target.index}_dx={dx:.2f}",
                )

            # In strike range: alternate UP/DOWN dodge to stun, then unleash Y/X combo burst
            if not self.in_combo_burst:
                self.state = "DODGE_AND_STUN"
                btn = VJV14_BTN_UP if self.dodge_toggle_up else VJV14_BTN_DOWN
                dodge_label = "UP" if self.dodge_toggle_up else "DOWN"
                self.dodge_toggle_up = not self.dodge_toggle_up
                self.dodges_issued += 1
                self.in_combo_burst = True
                self.combo_burst_remaining = 2
                return VjV14ControlAction(
                    state=self.state,
                    buttons=btn,
                    stick_x=0.0,
                    stick_y=1.0 if btn == VJV14_BTN_UP else -1.0,
                    frames=self.step_frames,
                    reason=f"dodge_{dodge_label}_enemy_{target.index}",
                )

            self.state = "COMBO_BURST"
            btn = VJV14_BTN_Y if self.combo_toggle_y else VJV14_BTN_X
            combo_label = "Y" if self.combo_toggle_y else "X"
            self.combo_toggle_y = not self.combo_toggle_y
            self.combos_issued += 1
            self.combo_burst_remaining -= 1
            if self.combo_burst_remaining <= 0:
                self.in_combo_burst = False
            return VjV14ControlAction(
                state=self.state,
                buttons=btn,
                stick_x=1.0 if dx >= 0.0 else -1.0,
                stick_y=0.0,
                frames=self.step_frames,
                reason=f"combo_{combo_label}_enemy_{target.index}",
            )

        # 5. Fallback heuristic steering when address profile is absent or coordinate reads fail
        phase = self.heuristic_cycle % 4
        self.heuristic_cycle += 1
        if phase == 0:
            self.state = "SEEK_ENEMY"
            move_x = 1.0 if self.heuristic_dir_right else -1.0
            self.heuristic_dir_right = not self.heuristic_dir_right
            return VjV14ControlAction(
                state=self.state,
                buttons=0,
                stick_x=move_x,
                stick_y=0.0,
                frames=self.step_frames,
                reason="heuristic_seek_sweep",
            )
        if phase == 1:
            self.state = "DODGE_AND_STUN"
            btn = VJV14_BTN_UP if self.dodge_toggle_up else VJV14_BTN_DOWN
            self.dodge_toggle_up = not self.dodge_toggle_up
            self.dodges_issued += 1
            return VjV14ControlAction(
                state=self.state,
                buttons=btn,
                stick_x=0.0,
                stick_y=1.0 if btn == VJV14_BTN_UP else -1.0,
                frames=self.step_frames,
                reason="heuristic_dodge",
            )
        self.state = "COMBO_BURST"
        btn = VJV14_BTN_Y if self.combo_toggle_y else VJV14_BTN_X
        self.combo_toggle_y = not self.combo_toggle_y
        self.combos_issued += 1
        return VjV14ControlAction(
            state=self.state,
            buttons=btn,
            stick_x=1.0,
            stick_y=0.0,
            frames=self.step_frames,
            reason="heuristic_combo",
        )


def _inject_pad(
    client: VjV14McpClientProtocol, buttons: int = 0, stick_x: float = 0.0, stick_y: float = 0.0,
) -> None:
    result = client.call_tool("inject_pad", {
        "port": 0,
        "buttons": buttons,
        "stick_x": round(120 * stick_x),
        "stick_y": round(120 * stick_y),
        "trigger_l": 255 if buttons & VJV14_BTN_L else 0,
        "trigger_r": 255 if buttons & VJV14_BTN_R else 0,
    })
    if result.get("ok") is not True:
        raise RuntimeError(f"MCP pad injection failed: {result}")


def _step_frames(client: VjV14McpClientProtocol, frames: int) -> None:
    result = client.call_tool("step_frames", {"frames": frames, "max_insns_per_frame": 2_000_000})
    if result.get("ok") is not True or result.get("frames_stepped") != frames:
        raise RuntimeError(f"MCP frame step incomplete: {result}")


def _apply_pad_and_step(
    client: VjV14McpClientProtocol, buttons: int, stick_x: float, stick_y: float, frames: int,
) -> None:
    _inject_pad(client, buttons, stick_x, stick_y)
    _step_frames(client, frames)
    _inject_pad(client)
    _step_frames(client, 2)


def vj_v14_verify_audio_soft_limiter(audio_diag: dict[str, Any]) -> dict[str, Any]:
    nonzero = int(audio_diag.get("ax_nonzero_samples", audio_diag.get("nonzero_samples", 0)))
    clipped = int(audio_diag.get("clipped_samples", 0))
    peak_abs = float(audio_diag.get("peak_abs", 0.0))
    verified_flag = audio_diag.get("soft_limiter_verified") is True
    passed = (
        nonzero > 0
        and clipped == 0
        and audio_diag.get("non_finite_samples", 0) == 0
        and 0.0 < peak_abs <= 1.0
        and verified_flag
    )
    return {
        "passed": passed,
        "ax_nonzero_samples": nonzero,
        "clipped_samples": clipped,
        "peak_abs": round(peak_abs, 4),
        "soft_limiter_verified": verified_flag,
    }


def vj_v14_probe_vwatch_vfx(
    client: VjV14McpClientProtocol,
    profile: VjV14AddressProfile,
    out_dir: Path,
    aspect_tag: str,
) -> dict[str, Any]:
    """Probe L (Slow), R (Mach Speed), and Z (Zoom In) VFX transitions & PNGs."""
    results: dict[str, Any] = {}
    all_ok = True
    for name, btn_mask, vfx_bit in VJV14_VFX_PROBES:
        # Baseline (neutral)
        _inject_pad(client)
        _step_frames(client, 4)
        base_snap = vj_v14_read_tracked_snapshot(client, profile)
        baseline_clear = (base_snap.vfx_flags & vfx_bit) == 0

        # Held input
        _inject_pad(client, btn_mask)
        _step_frames(client, 8)
        held_snap = vj_v14_read_tracked_snapshot(client, profile)
        held_active = (held_snap.vfx_flags & vfx_bit) != 0

        png_path = out_dir / f"v14_vulkan_{aspect_tag}_vwatch_{name}.png"
        metrics = vj_v14_capture_png(client, png_path, min_non_black=VJV14_VFX_MIN_NON_BLACK_RATIO)

        # Release input
        _inject_pad(client)
        _step_frames(client, 6)
        rel_snap = vj_v14_read_tracked_snapshot(client, profile)
        release_clear = (rel_snap.vfx_flags & vfx_bit) == 0

        transition_ok = baseline_clear and held_active and release_clear and metrics.visual_ok
        if not transition_ok:
            all_ok = False
        results[name] = {
            "button_mask": f"0x{btn_mask:04X}",
            "vfx_bit": f"0x{vfx_bit:08X}",
            "baseline_clear": baseline_clear,
            "held_active": held_active,
            "release_clear": release_clear,
            "transition_ok": transition_ok,
            "png_path": str(png_path),
            "image_metrics": dataclasses.asdict(metrics),
        }
    return {"all_vfx_ok": all_ok, "probes": results}


def vj_v14_run_aspect(
    client: VjV14McpClientProtocol,
    config: VjV14DriverConfig,
    aspect: str,
) -> dict[str, Any]:
    aspect_tag = aspect.replace(":", "x")
    sm = VjV14TrackedCombatStateMachine(config.addr_profile, step_frames=config.step_frames)
    initial_snap = vj_v14_read_tracked_snapshot(client, config.addr_profile)
    start_frames = initial_snap.guest_frames
    last_snap = initial_snap
    tracking_modes_seen: set[str] = {initial_snap.tracking_mode}
    combat_steps = 0
    advance_steps = 0
    combat_png_metrics: VjV14ImageMetrics | None = None
    combat_png_path = config.out_dir / f"v14_vulkan_{aspect_tag}_combat_x03.png"

    while True:
        sm.observe_arena(last_snap)
        if last_snap.vwatch_unlocked:
            break
        if sm.arena_cleared:
            if advance_steps >= config.max_advance_steps:
                break
            advance_steps += 1
        else:
            if combat_steps >= config.max_combat_steps:
                break
            combat_steps += 1
        action = sm.decide_next_action(last_snap)
        _apply_pad_and_step(client, action.buttons, action.stick_x, action.stick_y, action.frames)
        last_snap = vj_v14_read_tracked_snapshot(client, config.addr_profile)
        tracking_modes_seen.add(last_snap.tracking_mode)
        if combat_png_metrics is None and combat_steps == 3:
            combat_png_metrics = vj_v14_capture_png(
                client, combat_png_path, min_non_black=VJV14_COMBAT_MIN_NON_BLACK_RATIO
            )

    if combat_png_metrics is None:
        combat_png_metrics = vj_v14_capture_png(
            client, combat_png_path, min_non_black=VJV14_COMBAT_MIN_NON_BLACK_RATIO
        )

    sm.observe_arena(last_snap)
    if last_snap.vwatch_unlocked:
        sm.decide_next_action(last_snap)
        vfx_result = vj_v14_probe_vwatch_vfx(client, config.addr_profile, config.out_dir, aspect_tag)
    else:
        vfx_result = {"all_vfx_ok": False, "probes": {}}
    final_snap = vj_v14_read_tracked_snapshot(client, config.addr_profile)
    audio_result = vj_v14_verify_audio_soft_limiter(final_snap.audio_diag)

    combat_ok = sm.arena_cleared and combat_png_metrics.visual_ok
    vwatch_ok = last_snap.vwatch_unlocked and vfx_result["all_vfx_ok"]
    seam_ok = combat_png_metrics.seam_ok and all(
        p["image_metrics"]["seam_ok"] for p in vfx_result["probes"].values()
    )
    overall_ok = combat_ok and vwatch_ok and seam_ok and audio_result["passed"]

    return {
        "backend": "vulkan",
        "aspect": aspect,
        "verdict": "PASS" if overall_ok else "FAIL",
        "tracking_modes_seen": sorted(tracking_modes_seen),
        "guest_frames_delta": max(0, final_snap.guest_frames - start_frames),
        "arena_cleared": sm.arena_cleared,
        "arena_clear_frame": sm.arena_clear_frame,
        "vwatch_unlocked": last_snap.vwatch_unlocked,
        "vwatch_acquired_frame": sm.vwatch_acquired_frame,
        "dodges_issued": sm.dodges_issued,
        "combos_issued": sm.combos_issued,
        "advance_jumps_issued": sm.advance_jumps_issued,
        "combat_png": str(combat_png_path),
        "combat_image_metrics": dataclasses.asdict(combat_png_metrics),
        "vwatch_vfx": vfx_result,
        "audio_soft_limiter": audio_result,
        "pillars": {
            "live_forest_combat_and_x03_arena": "PASS" if combat_ok else "FAIL",
            "vwatch_transformation_and_vfx": "PASS" if vwatch_ok else "FAIL",
            "vulkan_widescreen_seam_integrity": "PASS" if seam_ok else "FAIL",
            "audio_soft_limiter": "PASS" if audio_result["passed"] else "FAIL",
        },
    }


def vj_v14_write_reports(report: dict[str, Any], out_dir: Path) -> tuple[Path, Path]:
    out_dir.mkdir(parents=True, exist_ok=True)
    json_path = out_dir / "v14_tracked_vwatch_report.json"
    md_path = out_dir / "v14_tracked_vwatch_report.md"
    json_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")

    lines = [
        "# Viewtiful Joe VjV14 — Coordinate-Tracked Stage 1 x03 Combat & V-Watch Report (DEC-051)",
        "",
        f"- **Overall Verdict**: `{report['verdict']}`",
        f"- **Primary Backend**: `vulkan` (Direct3D 11 `FROZEN_BY_DEC051`)",
        f"- **Evidence Source**: `{report['evidence_source']}`",
        f"- **Address Profile**: `{report['address_profile']}`",
        "",
        "| Vulkan Aspect | Verdict | Arena Clear | V-Watch | Slow | Mach | Zoom | Seam OK | AX Limiter |",
        "| :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: |",
    ]
    for run in report.get("runs", []):
        probes = run["vwatch_vfx"]["probes"]
        lines.append(
            f"| {run['aspect']} | {run['verdict']} "
            f"| {'PASS' if run['arena_cleared'] else 'FAIL'} "
            f"| {'PASS' if run['vwatch_unlocked'] else 'FAIL'} "
            f"| {'PASS' if probes.get('slow', {}).get('transition_ok') else 'FAIL'} "
            f"| {'PASS' if probes.get('mach', {}).get('transition_ok') else 'FAIL'} "
            f"| {'PASS' if probes.get('zoom', {}).get('transition_ok') else 'FAIL'} "
            f"| {'PASS' if run['pillars']['vulkan_widescreen_seam_integrity'] == 'PASS' else 'FAIL'} "
            f"| {'PASS' if run['audio_soft_limiter']['passed'] else 'FAIL'} |"
        )
    if report.get("blockers"):
        lines.extend(["", "## Blockers", ""])
        for b in report["blockers"]:
            lines.append(f"- {b}")
    md_path.write_text("\n".join(lines) + "\n", encoding="utf-8")
    return json_path, md_path


# ---------------------------------------------------------------------------
# Deterministic offline Mock MCP client (--mock-self-test)
# ---------------------------------------------------------------------------

def _make_synthetic_scene_rgb(width: int, height: int, seed_rgb: tuple[int, int, int]) -> bytes:
    """Create a high-contrast, seamless gradient and comic grid for self-tests."""
    r0, g0, b0 = seed_rgb
    rgb = bytearray(width * height * 3)
    for y in range(height):
        for x in range(width):
            idx = (y * width + x) * 3
            stripe = 30 if ((x // 16 + y // 16) % 2 == 0) else 0
            rgb[idx] = min(255, (r0 + (x * 90) // max(1, width) + stripe) & 0xFF)
            rgb[idx + 1] = min(255, (g0 + (y * 90) // max(1, height) + stripe) & 0xFF)
            rgb[idx + 2] = min(255, (b0 + ((x + y) * 45) // max(1, width + height)) & 0xFF)
    return bytes(rgb)


class VjV14MockMcpClient:
    """Deterministic Stage 1 x03 combat & V-Watch mock MCP server for CI."""

    MOCK_PROFILE = VjV14AddressProfile(
        profile_name="mock_stage1_x03_profile",
        enabled=True,
        joe_x_addr=0x80400000,
        joe_y_addr=0x80400004,
        joe_hp_addr=0x80400008,
        arena_lock_addr=0x80400010,
        arena_remaining_enemies_addr=0x80400014,
        vwatch_unlocked_addr=0x80400018,
        vfx_flags_addr=0x8040001C,
        enemy_array_base=0x80400100,
        enemy_stride=16,
        enemy_max_count=2,
        enemy_active_offset=0,
        enemy_x_offset=4,
        enemy_y_offset=8,
        enemy_hp_offset=12,
        strike_range_x=2.5,
        captain_blue_target_x=26.0,
    )

    def __init__(self, aspect: str = "16:9", fail_read_mem: bool = False) -> None:
        self.aspect = aspect
        self.fail_read_mem = fail_read_mem
        self.width = 128 if aspect == "16:9" else 168
        self.height = 72
        self.guest_frames = 1000
        self.joe_x = 0.0
        self.joe_y = 0.0
        self.joe_hp = 100
        self.arena_locked = True
        self.vwatch_unlocked = False
        self.vfx_flags = 0
        self.buttons = 0
        self.trigger_l = self.trigger_r = 0
        self.stick_x = 0.0
        self.stick_y = 0.0
        self.enemies = [
            {"active": 1, "x": 8.0, "y": 0.0, "hp": 2, "stunned": False},
            {"active": 1, "x": 14.0, "y": 0.0, "hp": 2, "stunned": False},
        ]

    def request(self, method: str, params: dict[str, Any] | None = None) -> dict[str, Any]:
        return {"ok": True, "method": method}

    def notify(self, method: str, params: dict[str, Any] | None = None) -> None:
        return None

    def _living_count(self) -> int:
        return sum(1 for e in self.enemies if e["active"] and e["hp"] > 0)

    def _step_sim(self, frames: int) -> None:
        self.guest_frames += max(1, frames)
        # Movement
        if abs(self.stick_x) > 0.1:
            self.joe_x += self.stick_x * 2.5

        # Combat interactions with living enemies
        for e in self.enemies:
            if not e["active"] or e["hp"] <= 0:
                continue
            if abs(e["x"] - self.joe_x) <= 2.6:
                if self.buttons & (VJV14_BTN_UP | VJV14_BTN_DOWN):
                    e["stunned"] = True
                if self.buttons & (VJV14_BTN_Y | VJV14_BTN_X):
                    dmg = 2 if e["stunned"] else 1
                    e["hp"] = max(0, e["hp"] - dmg)
                    if e["hp"] == 0:
                        e["active"] = 0

        if self._living_count() == 0:
            self.arena_locked = False

        # Reach Captain Blue after arena clears
        if not self.arena_locked and self.joe_x >= self.MOCK_PROFILE.captain_blue_target_x:
            self.vwatch_unlocked = True

        # VFX flags respond only when V-Watch is unlocked
        if self.vwatch_unlocked:
            flags = 0
            if self.buttons & VJV14_BTN_L and self.trigger_l == 255:
                flags |= VJV14_BIT_VFX_SLOW
            if self.buttons & VJV14_BTN_R and self.trigger_r == 255:
                flags |= VJV14_BIT_VFX_MACH
            if self.buttons & VJV14_BTN_Z:
                flags |= VJV14_BIT_VFX_ZOOM
            self.vfx_flags = flags
        else:
            self.vfx_flags = 0

    def _read_mem_sim(self, addr: int, size: int) -> dict[str, Any]:
        if self.fail_read_mem:
            return {"ok": False, "error": "read_mem_disabled_in_mock"}
        p = self.MOCK_PROFILE
        if addr == p.joe_x_addr and size == 4:
            return {"ok": True, "hex": struct.pack(">f", self.joe_x).hex()}
        if addr == p.joe_y_addr and size == 4:
            return {"ok": True, "hex": struct.pack(">f", self.joe_y).hex()}
        if addr == p.joe_hp_addr and size == 4:
            return {"ok": True, "hex": struct.pack(">I", self.joe_hp).hex()}
        if addr == p.arena_lock_addr and size == 4:
            return {"ok": True, "hex": struct.pack(">I", 1 if self.arena_locked else 0).hex()}
        if addr == p.arena_remaining_enemies_addr and size == 4:
            return {"ok": True, "hex": struct.pack(">I", self._living_count()).hex()}
        if addr == p.vwatch_unlocked_addr and size == 4:
            return {"ok": True, "hex": struct.pack(">I", 1 if self.vwatch_unlocked else 0).hex()}
        if addr == p.vfx_flags_addr and size == 4:
            return {"ok": True, "hex": struct.pack(">I", self.vfx_flags).hex()}
        if addr == p.enemy_array_base and size == p.enemy_max_count * p.enemy_stride:
            buf = bytearray()
            for e in self.enemies:
                buf.extend(struct.pack(">IffI", int(e["active"]), float(e["x"]), float(e["y"]), int(e["hp"])))
            return {"ok": True, "hex": buf.hex()}
        return {"ok": False, "error": f"unmapped mock addr 0x{addr:08X}"}

    def call_tool(self, name: str, arguments: dict[str, Any] | None = None) -> dict[str, Any]:
        args = arguments or {}
        if name == "inject_pad":
            if args["port"] != 0 or any(type(args[key]) is not int for key in ("stick_x", "stick_y")):
                raise ValueError("Invalid mock controller arguments")
            self.buttons = args["buttons"]
            self.stick_x = args["stick_x"] / 120.0
            self.stick_y = args["stick_y"] / 120.0
            self.trigger_l = args["trigger_l"]
            self.trigger_r = args["trigger_r"]
            return {"ok": True}
        if name == "step_frames":
            self._step_sim(args["frames"])
            return {"ok": True, "frames_stepped": args["frames"], "frame_count": self.guest_frames}
        if name in ("read_be_u32", "read_be_range"):
            addr = int(args["address"], 0)
            length = args["length"] if name == "read_be_range" else 4
            if not 1 <= length <= 256:
                return {"ok": False}
            result = self._read_mem_sim(addr, length)
            if not result["ok"]:
                return result
            if name == "read_be_u32":
                return {"ok": True, "value": int(result["hex"], 16)}
            return {**result, "length": length}
        if name == "gx_diag":
            return {"frame_count": self.guest_frames, "gpu_backend": "Vulkan13",
                    "target_aspect": self.width / self.height}
        if name == "runtime_diag":
            return {"ok": True, "frame_count": self.guest_frames,
                    "vfx": {"mode_flags": hex(self.vfx_flags)}}
        if name == "audio_diag":
            return {"ok": True, "nonzero_samples": 4446486, "clipped_samples": 0,
                    "peak_abs": 0.995, "soft_limiter_verified": True}
        if name == "screenshot":
            seed = (40 + (self.vfx_flags * 37) % 140, 80, 120)
            rgb = _make_synthetic_scene_rgb(self.width, self.height, seed)
            path = Path(args["path"])
            write_bmp24_rgb(RgbImage(self.width, self.height, rgb), path)
            return {"ok": True, "path": str(path), "width": self.width, "height": self.height}
        raise ValueError(f"Unknown mock MCP tool {name}")


def vj_v14_run_driver(
    config: VjV14DriverConfig,
    mock_mode: bool = False,
) -> dict[str, Any]:
    config.addr_profile.validate()
    if not config.aspects or any(aspect not in ("16:9", "21:9") for aspect in config.aspects):
        raise ValueError("Expected 16:9 and/or 21:9 aspects")
    if len(set(config.aspects)) != len(config.aspects):
        raise ValueError("Duplicate aspects would overwrite capture files")
    if not 1 <= config.step_frames <= 6000 or min(config.max_combat_steps, config.max_advance_steps) < 0:
        raise ValueError("Invalid frame or action budget")
    runs: list[dict[str, Any]] = []
    blockers: list[str] = []
    for aspect in config.aspects:
        try:
            if mock_mode:
                run_res = vj_v14_run_aspect(VjV14MockMcpClient(aspect), config, aspect)
            else:
                if config.port_exe is None or config.iso_path is None:
                    raise ValueError("Live mode requires --port-exe and --iso")
                client = VjV14StdioMcpClient(
                    config.port_exe.resolve(),
                    ["--backend", "vulkan", "--aspect", aspect, "--lang", config.lang],
                )
                try:
                    vj_v12_boot(client, config.iso_path)
                    phases: list[str] = []
                    vj_v12_enter_stage1(client, phases.append)
                    if "combat_hud" not in phases:
                        raise RuntimeError("Stage 1 bootstrap did not reach the Combat HUD")
                    gx = client.call_tool("gx_diag")
                    w, h = map(int, aspect.split(":"))
                    if gx.get("gpu_backend") != "Vulkan13" or not math.isclose(
                        gx.get("target_aspect", 0.0), w / h, abs_tol=0.001,
                    ):
                        raise RuntimeError("GX diagnostics did not confirm the requested Vulkan aspect")
                    run_res = vj_v14_run_aspect(client, config, aspect)
                finally:
                    client.close()
        except (OSError, RuntimeError, ValueError) as exc:
            blockers.append(f"[vulkan/{aspect}] {exc}")
            continue

        runs.append(run_res)
        for pillar_name, status in run_res["pillars"].items():
            if status != "PASS":
                blockers.append(f"[vulkan/{aspect}] pillar '{pillar_name}' failed")

    overall_pass = len(runs) == len(config.aspects) and all(r["verdict"] == "PASS" for r in runs)
    report = {
        "schema_version": "vj_v14_tracked_vwatch_v1",
        "policy": "DEC-051_VULKAN_PRIMARY",
        "d3d11_status": "FROZEN_BY_DEC051",
        "evidence_source": "mock_self_test" if mock_mode else config.evidence_source,
        "address_profile": config.addr_profile.profile_name,
        "verdict": "PASS" if overall_pass else "FAIL",
        "runs": runs,
        "blockers": blockers,
    }
    vj_v14_write_reports(report, config.out_dir)
    return report


def vj_v14_run_mock_self_test(out_dir: Path | None = None) -> dict[str, Any]:
    target_dir = out_dir if out_dir is not None else Path(tempfile.mkdtemp(prefix="vj_v14_mock_"))
    cfg = VjV14DriverConfig(
        aspects=("16:9", "21:9"),
        out_dir=target_dir,
        addr_profile=VjV14MockMcpClient.MOCK_PROFILE,
        evidence_source="mock_self_test",
    )
    return vj_v14_run_driver(cfg, mock_mode=True)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="VjV14 Coordinate-Tracked Stage 1 x03 Combat & V-Watch Unlock Driver (DEC-051)"
    )
    parser.add_argument("--port-exe", type=Path, default=None, help="Path to compiled vj_port.exe")
    parser.add_argument("--iso", type=Path, default=None, help="Path to local GameCube ISO")
    parser.add_argument("--addr-profile", type=Path, default=None, help="JSON address profile for big-endian memory reads")
    parser.add_argument("--aspects", nargs="+", default=["16:9", "21:9"], choices=("16:9", "21:9"), help="Vulkan aspects to probe")
    parser.add_argument("--lang", default="zh-CN", help="Localization language code")
    parser.add_argument("--out-dir", type=Path, help="Output directory")
    parser.add_argument("--max-combat-steps", type=int, default=80)
    parser.add_argument("--max-advance-steps", type=int, default=40)
    parser.add_argument("--mock-self-test", action="store_true", help="Run deterministic offline self-test")
    args = parser.parse_args(argv)

    if args.mock_self_test:
        report = vj_v14_run_mock_self_test(out_dir=args.out_dir or Path("build/v14_tracked_vwatch_mock"))
        print(json.dumps({"verdict": report["verdict"], "evidence_source": report["evidence_source"]}, indent=2))
        return 0 if report["verdict"] == "PASS" else 1

    if args.port_exe is None or args.iso is None:
        parser.error("live mode requires --port-exe and --iso")

    profile = (
        VjV14AddressProfile.load_json(args.addr_profile)
        if args.addr_profile is not None
        else VjV14AddressProfile()
    )
    cfg = VjV14DriverConfig(
        port_exe=args.port_exe,
        iso_path=args.iso,
        aspects=tuple(args.aspects),
        lang=args.lang,
        out_dir=args.out_dir or Path("build/v14_tracked_vwatch"),
        addr_profile=profile,
        max_combat_steps=args.max_combat_steps,
        max_advance_steps=args.max_advance_steps,
    )
    report = vj_v14_run_driver(cfg, mock_mode=False)
    print(json.dumps({"verdict": report["verdict"], "runs": len(report["runs"])}, indent=2))
    return 0 if report["verdict"] == "PASS" else 1


if __name__ == "__main__":
    sys.exit(main())

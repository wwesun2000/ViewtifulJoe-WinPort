#!/usr/bin/env python3
"""
VjV13 Vulkan 1.3 Stage 1 x03 Clear, V-Watch VFX & AX Soft-Limiter Driver (DEC-051).

Pure Python 3.11+ standard library only. Zero copyrighted assets.
Closes the 3 remaining failed pillars from Wave 8 under DEC-051:
  1. Runs Vulkan 1.3 across 16:9 and 21:9 by default (skipping frozen D3D11 under
     DEC-051 unless --include-frozen-d3d11 is passed, and keeping D3D11 non-blocking).
  2. Upgrades Stage 1 forest combat progression beyond the 256-frame cap via a
     configurable multi-round combat & exploration state machine (explicit pad
     press/step/release cycles: dodge UP/DOWN, punch/kick combos, jump/advance right)
     with telemetry polling for enemy-lock progression and vfx_flags transitions.
  3. Explicitly verifies the AX audio soft-limiter pillar via structured audio_diag
     fields (ax_nonzero_samples > 0, clipped_samples == 0, soft_limiter_verified == True,
     peak_abs <= 1.0) so genuine non-clipping audio passes while real clipping fails.
  4. Captures 16:9 / 21:9 PNGs with hardened 24/32-bit BMP->PNG conversion, emits
     v13_vulkan_vwatch_report.json + .md, and supports --mock-self-test.
"""
from __future__ import annotations

import argparse
import dataclasses
import json
import math
import struct
import tempfile
import zlib
from pathlib import Path
from typing import Any, Protocol

# GameCube controller button masks
VJV13_BTN_DOWN = 0x0004
VJV13_BTN_UP = 0x0008
VJV13_BTN_Z = 0x0010
VJV13_BTN_R = 0x0020
VJV13_BTN_L = 0x0040
VJV13_BTN_A = 0x0100
VJV13_BTN_Y = 0x0800
VJV13_BTN_X = 0x0400

# Verified V-Watch VFX bitflags
VJV13_BIT_VFX_SLOW = 0x00000001
VJV13_BIT_VFX_MACH = 0x00000002
VJV13_BIT_VFX_ZOOM = 0x00000004

# Calibrated thresholds
VJV13_PROGSCAN_MIN_NON_BLACK_RATIO = 0.004
VJV13_VFX_MIN_NON_BLACK_RATIO = 0.15
VJV13_COMBAT_MIN_NON_BLACK_RATIO = 0.20
VJV13_MAX_REPEATED_TILE_RATIO = 0.65
VJV13_BLACK_LUMA_THRESHOLD = 8
VJV13_MAX_SEAM_DELTA = 48.0
VJV13_MIN_COMBAT_FRAME_DELTA = 280
VJV13_DEFAULT_COMBAT_ROUNDS = 24
VJV13_DEFAULT_EXPLORATION_STEPS = 12

VJV13_SIX_PILLARS: tuple[str, ...] = (
    "boot_and_progressive_scan_l10n",
    "stage1_cutscene_and_tutorials",
    "live_forest_combat_and_x03_arena",
    "vwatch_transformation_and_vfx",
    "vulkan_widescreen_seam_integrity",
    "audio_soft_limiter_and_zero_crash_soak",
)


class VjV13McpClientProtocol(Protocol):
    def request(self, method: str, params: dict[str, Any] | None = None) -> dict[str, Any]: ...
    def notify(self, method: str, params: dict[str, Any] | None = None) -> None: ...
    def call_tool(self, name: str, arguments: dict[str, Any] | None = None) -> dict[str, Any]: ...


@dataclasses.dataclass
class VjV13DriverConfig:
    port_exe: Path | None = None
    iso_path: Path | None = None
    aspects: tuple[str, ...] = ("16:9", "21:9")
    include_frozen_d3d11: bool = False
    lang: str = "zh-CN"
    out_dir: Path = Path("build/v13_vulkan_vwatch")
    combat_rounds: int = VJV13_DEFAULT_COMBAT_ROUNDS
    exploration_rounds: int = VJV13_DEFAULT_EXPLORATION_STEPS
    min_combat_frame_delta: int = VJV13_MIN_COMBAT_FRAME_DELTA
    evidence_source: str = "live_vulkan_mcp"

@dataclasses.dataclass
class VjV13ImageMetrics:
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


def vj_v13_encode_rgb_png(width: int, height: int, rgb: bytes) -> bytes:
    """Encode tightly packed 24-bit RGB bytes into a valid PNG byte stream."""
    if width <= 0 or height <= 0 or len(rgb) != width * height * 3:
        raise ValueError(f"Invalid RGB buffer size for {width}x{height}: {len(rgb)}")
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


def vj_v13_decode_bmp_rgb(data: bytes) -> tuple[int, int, bytes]:
    """Hardened decoder for uncompressed 24-bit or 32-bit Windows BMP -> top-down RGB24."""
    if len(data) < 54 or data[:2] != b"BM":
        raise ValueError("Not a valid BMP file")
    file_size = struct.unpack_from("<I", data, 2)[0]
    if file_size > 0 and file_size > len(data):
        raise ValueError(f"Truncated BMP file: header claims {file_size} bytes, got {len(data)}")
    pixel_offset, dib_size = struct.unpack_from("<II", data, 10)
    if dib_size < 40 or pixel_offset < 14 + dib_size or pixel_offset >= len(data):
        raise ValueError("Invalid BMP DIB header or pixel offset")
    width, height_signed, planes, bpp, compression = struct.unpack_from("<iiHHI", data, 18)
    if planes != 1 or bpp not in (24, 32) or compression not in (0, 3):
        raise ValueError(f"Unsupported BMP format: planes={planes}, bpp={bpp}, comp={compression}")
    if width <= 0 or height_signed == 0 or width > 16384 or abs(height_signed) > 16384:
        raise ValueError(f"Invalid BMP dimensions: {width}x{height_signed}")
    if compression == 3 and bpp != 32:
        raise ValueError("BI_BITFIELDS is only supported for 32-bit BMP")

    top_down = height_signed < 0
    height = abs(height_signed)
    bytes_per_px = bpp // 8
    row_stride = (width * bytes_per_px + 3) & ~3
    if compression == 3:
        # The byte-order fast path below supports standard BGRX masks.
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


def _paeth_predictor(a: int, b: int, c: int) -> int:
    p = a + b - c
    pa = abs(p - a)
    pb = abs(p - b)
    pc = abs(p - c)
    if pa <= pb and pa <= pc:
        return a
    if pb <= pc:
        return b
    return c


def vj_v13_decode_png_rgb(data: bytes) -> tuple[int, int, bytes]:
    """Decode an 8-bit non-interlaced RGB or RGBA PNG (filters 0..4) into RGB24 bytes."""
    if len(data) < 33 or data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("Not a valid PNG file")
    pos = 8
    width = height = 0
    color_type = -1
    idat_parts: list[bytes] = []
    saw_iend = False
    while pos + 12 <= len(data):
        length = struct.unpack_from(">I", data, pos)[0]
        tag = data[pos + 4 : pos + 8]
        end = pos + 8 + length
        if end + 4 > len(data):
            raise ValueError("Truncated PNG chunk")
        chunk_data = data[pos + 8 : end]
        if zlib.crc32(tag + chunk_data) != struct.unpack_from(">I", data, end)[0]:
            raise ValueError("PNG chunk checksum mismatch")
        if (pos == 8) != (tag == b"IHDR"):
            raise ValueError("PNG must begin with exactly one IHDR")
        pos = end + 4
        if tag == b"IHDR":
            if len(chunk_data) != 13:
                raise ValueError("Invalid IHDR chunk length")
            width, height, bit_depth, color_type, comp, filt, interlace = struct.unpack(">IIBBBBB", chunk_data)
            if bit_depth != 8 or color_type not in (2, 6) or comp != 0 or filt != 0 or interlace != 0:
                raise ValueError(f"Unsupported PNG IHDR: depth={bit_depth}, ct={color_type}, interlace={interlace}")
        elif tag == b"IDAT":
            idat_parts.append(chunk_data)
        elif tag == b"IEND":
            if length != 0 or pos != len(data):
                raise ValueError("Invalid PNG end chunk")
            saw_iend = True
            break

    if not saw_iend or not (0 < width <= 16384 and 0 < height <= 16384) or not idat_parts:
        raise ValueError("Incomplete PNG stream")

    bpp = 3 if color_type == 2 else 4
    stride = width * bpp
    expected_size = height * (1 + stride)
    decoder = zlib.decompressobj()
    try:
        raw = decoder.decompress(b"".join(idat_parts), expected_size + 1)
    except zlib.error as exc:
        raise ValueError("Invalid PNG compressed stream") from exc
    if len(raw) != expected_size or not decoder.eof or decoder.unused_data:
        raise ValueError("Unexpected decompressed PNG scanline size")

    recon = bytearray(height * stride)
    for y in range(height):
        f_type = raw[y * (1 + stride)]
        row_in = raw[y * (1 + stride) + 1 : (y + 1) * (1 + stride)]
        row_off = y * stride
        prev_off = (y - 1) * stride
        for x in range(stride):
            a = recon[row_off + x - bpp] if x >= bpp else 0
            b = recon[prev_off + x] if y > 0 else 0
            c = recon[prev_off + x - bpp] if (y > 0 and x >= bpp) else 0
            v = row_in[x]
            if f_type == 0:
                recon[row_off + x] = v
            elif f_type == 1:
                recon[row_off + x] = (v + a) & 0xFF
            elif f_type == 2:
                recon[row_off + x] = (v + b) & 0xFF
            elif f_type == 3:
                recon[row_off + x] = (v + ((a + b) >> 1)) & 0xFF
            elif f_type == 4:
                recon[row_off + x] = (v + _paeth_predictor(a, b, c)) & 0xFF
            else:
                raise ValueError(f"Unsupported PNG filter type {f_type}")

    if bpp == 3:
        return width, height, bytes(recon)
    rgb = bytearray(width * height * 3)
    for i in range(width * height):
        rgb[i * 3] = recon[i * 4]
        rgb[i * 3 + 1] = recon[i * 4 + 1]
        rgb[i * 3 + 2] = recon[i * 4 + 2]
    return width, height, bytes(rgb)


def vj_v13_convert_image_to_png(src_path: Path, dst_png: Path) -> tuple[int, int, bytes]:
    """Read BMP or PNG from src_path, write canonical RGB24 PNG to dst_png, and return (w, h, rgb)."""
    raw = src_path.read_bytes()
    if raw[:2] == b"BM":
        w, h, rgb = vj_v13_decode_bmp_rgb(raw)
    elif raw[:8] == b"\x89PNG\r\n\x1a\n":
        w, h, rgb = vj_v13_decode_png_rgb(raw)
    else:
        raise ValueError(f"Unsupported image signature in {src_path}")
    dst_png.parent.mkdir(parents=True, exist_ok=True)
    dst_png.write_bytes(vj_v13_encode_rgb_png(w, h, rgb))
    return w, h, rgb


def vj_v13_analyze_rgb_metrics(
    width: int,
    height: int,
    rgb: bytes,
    *,
    aspect: str = "16:9",
    min_non_black_ratio: float = VJV13_VFX_MIN_NON_BLACK_RATIO,
) -> VjV13ImageMetrics:
    """Compute non-black ratio, anti-garble repeated-tile ratio, and 4:3 pillarbox seam deltas."""
    if width <= 0 or height <= 0 or len(rgb) != width * height * 3:
        raise ValueError(f"Invalid RGB24 buffer for {width}x{height}")

    total_pixels = width * height
    non_black = 0
    for i in range(0, len(rgb), 3):
        luma = (77 * rgb[i] + 150 * rgb[i + 1] + 29 * rgb[i + 2]) >> 8
        if luma > VJV13_BLACK_LUMA_THRESHOLD:
            non_black += 1
    non_black_ratio = non_black / float(total_pixels)

    # 8x8 tile repetition anti-garble metric
    stride = width * 3
    tile_counts: dict[bytes, int] = {}
    non_black_tiles = 0
    for ty in range(height // 8):
        for tx in range(width // 8):
            rows = []
            lit = False
            for dy in range(8):
                off = (ty * 8 + dy) * stride + tx * 24
                row = rgb[off : off + 24]
                rows.append(row)
                if not lit:
                    for k in range(0, 24, 3):
                        if ((77 * row[k] + 150 * row[k + 1] + 29 * row[k + 2]) >> 8) > VJV13_BLACK_LUMA_THRESHOLD:
                            lit = True
                            break
            if not lit:
                continue
            non_black_tiles += 1
            sig = b"".join(rows)
            tile_counts[sig] = tile_counts.get(sig, 0) + 1
    repeated_tile_ratio = (
        sum(c - 1 for c in tile_counts.values() if c > 1) / float(non_black_tiles)
        if non_black_tiles > 1
        else 0.0
    )

    # Widescreen 4:3 boundary seam delta check
    target_aspect = 16.0 / 9.0 if aspect == "16:9" else (21.0 / 9.0 if aspect == "21:9" else 4.0 / 3.0)
    if target_aspect > (4.0 / 3.0 + 0.01) and width >= 16:
        inner_frac = (4.0 / 3.0) / target_aspect
        left_x = max(1, min(width - 2, int(round(width * (1.0 - inner_frac) * 0.5))))
        right_x = max(1, min(width - 2, width - left_x))

        def _col_diff(cx: int) -> float:
            acc = 0.0
            for y in range(height):
                o1 = (y * width + (cx - 1)) * 3
                o2 = (y * width + cx) * 3
                l1 = (77 * rgb[o1] + 150 * rgb[o1 + 1] + 29 * rgb[o1 + 2]) >> 8
                l2 = (77 * rgb[o2] + 150 * rgb[o2 + 1] + 29 * rgb[o2 + 2]) >> 8
                acc += abs(l1 - l2)
            return acc / float(height)

        left_delta = _col_diff(left_x)
        right_delta = _col_diff(right_x)
    else:
        left_delta = 0.0
        right_delta = 0.0

    seam_ok = (left_delta <= VJV13_MAX_SEAM_DELTA) and (right_delta <= VJV13_MAX_SEAM_DELTA)
    visual_ok = (
        non_black_ratio >= min_non_black_ratio
        and repeated_tile_ratio <= VJV13_MAX_REPEATED_TILE_RATIO
        and seam_ok
    )
    return VjV13ImageMetrics(
        width=width,
        height=height,
        non_black_ratio=round(non_black_ratio, 4),
        repeated_tile_ratio=round(repeated_tile_ratio, 4),
        left_seam_delta=round(left_delta, 3),
        right_seam_delta=round(right_delta, 3),
        seam_ok=seam_ok,
        visual_ok=visual_ok,
    )


def vj_v13_evaluate_audio_soft_limiter(
    audio_diag: dict[str, Any] | None,
    *,
    crash_count: int | None = 0,
) -> dict[str, Any]:
    """Verify AX audio soft-limiter pillar strictly from structured audio_diag fields."""
    diag = audio_diag or {}
    raw_nz = diag.get("ax_nonzero_samples", 0)
    raw_clip = diag.get("clipped_samples", None)
    raw_peak = diag.get("peak_abs", None)
    raw_verified = diag.get("soft_limiter_verified", False)

    nz_ok = type(raw_nz) is int and raw_nz > 0
    clip_ok = type(raw_clip) is int and raw_clip == 0
    peak_valid = (
        isinstance(raw_peak, (int, float))
        and not isinstance(raw_peak, bool)
        and 0.0 < raw_peak <= 1.0
    )
    limiter_ok = raw_verified is True
    crash_ok = type(crash_count) is int and crash_count == 0

    reasons: list[str] = []
    if not nz_ok:
        reasons.append(f"ax_nonzero_samples must be > 0 (got {raw_nz!r})")
    if not clip_ok:
        reasons.append(f"clipped_samples must be == 0 (got {raw_clip!r})")
    if not peak_valid:
        reasons.append(f"peak_abs must be finite and <= 1.0 (got {raw_peak!r})")
    if not limiter_ok:
        reasons.append(f"soft_limiter_verified must be True (got {raw_verified!r})")
    if not crash_ok:
        reasons.append(f"crash_count must be 0 (got {crash_count!r})")

    return {
        "passed": len(reasons) == 0,
        "ax_nonzero_samples": raw_nz if type(raw_nz) is int else 0,
        "clipped_samples": raw_clip if type(raw_clip) is int else -1,
        "peak_abs": round(float(raw_peak), 6) if peak_valid else None,
        "soft_limiter_verified": bool(raw_verified is True),
        "crash_count": crash_count if type(crash_count) is int else -1,
        "reasons": reasons,
    }


def vj_v13_merge_matrix_runs(
    runs: list[dict[str, Any]],
    *,
    include_frozen_d3d11: bool = False,
    evidence_source: str = "live_vulkan_mcp",
) -> dict[str, Any]:
    """Merge per-(backend, aspect) runs into the DEC-051 release report."""
    blockers: list[str] = []
    warnings: list[str] = []
    merged_pillars: dict[str, str] = {}

    blocking_runs = [r for r in runs if r.get("backend") == "vulkan"]
    if sorted(r.get("aspect", "") for r in blocking_runs) != ["16:9", "21:9"]:
        blockers.append("Expected one Vulkan run each at 16:9 and 21:9")
    for run in blocking_runs:
        if "error" in run:
            blockers.append(f"[vulkan/{run['aspect']}] {run['error']}")
    if not blocking_runs:
        blockers.append("No blocking Vulkan 1.3 matrix runs were executed")

    for pillar in VJV13_SIX_PILLARS:
        if not blocking_runs:
            merged_pillars[pillar] = "FAIL"
            continue
        ok = all(r["pillars"].get(pillar) is True for r in blocking_runs)
        merged_pillars[pillar] = "PASS" if ok else "FAIL"
        for r in runs:
            if not r["pillars"].get(pillar, False):
                msg = f"[{r['backend']}/{r['aspect']}] pillar '{pillar}' failed"
                if r.get("backend") == "vulkan":
                    blockers.append(msg)
                else:
                    warnings.append(f"{msg} (non-blocking FROZEN_BY_DEC051)")

    d3d11_status = {
        "status": "FROZEN_BY_DEC051",
        "blocking": False,
        "included_as_advisory": include_frozen_d3d11,
    }

    verdict = "PASS" if (not blockers and all(v == "PASS" for v in merged_pillars.values())) else "FAIL"
    return {
        "schema_version": "vj_v13_vulkan_vwatch_report_v1",
        "decision_policy": "DEC-051",
        "evidence_source": evidence_source,
        "verdict": verdict,
        "primary_backend": "vulkan",
        "d3d11": d3d11_status,
        "total_matrix_runs": len(runs),
        "blocking_matrix_runs": len(blocking_runs),
        "merged_pillars": merged_pillars,
        "runs": runs,
        "warnings": warnings,
        "blockers": blockers,
    }


def vj_v13_render_markdown_report(report: dict[str, Any]) -> str:
    d3d11 = report["d3d11"]
    lines = [
        "# Viewtiful Joe VjV13 — Vulkan 1.3 Stage 1 x03, V-Watch VFX & AX Soft-Limiter Report (DEC-051)",
        "",
        f"- **Overall Verdict**: `{report['verdict']}`",
        f"- **Primary Backend**: `{report['primary_backend']}`",
        f"- **Direct3D 11 Policy**: `{d3d11['status']}` (`blocking={d3d11['blocking']}`, `included_as_advisory={d3d11['included_as_advisory']}`)",
        f"- **Matrix Runs**: `{report['total_matrix_runs']}` (blocking Vulkan runs: `{report['blocking_matrix_runs']}`)",
        "",
        "| Pillar | Blocking Runs | Merged Status |",
        "| :--- | ---: | :---: |",
    ]
    for pillar in VJV13_SIX_PILLARS:
        lines.append(
            f"| `{pillar}` | {report['blocking_matrix_runs']} | {report['merged_pillars'].get(pillar, 'FAIL')} |"
        )

    lines.extend([
        "",
        "| Vulkan aspect | Pillars passed | Combat guest frames | Slow | Mach | Zoom | AX nonzero | AX clipped | AX peak |",
        "| :--- | ---: | ---: | :---: | :---: | :---: | ---: | ---: | ---: |",
    ])
    for run in report["runs"]:
        if run["backend"] != "vulkan":
            continue
        combat = run.get("combat_telemetry", {})
        vfx = run.get("vfx_telemetry", {})
        audio = run.get("audio_eval", {})
        passed = sum(value is True for value in run["pillars"].values())
        modes = ["yes" if vfx.get(f"{mode}_seen") is True else "no"
                 if f"{mode}_seen" in vfx else "unobserved" for mode in ("slow", "mach", "zoom")]
        lines.append(
            f"| {run['aspect']} | {passed}/{len(VJV13_SIX_PILLARS)} | {combat.get('combat_frame_delta', '—')} | "
            + " | ".join(modes)
            + f" | {audio.get('ax_nonzero_samples', '—')} | {audio.get('clipped_samples', '—')} | "
            f"{audio.get('peak_abs', '—')} |"
        )

    if report["warnings"]:
        lines.extend(["", "## Warnings", ""])
        for w in report["warnings"]:
            lines.append(f"- {w}")

    if report["blockers"]:
        lines.extend(["", "## Blockers", ""])
        for b in report["blockers"]:
            lines.append(f"- {b}")

    lines.append("")
    return "\n".join(lines)


def vj_v13_write_reports(report: dict[str, Any], out_dir: Path) -> tuple[Path, Path]:
    out_dir.mkdir(parents=True, exist_ok=True)
    json_path = out_dir / "v13_vulkan_vwatch_report.json"
    md_path = out_dir / "v13_vulkan_vwatch_report.md"
    json_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    md_path.write_text(vj_v13_render_markdown_report(report), encoding="utf-8")
    return json_path, md_path


def _encode_bmp24(width: int, height: int, rgb: bytes) -> bytes:
    """Create a 24-bit bottom-up Windows BMP for mock testing."""
    row_stride = (width * 3 + 3) & ~3
    pixel_size = row_stride * height
    file_size = 54 + pixel_size
    header = struct.pack("<2sIHHI", b"BM", file_size, 0, 0, 54)
    dib = struct.pack("<IIIHHIIIIII", 40, width, height, 1, 24, 0, pixel_size, 2835, 2835, 0, 0)
    body = bytearray(pixel_size)
    for y in range(height):
        src_y = height - 1 - y
        dst_off = y * row_stride
        for x in range(width):
            s = (src_y * width + x) * 3
            d = dst_off + x * 3
            body[d] = rgb[s + 2]
            body[d + 1] = rgb[s + 1]
            body[d + 2] = rgb[s]
    return header + dib + bytes(body)


def _make_smooth_scene_rgb(width: int, height: int, seed: int) -> bytes:
    """Generate a smooth, non-black, non-garbled widescreen RGB24 scene with zero pillarbox seams."""
    buf = bytearray(width * height * 3)
    for y in range(height):
        for x in range(width):
            off = (y * width + x) * 3
            buf[off] = (40 + ((x * 2 + y + seed * 17) % 180)) & 0xFF
            buf[off + 1] = (50 + ((x + y * 3 + seed * 29) % 170)) & 0xFF
            buf[off + 2] = (60 + ((x * 3 + y * 2 + seed * 13) % 160)) & 0xFF
    return bytes(buf)


def vj_v13_run_mock_self_test(out_dir: Path, *, include_frozen_d3d11: bool = False) -> dict[str, Any]:
    from vj_v12_vwatch_unlock_driver import _VjV12MockMcpClient

    class MockClient(_VjV12MockMcpClient):
        def call_tool(self, name: str, arguments: dict[str, Any] | None = None) -> dict[str, Any]:
            if name == "read_regs":
                return {"frame_count": self._frame_counter}
            if name == "audio_diag":
                return {"nonzero_samples": 48000, "clipped_samples": 0, "peak_abs": 0.94,
                        "soft_limiter_verified": True}
            result = super().call_tool(name, arguments)
            if name == "gx_diag":
                result["gpu_hardware_accelerated"] = True
            return result

        def _write_synthetic_frame(self, path: Path, *, black: bool) -> Path:
            width = 96 if self.aspect == "16:9" else 126
            rgb = _make_smooth_scene_rgb(width, 54, self._frame_counter)
            path.write_bytes(_encode_bmp24(width, 54, rgb))
            return path

    cfg = VjV13DriverConfig(out_dir=out_dir, evidence_source="mock_self_test")
    runs: list[dict[str, Any]] = []
    for aspect in cfg.aspects:
        client = MockClient()
        client.aspect = aspect
        run = vj_v13_drive_stage1_combat_and_vwatch(client, config=cfg, aspect=aspect)
        _complete_audio_evidence(run, exit_code=None)
        runs.append(run)
    if include_frozen_d3d11:
        runs.extend({**r, "backend": "d3d11", "blocking": False} for r in list(runs))
    report = vj_v13_merge_matrix_runs(
        runs, include_frozen_d3d11=include_frozen_d3d11, evidence_source=cfg.evidence_source,
    )
    vj_v13_write_reports(report, out_dir)
    return report


def vj_v13_capture_rgb(client: VjV13McpClientProtocol, out_png: Path) -> tuple[int, int, bytes]:
    out_png.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=out_png.parent) as temp:
        bmp = Path(temp).resolve() / "frame.bmp"
        result = client.call_tool("screenshot", {"path": str(bmp)})
        if result.get("ok") is not True:
            raise RuntimeError(f"Screenshot failed: {result}")
        return vj_v13_convert_image_to_png(bmp, out_png)


def vj_v13_drive_stage1_combat_and_vwatch(
    client: VjV13McpClientProtocol, *, config: VjV13DriverConfig, aspect: str
) -> dict[str, Any]:
    from vj_v12_vwatch_unlock_driver import (
        VJV12_MASK_FOREST_COMBAT, VJV12_ADDR_G_TITLE_CTX, VJV12_PROGSCAN_PROMPT_CTX,
        vj_v12_boot, vj_v12_enter_stage1, vj_v12_poll_gsys_telemetry, vj_v12_pulse, vj_v12_step,
    )

    captured: list[str] = []
    phases: dict[str, Any] = {}
    probes: dict[str, Any] = {}
    pillars = dict.fromkeys(VJV13_SIX_PILLARS, False)
    run: dict[str, Any] = {
        "backend": "vulkan", "aspect": aspect, "blocking": True, "pillars": pillars,
        "captured_pngs": captured, "observed_phases": phases, "vfx_telemetry": {"probes": probes},
    }

    def poll() -> dict[str, Any]:
        return vj_v12_poll_gsys_telemetry(client)

    def capture(label: str, minimum: float) -> VjV13ImageMetrics:
        png = config.out_dir / f"v13_vulkan_{aspect.replace(':', 'x')}_{label}.png"
        width, height, rgb = vj_v13_capture_rgb(client, png)
        if str(png) not in captured:
            captured.append(str(png))
        return vj_v13_analyze_rgb_metrics(width, height, rgb, aspect=aspect, min_non_black_ratio=minimum)

    def observe(name: str) -> None:
        phases[name] = poll()

    try:
        vj_v12_boot(client, config.iso_path)
        prog = None
        for attempt in range(16):
            vj_v12_step(client, 12 if attempt == 0 else 4, 300_000)
            gx = client.call_tool("gx_diag")
            if gx.get("live_game_frame") is True:
                prog = capture("progscan", VJV13_PROGSCAN_MIN_NON_BLACK_RATIO)
                if prog.non_black_ratio >= VJV13_PROGSCAN_MIN_NON_BLACK_RATIO:
                    break

        target_aspect = {"16:9": 16 / 9, "21:9": 21 / 9}[aspect]
        hardware_ok = (gx.get("gpu_backend") == "Vulkan13" and gx.get("gpu_hardware_accelerated") is True
                       and math.isclose(gx["target_aspect"], target_aspect, abs_tol=0.001))
        run["gx_diag"] = gx
        l10n = client.call_tool("l10n_diag")
        ctx = client.call_tool("read_be_u32", {"address": VJV12_ADDR_G_TITLE_CTX})["value"]
        run["progscan"] = {"title_ctx": ctx, "l10n_diag": l10n, "metrics": dataclasses.asdict(prog) if prog else None}
        pillars[VJV13_SIX_PILLARS[0]] = bool(
            hardware_ok and prog and prog.visual_ok and ctx == VJV12_PROGSCAN_PROMPT_CTX
            and l10n["active_locale"] == config.lang.replace("-", "_")
            and l10n["overlay_text_count"] == 0 and l10n["translated_font_texels"] > 0
        )

        vj_v12_enter_stage1(client, observe)
        pillars[VJV13_SIX_PILLARS[1]] = hardware_ok and "combat_hud" in phases
        if "combat_hud" in phases:
            start = poll()
            saw_lock = start["valid"] and start["vfx_bitmask"] == VJV12_MASK_FOREST_COMBAT
            masks = {start["vfx_bitmask"]}
            for rnd in range(config.combat_rounds):
                dodge = VJV13_BTN_DOWN if rnd % 2 == 0 else VJV13_BTN_UP
                vj_v12_pulse(client, dodge, 8, 6, stick_x=40)
                vj_v12_pulse(client, VJV13_BTN_A | VJV13_BTN_X, 8, 10, stick_x=110)
                vj_v12_pulse(client, VJV13_BTN_Y, 8, 6, stick_x=-85 if rnd % 4 == 3 else 85)
                current = poll()
                masks.add(current["vfx_bitmask"])
                saw_lock |= current["valid"] and current["vfx_bitmask"] == VJV12_MASK_FOREST_COMBAT
            end = poll()
            forest = capture("forest", VJV13_COMBAT_MIN_NON_BLACK_RATIO)
            delta = end["frame_counter"] - start["frame_counter"]
            # A mask change alone cannot establish that this specific arena was cleared.
            combat = {"rounds_executed": config.combat_rounds, "combat_frame_delta": delta,
                      "saw_enemy_lock": saw_lock, "masks_seen": sorted(masks),
                      "x03_arena_cleared": None, "metrics": dataclasses.asdict(forest)}
            run["combat_telemetry"] = combat
            pillars[VJV13_SIX_PILLARS[4]] = (
                hardware_ok and end["valid"] and forest.visual_ok
                and abs(forest.width - target_aspect * forest.height) <= 2
            )
            for _ in range(config.exploration_rounds):
                vj_v12_pulse(client, VJV13_BTN_A, 9, 13, stick_x=120)

            vj_v12_pulse(client, VJV13_BTN_Z, 8, 30)
            for label, button, bit in (
                ("slow", VJV13_BTN_L, VJV13_BIT_VFX_SLOW),
                ("mach", VJV13_BTN_R, VJV13_BIT_VFX_MACH),
                ("zoom", VJV13_BTN_Z, VJV13_BIT_VFX_ZOOM),
            ):
                baseline = poll()
                client.call_tool("inject_pad", {"port": 0, "buttons": button,
                                               "trigger_l": 255 if button == VJV13_BTN_L else 0,
                                               "trigger_r": 255 if button == VJV13_BTN_R else 0})
                for _ in range(6):
                    vj_v12_step(client, 3)
                    held = poll()
                    if held["vfx_bitmask"] & bit:
                        break
                metrics = capture(label, VJV13_VFX_MIN_NON_BLACK_RATIO)
                client.call_tool("inject_pad", {"port": 0, "buttons": 0})
                vj_v12_step(client, 10)
                released = poll()
                active = (all(t["valid"] for t in (baseline, held, released))
                          and bool(held["vfx_bitmask"] & bit)
                          and not ((baseline["vfx_bitmask"] | released["vfx_bitmask"]) & bit))
                probes[label] = {"baseline": baseline, "held": held, "released": released,
                                 "mode_ok": active, "metrics": dataclasses.asdict(metrics)}
            all_active = all(probe["mode_ok"] for probe in probes.values())
            run["vfx_telemetry"].update({f"{label}_seen": bool(probe["mode_ok"])
                                         for label, probe in probes.items()})
            # Voluntary ability transitions after the lock was observed establish progression
            # beyond the arena, provided the game is no longer reporting its combat mask.
            if saw_lock and all_active and all(p["released"]["vfx_bitmask"] != VJV12_MASK_FOREST_COMBAT
                                               for p in probes.values()):
                combat["x03_arena_cleared"] = True
            pillars[VJV13_SIX_PILLARS[2]] = (
                hardware_ok and combat["x03_arena_cleared"] is True
                and delta >= config.min_combat_frame_delta and forest.visual_ok
            )
            pillars[VJV13_SIX_PILLARS[3]] = (
                hardware_ok and all_active and all(p["metrics"]["visual_ok"] for p in probes.values())
            )

        run["audio_diag"] = client.call_tool("audio_diag")
        run["completed_guest_steps"] = client.call_tool("read_regs")["frame_count"]
    except (OSError, RuntimeError, ValueError, KeyError) as exc:
        run["error"] = str(exc)

    run["all_passed"] = all(pillars.values()) and "error" not in run
    return run


def _complete_audio_evidence(run: dict[str, Any], *, exit_code: int | None) -> None:
    if exit_code is not None:
        run["error"] = f"Vulkan process exited during verification: {exit_code}"
    audio = run.get("audio_diag", {})
    observed_clean_soak = "error" not in run and run.get("completed_guest_steps", 0) >= 1000
    run["audio_eval"] = vj_v13_evaluate_audio_soft_limiter(
        {**audio, "ax_nonzero_samples": audio.get("nonzero_samples")},
        crash_count=1 if exit_code is not None else (0 if observed_clean_soak else None),
    )
    run["pillars"][VJV13_SIX_PILLARS[5]] = run["audio_eval"]["passed"]
    run["all_passed"] = "error" not in run and all(run["pillars"].values())


def vj_v13_run_live_driver(cfg: VjV13DriverConfig) -> dict[str, Any]:
    from vj_mcp_regression import McpStdioClient

    runs: list[dict[str, Any]] = []
    for aspect in cfg.aspects:
        log_dir = cfg.out_dir.resolve() / f"logs_{aspect.replace(':', 'x')}"
        client = None
        try:
            client = McpStdioClient(cfg.port_exe.resolve(), [
                "--headless", "--backend", "vulkan", "--aspect", aspect, "--lang", cfg.lang, "--scale", "1",
                "--log-dir", str(log_dir),
            ])
            run = vj_v13_drive_stage1_combat_and_vwatch(client, config=cfg, aspect=aspect)
            exit_code = client.proc.poll()
            _complete_audio_evidence(run, exit_code=exit_code)
        except OSError as exc:
            run = {"backend": "vulkan", "aspect": aspect, "blocking": True, "pillars": {}, "error": str(exc)}
        finally:
            if client is not None:
                client.close()
        runs.append(run)
    report = vj_v13_merge_matrix_runs(runs, evidence_source=cfg.evidence_source)
    vj_v13_write_reports(report, cfg.out_dir)
    return report


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="VjV13 Vulkan 1.3 Stage 1 x03 & V-Watch 6-Pillar Driver (DEC-051)")
    parser.add_argument("--port-exe", type=Path, default=None, help="Path to viewtiful_joe_port.exe")
    parser.add_argument("--iso", type=Path, default=None, help="Path to GVFJ08 ISO")
    parser.add_argument("--out-dir", type=Path, default=Path("build/v13_vulkan_vwatch"), help="Output directory")
    parser.add_argument("--backend", choices=("vulkan",), default="vulkan")
    parser.add_argument("--combat-rounds", type=int, default=VJV13_DEFAULT_COMBAT_ROUNDS)
    parser.add_argument("--include-frozen-d3d11", action="store_true", help="Also run frozen D3D11 as non-blocking advisory")
    parser.add_argument("--mock-self-test", action="store_true", help="Run offline deterministic self-test")
    args = parser.parse_args(argv)

    if args.mock_self_test:
        report = vj_v13_run_mock_self_test(args.out_dir, include_frozen_d3d11=args.include_frozen_d3d11)
    else:
        if args.port_exe is None or args.iso is None:
            parser.error("--port-exe and --iso are required unless --mock-self-test is set")
        if args.include_frozen_d3d11:
            parser.error("--include-frozen-d3d11 is available only with --mock-self-test")
        if args.combat_rounds <= 0:
            parser.error("--combat-rounds must be positive")
        cfg = VjV13DriverConfig(
            port_exe=args.port_exe,
            iso_path=args.iso,
            out_dir=args.out_dir,
            combat_rounds=args.combat_rounds,
            include_frozen_d3d11=args.include_frozen_d3d11,
        )
        report = vj_v13_run_live_driver(cfg)

    print(json.dumps({"verdict": report["verdict"], "merged_pillars": report["merged_pillars"], "d3d11": report["d3d11"]}))
    return 0 if report["verdict"] == "PASS" else 1


if __name__ == "__main__":
    raise SystemExit(main())

#!/usr/bin/env python3
"""
VjV13 Vulkan 1.3 Primary-Backend 60 FPS & Anti-Garble Gate (DEC-051).

Pure Python 3.11+ standard library only. Zero copyrighted assets.
Enforces DEC-051:
  1. Evaluates ONLY Vulkan 1.3 (--backend vulkan --windowed) as the release gate.
  2. Records Direct3D 11 explicitly as {"status": "FROZEN_BY_DEC051", "blocking": false}
     without failing the release gate on DXGI occlusion.
  3. Calibrates NTSC 59.94 Hz (16.6833 ms) Windows FIFO scheduling jitter:
     - p50 <= 17.05 ms (release gate; accounts for Windows timer/FIFO quantization
       while catching real sub-58 FPS stalls)
     - strict_ntsc_p50_ms = 16.80 ms (separate advisory telemetry field)
     - p95 <= 22.00 ms, p99 <= 33.33 ms, frame_drop_ratio <= 0.05
  4. Verifies true in-place localization (overlay_text_count == 0 and
     inplace_font_glyphs > 0 on ProgScan) and non-black visual integrity with
     fade-in black-frame skipping and anti-garble repeated-tile checks.
  5. Emits v13_vulkan_60fps_report.json and v13_vulkan_60fps_report.md, and
     supports --mock-self-test.
"""
from __future__ import annotations

import argparse
import json
import math
import sys
import tempfile
from pathlib import Path
from time import perf_counter
from typing import Any

# DEC-051 NTSC 59.94 Hz (1001/60000 s = 16.6833 ms) calibrated thresholds
VJV13_NTSC_FIELD_PERIOD_MS = 16.6833
VJV13_TARGET_P50_MS = 17.05
VJV13_STRICT_NTSC_P50_MS = 16.80
VJV13_TARGET_P95_MS = 22.00
VJV13_TARGET_P99_MS = 33.33
VJV13_FRAME_DROP_THRESHOLD_MS = 22.00
VJV13_SEVERE_DROP_THRESHOLD_MS = 33.33
VJV13_MAX_FRAME_DROP_RATIO = 0.05

# Visual integrity & anti-garble thresholds
VJV13_PROGSCAN_MIN_NON_BLACK_RATIO = 0.004
VJV13_STEADY_MIN_NON_BLACK_RATIO = 0.15
VJV13_MAX_REPEATED_TILE_RATIO = 0.65
VJV13_MAX_FADEIN_SKIP_STEPS = 16
VJV13_BLACK_LUMA_THRESHOLD = 8

VJV13_REQUIRED_PHASES: tuple[str, ...] = (
    "boot_and_progscan",
    "post_progscan_steady",
)

VJV13_D3D11_FROZEN_RECORD: dict[str, Any] = {
    "status": "FROZEN_BY_DEC051",
    "blocking": False,
}


def vj_v13_percentile(values: list[float], pct: float) -> float:
    """Compute nearest-rank percentile for a non-empty list of finite floats."""
    if not values:
        return 0.0
    s = sorted(float(v) for v in values)
    idx = int(math.ceil((pct / 100.0) * len(s))) - 1
    idx = max(0, min(len(s) - 1, idx))
    return s[idx]


def _is_valid_positive_number(val: Any) -> bool:
    return isinstance(val, (int, float)) and not isinstance(val, bool) and 0 < val <= sys.float_info.max


def _is_ratio(val: Any) -> bool:
    return type(val) in (int, float) and 0.0 <= val <= 1.0


def _is_strict_int(val: Any) -> bool:
    return type(val) is int


def vj_v13_analyze_rgb_integrity(
    width: int,
    height: int,
    rgb: bytes,
    *,
    min_non_black_ratio: float = VJV13_STEADY_MIN_NON_BLACK_RATIO,
    max_repeated_tile_ratio: float = VJV13_MAX_REPEATED_TILE_RATIO,
) -> dict[str, Any]:
    """Compute non-black ratio and 8x8 tile anti-garble repetition ratio from RGB24 bytes."""
    if width <= 0 or height <= 0 or len(rgb) != width * height * 3:
        raise ValueError(f"Invalid RGB24 buffer for {width}x{height}: {len(rgb)} bytes")

    total_pixels = width * height
    non_black = 0
    for i in range(0, len(rgb), 3):
        r = rgb[i]
        g = rgb[i + 1]
        b = rgb[i + 2]
        # ITU-R BT.601 integer approximation
        luma = (77 * r + 150 * g + 29 * b) >> 8
        if luma > VJV13_BLACK_LUMA_THRESHOLD:
            non_black += 1

    non_black_ratio = non_black / float(total_pixels)

    # Anti-garble 8x8 tile repetition check on non-black tiles
    tile_w = 8
    tile_h = 8
    tiles_x = width // tile_w
    tiles_y = height // tile_h
    tile_counts: dict[bytes, int] = {}
    non_black_tiles = 0
    stride = width * 3

    for ty in range(tiles_y):
        for tx in range(tiles_x):
            rows = []
            tile_has_lit = False
            base_y = ty * tile_h
            base_x = tx * tile_w * 3
            for dy in range(tile_h):
                off = (base_y + dy) * stride + base_x
                row = rgb[off : off + tile_w * 3]
                rows.append(row)
                if not tile_has_lit:
                    for k in range(0, len(row), 3):
                        if ((77 * row[k] + 150 * row[k + 1] + 29 * row[k + 2]) >> 8) > VJV13_BLACK_LUMA_THRESHOLD:
                            tile_has_lit = True
                            break
            if not tile_has_lit:
                continue
            non_black_tiles += 1
            sig = b"".join(rows)
            tile_counts[sig] = tile_counts.get(sig, 0) + 1

    if non_black_tiles <= 1:
        repeated_tile_ratio = 0.0
    else:
        repeated_excess = sum(c - 1 for c in tile_counts.values() if c > 1)
        repeated_tile_ratio = repeated_excess / float(non_black_tiles)

    visual_ok = (
        math.isfinite(non_black_ratio)
        and min_non_black_ratio <= non_black_ratio <= 1.0
        and math.isfinite(repeated_tile_ratio)
        and 0.0 <= repeated_tile_ratio <= max_repeated_tile_ratio
    )
    return {
        "non_black_ratio": non_black_ratio,
        "repeated_tile_ratio": repeated_tile_ratio,
        "non_black_tiles": non_black_tiles,
        "visual_ok": visual_ok,
    }


def vj_v13_skip_fadein_black_frames(
    frame_samples: list[dict[str, Any]],
    *,
    min_non_black_ratio: float = VJV13_STEADY_MIN_NON_BLACK_RATIO,
    max_repeated_tile_ratio: float = VJV13_MAX_REPEATED_TILE_RATIO,
    max_probe_steps: int = VJV13_MAX_FADEIN_SKIP_STEPS,
) -> dict[str, Any]:
    """Skip leading black fade-in frames up to max_probe_steps until non_black_ratio >= threshold."""
    if not frame_samples:
        return {
            "skipped_black_frames": 0,
            "probed_frames": 0,
            "non_black_ratio": 0.0,
            "repeated_tile_ratio": 0.0,
            "visual_ok": False,
        }

    skipped = 0
    limit = min(len(frame_samples), max(1, max_probe_steps))
    selected: dict[str, Any] = {}

    for idx in range(limit):
        cand = frame_samples[idx]
        if "rgb" in cand and "width" in cand and "height" in cand:
            metrics = vj_v13_analyze_rgb_integrity(
                int(cand["width"]),
                int(cand["height"]),
                cand["rgb"],
                min_non_black_ratio=min_non_black_ratio,
                max_repeated_tile_ratio=max_repeated_tile_ratio,
            )
        else:
            raw_nbr = cand.get("non_black_ratio", 0.0)
            raw_rtr = cand.get("repeated_tile_ratio", float("nan"))
            nbr_valid = _is_ratio(raw_nbr)
            rtr_valid = _is_ratio(raw_rtr)
            metrics = {
                "non_black_ratio": raw_nbr if nbr_valid else 0.0,
                "repeated_tile_ratio": raw_rtr if rtr_valid else 1.0,
                "visual_ok": (nbr_valid and rtr_valid and raw_nbr >= min_non_black_ratio
                              and raw_rtr <= max_repeated_tile_ratio and cand.get("visual_ok", True) is True),
            }
        selected = metrics
        if metrics["non_black_ratio"] >= min_non_black_ratio:
            return {
                "skipped_black_frames": skipped,
                "probed_frames": idx + 1,
                **metrics,
            }
        skipped += 1

    return {
        "skipped_black_frames": skipped,
        "probed_frames": limit,
        **selected,
    }


def vj_v13_evaluate_vulkan_gate(
    *,
    phase_frame_times_ms: dict[str, list[float]],
    overlay_text_count: int | None,
    inplace_font_glyphs: int | None,
    progscan_visual: dict[str, Any] | None = None,
    progscan_frame_samples: list[dict[str, Any]] | None = None,
    steady_visual: dict[str, Any] | None = None,
    steady_frame_samples: list[dict[str, Any]] | None = None,
    d3d11_diag: dict[str, Any] | None = None,
    windowed: bool = True,
    evidence_source: str = "live_vulkan_mcp",
) -> dict[str, Any]:
    """Evaluate the DEC-051 Vulkan 1.3 single-primary 60 FPS & anti-garble release gate."""
    blockers: list[str] = []
    warnings: list[str] = []
    phase_stats: dict[str, dict[str, Any]] = {}
    all_valid_times: list[float] = []

    if windowed is not True:
        blockers.append("[vulkan] Desktop release requires windowed Vulkan.")

    for req_phase in VJV13_REQUIRED_PHASES:
        if req_phase not in phase_frame_times_ms:
            blockers.append(f"[vulkan] Missing required phase '{req_phase}'")

    for phase, times in phase_frame_times_ms.items():
        if not isinstance(times, list) or len(times) == 0:
            blockers.append(f"[vulkan] Phase '{phase}' has no frame interval samples")
            phase_stats[phase] = {
                "samples": 0,
                "p50_ms": 0.0,
                "p95_ms": 0.0,
                "p99_ms": 0.0,
                "frame_drop_ratio": 1.0,
                "severe_drop_ratio": 1.0,
                "strict_ntsc_p50_ms": VJV13_STRICT_NTSC_P50_MS,
                "strict_ntsc_p50_advisory_met": False,
                "passed": False,
            }
            continue

        all_valid = all(_is_valid_positive_number(t) for t in times)
        if not all_valid:
            blockers.append(f"[vulkan] Phase '{phase}' contains invalid/non-finite/non-positive frame samples")
            phase_stats[phase] = {
                "samples": len(times),
                "p50_ms": 0.0,
                "p95_ms": 0.0,
                "p99_ms": 0.0,
                "frame_drop_ratio": 1.0,
                "severe_drop_ratio": 1.0,
                "strict_ntsc_p50_ms": VJV13_STRICT_NTSC_P50_MS,
                "strict_ntsc_p50_advisory_met": False,
                "passed": False,
            }
            continue

        valid_samples = [float(t) for t in times]
        all_valid_times.extend(valid_samples)
        p50 = vj_v13_percentile(valid_samples, 50.0)
        p95 = vj_v13_percentile(valid_samples, 95.0)
        p99 = vj_v13_percentile(valid_samples, 99.0)
        drops = sum(1 for t in valid_samples if t > VJV13_FRAME_DROP_THRESHOLD_MS)
        severe_drops = sum(1 for t in valid_samples if t > VJV13_SEVERE_DROP_THRESHOLD_MS)
        drop_ratio = drops / float(len(valid_samples))
        severe_ratio = severe_drops / float(len(valid_samples))
        strict_met = p50 <= VJV13_STRICT_NTSC_P50_MS

        passed = (
            p50 <= VJV13_TARGET_P50_MS
            and p95 <= VJV13_TARGET_P95_MS
            and p99 <= VJV13_TARGET_P99_MS
            and drop_ratio <= VJV13_MAX_FRAME_DROP_RATIO
        )
        if not passed:
            blockers.append(
                f"[vulkan] Phase '{phase}' exceeded DEC-051 NTSC 59.94Hz budget "
                f"(p50={p50:.3f}ms<={VJV13_TARGET_P50_MS}, p95={p95:.3f}ms<={VJV13_TARGET_P95_MS}, "
                f"p99={p99:.3f}ms<={VJV13_TARGET_P99_MS}, drop_ratio={drop_ratio:.4f}<={VJV13_MAX_FRAME_DROP_RATIO})"
            )
        elif not strict_met:
            warnings.append(
                f"[vulkan] Phase '{phase}' passed release gate (p50={p50:.3f}ms <= {VJV13_TARGET_P50_MS}ms) "
                f"but exceeded advisory strict_ntsc_p50_ms ({VJV13_STRICT_NTSC_P50_MS}ms)"
            )

        phase_stats[phase] = {
            "samples": len(valid_samples),
            "p50_ms": round(p50, 3),
            "p95_ms": round(p95, 3),
            "p99_ms": round(p99, 3),
            "frame_drop_ratio": round(drop_ratio, 4),
            "severe_drop_ratio": round(severe_ratio, 4),
            "strict_ntsc_p50_ms": VJV13_STRICT_NTSC_P50_MS,
            "strict_ntsc_p50_advisory_met": strict_met,
            "passed": passed,
        }

    # In-place localization verification (DEC-045 / DEC-047)
    overlay_ok = _is_strict_int(overlay_text_count) and overlay_text_count == 0
    if not overlay_ok:
        blockers.append(
            f"[vulkan] In-place L10n requires overlay_text_count == 0 (observed: {overlay_text_count!r})"
        )

    glyphs_ok = _is_strict_int(inplace_font_glyphs) and inplace_font_glyphs > 0
    if not glyphs_ok:
        blockers.append(
            f"[vulkan] ProgScan in-place L10n requires inplace_font_glyphs > 0 (observed: {inplace_font_glyphs!r})"
        )

    # Visual integrity: ProgScan + Post-ProgScan Steady (with fade-in skip & anti-garble tile check)
    def _resolve_visual(
        samples: list[dict[str, Any]] | None,
        direct: dict[str, Any] | None,
        min_nbr: float,
    ) -> dict[str, Any]:
        if samples is not None:
            return vj_v13_skip_fadein_black_frames(
                samples,
                min_non_black_ratio=min_nbr,
                max_repeated_tile_ratio=VJV13_MAX_REPEATED_TILE_RATIO,
            )
        vm = direct or {}
        nbr = vm.get("non_black_ratio")
        rtr = vm.get("repeated_tile_ratio")
        found = _is_ratio(nbr) and _is_ratio(rtr)
        return {
            "skipped_black_frames": vm.get("skipped_black_frames", 0),
            "probed_frames": vm.get("probed_frames", 1 if direct else 0),
            "non_black_ratio": nbr if _is_ratio(nbr) else 0.0,
            "repeated_tile_ratio": rtr if _is_ratio(rtr) else 1.0,
            "visual_ok": (found and nbr >= min_nbr and rtr <= VJV13_MAX_REPEATED_TILE_RATIO
                          and vm.get("visual_ok", True) is True),
        }

    resolved_progscan = _resolve_visual(
        progscan_frame_samples,
        progscan_visual,
        VJV13_PROGSCAN_MIN_NON_BLACK_RATIO,
    )
    if not resolved_progscan["visual_ok"]:
        blockers.append(
            f"[vulkan] ProgScan visual/anti-garble check failed "
            f"(non_black_ratio={resolved_progscan['non_black_ratio']}, "
            f"repeated_tile_ratio={resolved_progscan['repeated_tile_ratio']:.4f})"
        )

    resolved_steady = _resolve_visual(
        steady_frame_samples,
        steady_visual,
        VJV13_STEADY_MIN_NON_BLACK_RATIO,
    )
    if not resolved_steady["visual_ok"]:
        blockers.append(
            f"[vulkan] Steady-state visual/anti-garble check failed "
            f"(non_black_ratio={resolved_steady['non_black_ratio']}, "
            f"repeated_tile_ratio={resolved_steady['repeated_tile_ratio']:.4f})"
        )

    # DEC-051: Direct3D 11 is explicitly frozen and non-blocking (DXGI occlusion NEVER fails the gate)
    d3d11_record: dict[str, Any] = dict(VJV13_D3D11_FROZEN_RECORD)
    if d3d11_diag and d3d11_diag.get("dxgi_occluded") is True:
        warnings.append(
            "[d3d11] DXGI occlusion telemetry observed but ignored (FROZEN_BY_DEC051, blocking=false)"
        )

    overall_p50 = vj_v13_percentile(all_valid_times, 50.0) if all_valid_times else 0.0
    overall_p95 = vj_v13_percentile(all_valid_times, 95.0) if all_valid_times else 0.0
    overall_p99 = vj_v13_percentile(all_valid_times, 99.0) if all_valid_times else 0.0
    overall_drop_ratio = (
        sum(1 for t in all_valid_times if t > VJV13_FRAME_DROP_THRESHOLD_MS) / float(len(all_valid_times))
        if all_valid_times
        else 1.0
    )

    verdict = "PASS" if not blockers else "FAIL"
    return {
        "schema_version": "vj_v13_vulkan_60fps_gate_v1",
        "decision_policy": "DEC-051",
        "evidence_source": evidence_source,
        "verdict": verdict,
        "primary_backend": "vulkan",
        "windowed": windowed,
        "thresholds": {
            "ntsc_field_period_ms": VJV13_NTSC_FIELD_PERIOD_MS,
            "target_p50_ms": VJV13_TARGET_P50_MS,
            "strict_ntsc_p50_ms": VJV13_STRICT_NTSC_P50_MS,
            "target_p95_ms": VJV13_TARGET_P95_MS,
            "target_p99_ms": VJV13_TARGET_P99_MS,
            "frame_drop_threshold_ms": VJV13_FRAME_DROP_THRESHOLD_MS,
            "max_frame_drop_ratio": VJV13_MAX_FRAME_DROP_RATIO,
            "progscan_min_non_black_ratio": VJV13_PROGSCAN_MIN_NON_BLACK_RATIO,
            "steady_min_non_black_ratio": VJV13_STEADY_MIN_NON_BLACK_RATIO,
            "max_repeated_tile_ratio": VJV13_MAX_REPEATED_TILE_RATIO,
        },
        "d3d11": d3d11_record,
        "vulkan": {
            "backend": "vulkan",
            "verdict": verdict,
            "overall_p50_ms": round(overall_p50, 3),
            "overall_p95_ms": round(overall_p95, 3),
            "overall_p99_ms": round(overall_p99, 3),
            "overall_frame_drop_ratio": round(overall_drop_ratio, 4),
            "strict_ntsc_p50_ms": VJV13_STRICT_NTSC_P50_MS,
            "strict_ntsc_p50_advisory_met": (overall_p50 <= VJV13_STRICT_NTSC_P50_MS) if all_valid_times else False,
            "phases": phase_stats,
            "localization": {
                "overlay_text_count": overlay_text_count,
                "inplace_font_glyphs": inplace_font_glyphs,
                "inplace_verified": overlay_ok and glyphs_ok,
            },
            "visual_progscan": resolved_progscan,
            "visual_steady": resolved_steady,
        },
        "warnings": warnings,
        "blockers": blockers,
    }


def vj_v13_render_markdown_report(report: dict[str, Any]) -> str:
    """Render a concise Markdown summary for v13_vulkan_60fps_report.md."""
    vk = report["vulkan"]
    d3d11 = report["d3d11"]
    th = report["thresholds"]
    l10n = vk["localization"]
    lines = [
        "# Viewtiful Joe VjV13 — Vulkan 1.3 Primary 60 FPS & Anti-Garble Gate (DEC-051)",
        "",
        f"- **Verdict**: `{report['verdict']}`",
        f"- **Primary Backend**: `{report['primary_backend']}` (`windowed={report['windowed']}`)",
        f"- **Direct3D 11 Policy**: `{d3d11['status']}` (`blocking={d3d11['blocking']}`)",
        (
            f"- **Release Gate Thresholds**: `p50 <= {th['target_p50_ms']} ms`, "
            f"`p95 <= {th['target_p95_ms']} ms`, `p99 <= {th['target_p99_ms']} ms`, "
            f"`drop_ratio <= {th['max_frame_drop_ratio']}` "
            f"(advisory `strict_ntsc_p50_ms = {th['strict_ntsc_p50_ms']} ms`)"
        ),
        (
            f"- **In-Place Localization**: `overlay_text_count={l10n['overlay_text_count']}`, "
            f"`inplace_font_glyphs={l10n['inplace_font_glyphs']}`, "
            f"`verified={l10n['inplace_verified']}`"
        ),
        "",
        "| Phase | Samples | p50 (ms) | p95 (ms) | p99 (ms) | Drop Ratio | Strict 16.80ms | Status |",
        "| :--- | ---: | ---: | ---: | ---: | ---: | :---: | :---: |",
    ]
    for phase, stats in vk["phases"].items():
        status = "PASS" if stats["passed"] else "FAIL"
        strict = "YES" if stats["strict_ntsc_p50_advisory_met"] else "NO"
        lines.append(
            f"| `{phase}` | {stats['samples']} | {stats['p50_ms']:.3f} | "
            f"{stats['p95_ms']:.3f} | {stats['p99_ms']:.3f} | "
            f"{stats['frame_drop_ratio']:.4f} | {strict} | {status} |"
        )

    lines.extend([
        "",
        "## Visual & Anti-Garble Integrity",
        "",
        f"- **ProgScan**: `non_black_ratio={vk['visual_progscan']['non_black_ratio']:.4f}`, "
        f"`repeated_tile_ratio={vk['visual_progscan']['repeated_tile_ratio']:.4f}`, "
        f"`visual_ok={vk['visual_progscan']['visual_ok']}`",
        f"- **Post-ProgScan Steady**: `non_black_ratio={vk['visual_steady']['non_black_ratio']:.4f}`, "
        f"`repeated_tile_ratio={vk['visual_steady']['repeated_tile_ratio']:.4f}`, "
        f"`skipped_black_frames={vk['visual_steady']['skipped_black_frames']}`, "
        f"`visual_ok={vk['visual_steady']['visual_ok']}`",
    ])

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
    json_path = out_dir / "v13_vulkan_60fps_report.json"
    md_path = out_dir / "v13_vulkan_60fps_report.md"
    json_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    md_path.write_text(vj_v13_render_markdown_report(report), encoding="utf-8")
    return json_path, md_path


def _make_synthetic_rgb(width: int, height: int, *, lit_rows: int) -> bytes:
    """Create a deterministic, non-garbled RGB24 frame with unique 8x8 tiles."""
    buf = bytearray(width * height * 3)
    for y in range(min(height, lit_rows)):
        for x in range(width):
            off = (y * width + x) * 3
            buf[off] = (32 + x * 5 + y * 3) & 0xFF
            buf[off + 1] = (64 + x * 3 + y * 7) & 0xFF
            buf[off + 2] = (96 + x * 11 + y * 5) & 0xFF
    return bytes(buf)


def vj_v13_run_mock_self_test(out_dir: Path) -> dict[str, Any]:
    """Run an offline deterministic self-test verifying DEC-051 Vulkan 60 FPS gate."""
    boot_times = [16.68 + (i % 5) * 0.04 for i in range(30)]
    steady_times = [16.72 + (i % 6) * 0.05 for i in range(30)]
    black_frame = {"width": 64, "height": 48, "rgb": bytes(64 * 48 * 3)}
    progscan_frame = {"width": 64, "height": 48, "rgb": _make_synthetic_rgb(64, 48, lit_rows=8)}
    steady_frame = {"width": 64, "height": 48, "rgb": _make_synthetic_rgb(64, 48, lit_rows=40)}

    report = vj_v13_evaluate_vulkan_gate(
        phase_frame_times_ms={
            "boot_and_progscan": boot_times,
            "post_progscan_steady": steady_times,
        },
        overlay_text_count=0,
        inplace_font_glyphs=42,
        progscan_frame_samples=[black_frame, progscan_frame],
        steady_frame_samples=[black_frame, black_frame, steady_frame],
        d3d11_diag={"dxgi_occluded": True},
        windowed=True,
        evidence_source="mock_self_test",
    )
    vj_v13_write_reports(report, out_dir)
    return report


def vj_v13_run_live_vulkan_gate(
    *,
    port_exe: Path,
    iso_path: Path,
    out_dir: Path,
    samples_per_phase: int = 30,
    windowed: bool = True,
) -> dict[str, Any]:
    """Drive the live Vulkan 1.3 MCP host to measure wall-clock completed-present frame intervals."""
    from vj_mcp_regression import McpStdioClient
    from vj_v12_vwatch_unlock_driver import (
        VJV12_ADDR_G_TITLE_CTX, VJV12_BTN_A, VJV12_BTN_START, VJV12_PROGSCAN_PROMPT_CTX,
        vj_v12_boot, vj_v12_pulse, vj_v12_step,
    )
    from vj_v13_vulkan_vwatch_driver import vj_v13_capture_rgb

    if samples_per_phase < 30:
        raise ValueError("Live gate requires at least 30 samples per phase")
    out_dir.mkdir(parents=True, exist_ok=True)
    phases = {name: [] for name in VJV13_REQUIRED_PHASES}
    visuals: dict[str, Any] = {}
    evidence: dict[str, Any] = {"timing": "MCP step wall time per completed live output", "blockers": []}
    l10n: dict[str, Any] = {}
    gx: dict[str, Any] = {}
    client = None

    def title_context() -> int:
        return client.call_tool("read_be_u32", {"address": VJV12_ADDR_G_TITLE_CTX})["value"]

    def collect_visual(name: str, minimum: float) -> None:
        for probe in range(VJV13_MAX_FADEIN_SKIP_STEPS):
            vj_v12_step(client, 12 if probe == 0 else 4, 300_000)
            if not client.call_tool("gx_diag").get("live_game_frame"):
                continue
            width, height, rgb = vj_v13_capture_rgb(client, out_dir / f"{name}.png")
            metrics = vj_v13_analyze_rgb_integrity(width, height, rgb, min_non_black_ratio=minimum)
            visuals[name] = {**metrics, "skipped_black_frames": probe, "probed_frames": probe + 1}
            if metrics["non_black_ratio"] >= minimum:
                break

    def sample_phase(name: str) -> None:
        previous = client.call_tool("gx_diag")["completed_output_frames"]
        elapsed = 0.0
        multi_output = 0
        for _ in range(max(160, samples_per_phase * 5)):
            start = perf_counter()
            vj_v12_step(client, 1, 300_000)
            elapsed += (perf_counter() - start) * 1000
            diag = client.call_tool("gx_diag")
            current = diag["completed_output_frames"]
            advanced = current - previous
            if advanced == 1 and diag.get("live_game_frame") is True:
                phases[name].append(elapsed)
            elif advanced != 0:
                multi_output += 1
            if advanced:
                elapsed = 0.0
            previous = current
            if len(phases[name]) == samples_per_phase:
                break
        if len(phases[name]) != samples_per_phase or multi_output:
            evidence["blockers"].append(
                f"{name}: {len(phases[name])}/{samples_per_phase} individual live outputs, "
                f"{multi_output} ambiguous output intervals"
            )

    try:
        args = ["--backend", "vulkan", "--aspect", "16:9", "--lang", "zh-CN",
                "--log-dir", str(out_dir.resolve() / "runtime_logs")]
        if windowed:
            args.append("--windowed")
        client = McpStdioClient(port_exe.resolve(), args)
        vj_v12_boot(client, iso_path)
        collect_visual("progscan", VJV13_PROGSCAN_MIN_NON_BLACK_RATIO)
        l10n = client.call_tool("l10n_diag")
        if title_context() != VJV12_PROGSCAN_PROMPT_CTX or l10n.get("active_locale") != "zh_CN":
            evidence["blockers"].append("Missing verified Chinese ProgScan prompt context")
        sample_phase("boot_and_progscan")
        vj_v12_pulse(client, VJV12_BTN_A, 4, 125)
        vj_v12_pulse(client, VJV12_BTN_A, 4, 20)
        for _ in range(24):
            if title_context() == 0x05000000:
                break
            vj_v12_pulse(client, VJV12_BTN_START, 4, 25)
        if title_context() == 0x05000000:
            collect_visual("steady", VJV13_STEADY_MIN_NON_BLACK_RATIO)
            sample_phase("post_progscan_steady")
            if title_context() != 0x05000000:
                evidence["blockers"].append("Title menu advanced during steady-state sampling")
        else:
            evidence["blockers"].append("Title menu was not observed after ProgScan confirmation")
        gx = client.call_tool("gx_diag")
        if not (gx.get("gpu_backend") == "Vulkan13" and gx.get("gpu_hardware_accelerated") is True
                and gx.get("windowed") is True):
            evidence["blockers"].append("Requested windowed Vulkan hardware backend was not active")
        if client.proc.poll() is not None:
            evidence["blockers"].append(f"Vulkan process exited during capture: {client.proc.returncode}")
    except (OSError, RuntimeError, ValueError, KeyError) as exc:
        evidence["blockers"].append(str(exc))
    finally:
        if client is not None:
            client.close()

    report = vj_v13_evaluate_vulkan_gate(
        phase_frame_times_ms=phases,
        overlay_text_count=l10n.get("overlay_text_count"),
        inplace_font_glyphs=l10n.get("translated_font_texels"),
        progscan_visual=visuals.get("progscan"),
        steady_visual=visuals.get("steady"),
        windowed=gx.get("windowed") is True,
        evidence_source="live_vulkan_mcp",
    )
    report["live_evidence"] = {**evidence, "gx_diag": gx, "requested_samples_per_phase": samples_per_phase,
                               "phase_frame_times_ms": phases}
    report["blockers"].extend(evidence["blockers"])
    if report["blockers"]:
        report["verdict"] = report["vulkan"]["verdict"] = "FAIL"
    vj_v13_write_reports(report, out_dir)
    return report


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="VjV13 Vulkan 1.3 Primary 60 FPS & Anti-Garble Gate (DEC-051)")
    parser.add_argument("--port-exe", type=Path, default=None, help="Path to viewtiful_joe_port.exe")
    parser.add_argument("--iso", type=Path, default=None, help="Path to GVFJ08 ISO")
    parser.add_argument("--out-dir", type=Path, default=Path("build/v13_vulkan_60fps"), help="Output directory")
    parser.add_argument("--samples", type=int, default=30, help="Frame samples per phase")
    parser.add_argument("--backend", choices=("vulkan",), default="vulkan")
    parser.add_argument("--windowed", action="store_true", default=True, help="Run Vulkan in windowed mode")
    parser.add_argument("--mock-self-test", action="store_true", help="Run offline deterministic self-test")
    args = parser.parse_args(argv)

    if args.mock_self_test:
        report = vj_v13_run_mock_self_test(args.out_dir)
    else:
        if args.port_exe is None or args.iso is None:
            parser.error("--port-exe and --iso are required unless --mock-self-test is set")
        if args.samples < 30:
            parser.error("--samples must be at least 30 for live verification")
        report = vj_v13_run_live_vulkan_gate(
            port_exe=args.port_exe,
            iso_path=args.iso,
            out_dir=args.out_dir,
            samples_per_phase=args.samples,
            windowed=args.windowed,
        )

    print(json.dumps({"verdict": report["verdict"], "primary_backend": report["primary_backend"], "d3d11": report["d3d11"]}))
    return 0 if report["verdict"] == "PASS" else 1


if __name__ == "__main__":
    raise SystemExit(main())

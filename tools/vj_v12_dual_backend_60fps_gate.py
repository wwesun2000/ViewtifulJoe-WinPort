#!/usr/bin/env python3
"""
VjV12 NTSC 59.94Hz Calibrated Dual-Backend 60 FPS & Occlusion Gate.

Pure Python 3.11+ standard library only.
Fixes two calibration issues observed in VjV11:
  1. NTSC 59.94 Hz pacing calibration (GameCube NTSC field period = 16.6833 ms):
     VJV12_TARGET_P50_MS = 16.80, VJV12_TARGET_P95_MS = 22.00, VJV12_TARGET_P99_MS = 33.33.
  2. Fade-in black-frame skipping (bounded probe until non_black_ratio >= 0.15)
     and explicit D3D11 DXGI occlusion awareness (OCCLUDED_WARNING).
  3. Evaluates both vulkan and d3d11 in one run, enforces overlay_text_count == 0,
     computes cross-backend frame-time parity delta, and emits
     v12_dual_60fps_report.json + v12_dual_60fps_report.md.
"""
from __future__ import annotations

import argparse
import json
import math
from time import perf_counter
import tempfile
from pathlib import Path
from typing import Any

from vj_mcp_regression import McpStdioClient
from vj_v12_vwatch_unlock_driver import (
    VJV12_BTN_A,
    VJV12_PROGSCAN_MIN_NON_BLACK_RATIO,
    _capture_and_grade,
    vj_v12_analyze_rgb_metrics,
    vj_v12_boot,
    vj_v12_pulse,
    vj_v12_step,
)

VJV12_NTSC_FIELD_PERIOD_MS = 16.6833
VJV12_TARGET_P50_MS = 16.80
VJV12_TARGET_P95_MS = 22.00
VJV12_TARGET_P99_MS = 33.33
VJV12_MIN_NON_BLACK_RATIO = 0.15
VJV12_MAX_REPEATED_TILE_RATIO = 0.65
VJV12_MAX_FADEIN_SKIP_STEPS = 16
VJV12_MAX_BACKEND_PARITY_DELTA_MS = 2.50


def vj_v12_percentile(values: list[float], pct: float) -> float:
    if not values:
        return 0.0
    s = sorted(float(v) for v in values)
    idx = int(math.ceil((pct / 100.0) * len(s))) - 1
    idx = max(0, min(len(s) - 1, idx))
    return s[idx]


def vj_v12_analyze_rgb_integrity(width: int, height: int, rgb: bytes) -> dict[str, Any]:
    metrics = vj_v12_analyze_rgb_metrics(width, height, rgb, aspect="4:3")
    return {"non_black_ratio": metrics.non_black_ratio, "repeated_tile_ratio": metrics.repeated_tile_ratio,
            "visual_ok": metrics.visual_ok}


def vj_v12_skip_fadein_black_frames(
    frame_samples: list[dict[str, Any]],
    *,
    min_non_black_ratio: float = VJV12_MIN_NON_BLACK_RATIO,
    max_probe_steps: int = VJV12_MAX_FADEIN_SKIP_STEPS,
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
            metrics = vj_v12_analyze_rgb_integrity(int(cand["width"]), int(cand["height"]), cand["rgb"])
        else:
            nbr = float(cand.get("non_black_ratio", 0.0))
            rtr = float(cand.get("repeated_tile_ratio", 0.0))
            metrics = {
                "non_black_ratio": round(nbr, 4),
                "repeated_tile_ratio": round(rtr, 4),
                "visual_ok": (nbr >= min_non_black_ratio) and (rtr <= VJV12_MAX_REPEATED_TILE_RATIO),
            }
        metrics["visual_ok"] = (
            math.isfinite(metrics["non_black_ratio"])
            and min_non_black_ratio <= metrics["non_black_ratio"] <= 1
            and 0 <= metrics["repeated_tile_ratio"] <= VJV12_MAX_REPEATED_TILE_RATIO
        )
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


def vj_v12_evaluate_single_backend(
    *,
    backend: str,
    phase_frame_times_ms: dict[str, list[float]],
    overlay_text_count: int | None,
    visual_metrics: dict[str, Any] | None = None,
    frame_samples: list[dict[str, Any]] | None = None,
    d3d11_diag: dict[str, Any] | None = None,
    windowed: bool = True,
    min_non_black_ratio: float = VJV12_MIN_NON_BLACK_RATIO,
) -> dict[str, Any]:
    phase_stats: dict[str, dict[str, Any]] = {}
    blockers: list[str] = []
    warnings: list[str] = []
    all_times: list[float] = []

    for phase, times in phase_frame_times_ms.items():
        valid_times = all(isinstance(t, (int, float)) and not isinstance(t, bool)
                          and math.isfinite(t) and t > 0 for t in times)
        valid_samples = times if valid_times else []
        all_times.extend(valid_samples)
        p50 = vj_v12_percentile(valid_samples, 50.0)
        p95 = vj_v12_percentile(valid_samples, 95.0)
        p99 = vj_v12_percentile(valid_samples, 99.0)
        ok = (
            len(valid_samples) > 0
            and (p50 <= VJV12_TARGET_P50_MS)
            and (p95 <= VJV12_TARGET_P95_MS)
            and (p99 <= VJV12_TARGET_P99_MS)
        )
        if not ok:
            blockers.append(
                f"[{backend}] Phase '{phase}' exceeded NTSC 59.94Hz budget "
                f"(p50={p50:.3f}ms, p95={p95:.3f}ms, p99={p99:.3f}ms)"
            )
        phase_stats[phase] = {"samples": len(times), "p50_ms": round(p50, 3), "p95_ms": round(p95, 3), "p99_ms": round(p99, 3), "passed": ok}

    overlay_ok = type(overlay_text_count) is int and overlay_text_count == 0
    if not overlay_ok:
        blockers.append(f"[{backend}] Non-zero overlay_text_count ({overlay_text_count}); in-place L10n requires 0")

    dxgi_occluded = (d3d11_diag or {}).get("dxgi_occluded")
    occlusion_status = "NOT_APPLICABLE"
    if backend == "d3d11" and windowed:
        if dxgi_occluded is True:
            occlusion_status = "OCCLUDED_WARNING"
            warnings.append(f"[{backend}] DXGI swapchain reported occlusion")
            blockers.append(f"[{backend}] Windowed presentation is unconfirmed while DXGI reports occlusion")
        elif dxgi_occluded is False:
            occlusion_status = "ACTIVE"
        else:
            occlusion_status = "UNOBSERVED"
            blockers.append(f"[{backend}] Missing DXGI Present evidence")

    if frame_samples is not None:
        resolved_visual = vj_v12_skip_fadein_black_frames(frame_samples, min_non_black_ratio=min_non_black_ratio)
    else:
        vm = visual_metrics or {"non_black_ratio": 0.0, "repeated_tile_ratio": 0.0, "visual_ok": False}
        nbr = float(vm.get("non_black_ratio", 0.0))
        rtr = float(vm.get("repeated_tile_ratio", 0.0))
        vis_ok = (min_non_black_ratio <= nbr <= 1
                  and 0 <= rtr <= VJV12_MAX_REPEATED_TILE_RATIO and vm.get("visual_ok", True) is True)
        resolved_visual = {
            "skipped_black_frames": int(vm.get("skipped_black_frames", 0)),
            "probed_frames": int(vm.get("probed_frames", 1)),
            "non_black_ratio": round(nbr, 4),
            "repeated_tile_ratio": round(rtr, 4),
            "visual_ok": vis_ok,
        }

    visual_ok = bool(resolved_visual["visual_ok"])
    if not visual_ok:
        blockers.append(f"[{backend}] Visual integrity failed: {resolved_visual}")

    overall_p50 = vj_v12_percentile(all_times, 50.0)
    overall_p95 = vj_v12_percentile(all_times, 95.0)
    overall_p99 = vj_v12_percentile(all_times, 99.0)
    if not all_times:
        blockers.append(f"[{backend}] No valid timing samples")
    passed = not blockers
    return {
        "backend": backend,
        "windowed": windowed,
        "passed": passed,
        "occlusion_status": occlusion_status,
        "dxgi_occluded": dxgi_occluded,
        "overlay_text_count": overlay_text_count,
        "overlay_in_place_ok": overlay_ok,
        "overall_p50_ms": overall_p50,
        "overall_p95_ms": overall_p95,
        "overall_p99_ms": overall_p99,
        "visual_metrics": resolved_visual,
        "phases": phase_stats,
        "warnings": warnings,
        "blockers": blockers,
    }


def vj_v12_evaluate_dual_backend_gate(
    *,
    vulkan_input: dict[str, Any],
    d3d11_input: dict[str, Any],
    windowed: bool = True,
) -> dict[str, Any]:
    vk = vj_v12_evaluate_single_backend(
        backend="vulkan",
        phase_frame_times_ms=vulkan_input.get("phase_frame_times_ms", {}),
        overlay_text_count=vulkan_input.get("overlay_text_count"),
        visual_metrics=vulkan_input.get("visual_metrics"),
        frame_samples=vulkan_input.get("frame_samples"),
        d3d11_diag=vulkan_input.get("d3d11_diag"),
        windowed=windowed,
        min_non_black_ratio=VJV12_PROGSCAN_MIN_NON_BLACK_RATIO if "live_evidence" in vulkan_input else VJV12_MIN_NON_BLACK_RATIO,
    )
    d3 = vj_v12_evaluate_single_backend(
        backend="d3d11",
        phase_frame_times_ms=d3d11_input.get("phase_frame_times_ms", {}),
        overlay_text_count=d3d11_input.get("overlay_text_count"),
        visual_metrics=d3d11_input.get("visual_metrics"),
        frame_samples=d3d11_input.get("frame_samples"),
        d3d11_diag=d3d11_input.get("d3d11_diag"),
        windowed=windowed,
        min_non_black_ratio=VJV12_PROGSCAN_MIN_NON_BLACK_RATIO if "live_evidence" in d3d11_input else VJV12_MIN_NON_BLACK_RATIO,
    )

    p50_delta = round(abs(vk["overall_p50_ms"] - d3["overall_p50_ms"]), 3)
    p95_delta = round(abs(vk["overall_p95_ms"] - d3["overall_p95_ms"]), 3)
    comparable = (windowed and d3["occlusion_status"] == "ACTIVE"
                  and vk["overall_p50_ms"] > 0 and d3["overall_p50_ms"] > 0
                  and vk["phases"].keys() == d3["phases"].keys())
    parity_ok = comparable and p50_delta <= VJV12_MAX_BACKEND_PARITY_DELTA_MS

    blockers = list(vk["blockers"]) + list(d3["blockers"])
    warnings = list(vk["warnings"]) + list(d3["warnings"])
    if not comparable:
        blockers.append("Windowed parity requires observed presentation on both backends and matching phases")
    elif not parity_ok:
        blockers.append(
            f"Cross-backend comparison failed (p50 delta {p50_delta}ms, limit {VJV12_MAX_BACKEND_PARITY_DELTA_MS}ms, matching phases required)"
        )

    if not windowed:
        blockers.append("Windowed sessions are required")
    for name, source, result in (("vulkan", vulkan_input, vk), ("d3d11", d3d11_input, d3)):
        evidence = source.get("live_evidence")
        if evidence is not None:
            result["live_evidence"] = evidence
            for problem in evidence["blockers"]:
                blockers.append(f"[{name}] {problem}")
                result["blockers"].append(problem)
            result["passed"] &= not evidence["blockers"]
    passed = vk["passed"] and d3["passed"] and parity_ok and windowed
    return {
        "schema_version": "12.0",
        "ntsc_field_period_ms": VJV12_NTSC_FIELD_PERIOD_MS,
        "thresholds_ms": {
            "p50": VJV12_TARGET_P50_MS,
            "p95": VJV12_TARGET_P95_MS,
            "p99": VJV12_TARGET_P99_MS,
        },
        "passed": passed,
        "parity": {
            "p50_delta_ms": p50_delta,
            "p95_delta_ms": p95_delta,
            "max_allowed_p50_delta_ms": VJV12_MAX_BACKEND_PARITY_DELTA_MS,
            "comparable": comparable,
            "parity_ok": parity_ok,
        },
        "backends": {
            "vulkan": vk,
            "d3d11": d3,
        },
        "warnings": warnings,
        "blockers": blockers,
    }


def vj_v12_render_dual_markdown(report: dict[str, Any]) -> str:
    lines = [
        "# Viewtiful Joe VjV12 — NTSC 59.94Hz Dual-Backend 60 FPS & Occlusion Gate",
        "",
        f"- **Verdict**: `{'PASS' if report['passed'] else 'FAIL'}`",
        f"- **NTSC Calibration**: `p50 <= {report['thresholds_ms']['p50']} ms`, `p95 <= {report['thresholds_ms']['p95']} ms`, `p99 <= {report['thresholds_ms']['p99']} ms`",
        f"- **Cross-Backend p50 Delta**: `{report['parity']['p50_delta_ms']:.3f} ms` (`comparable={report['parity']['comparable']}`)",
        "",
        "| Backend | Phase | Samples | p50 (ms) | p95 (ms) | p99 (ms) | Occlusion | Status |",
        "| :--- | :--- | ---: | ---: | ---: | ---: | :--- | :---: |",
    ]
    for bname in ("vulkan", "d3d11"):
        b = report["backends"][bname]
        for phase, st in b["phases"].items():
            lines.append(
                f"| `{bname}` | {phase} | {st['samples']} | {st['p50_ms']:.3f} | {st['p95_ms']:.3f} | "
                f"{st['p99_ms']:.3f} | `{b['occlusion_status']}` | {'PASS' if st['passed'] else 'FAIL'} |"
            )
    if report["warnings"]:
        lines.extend(["", "## Warnings", ""])
        for w in report["warnings"]:
            lines.append(f"- {w}")
    if report["blockers"]:
        lines.extend(["", "## Blockers", ""])
        for blk in report["blockers"]:
            lines.append(f"- {blk}")
    lines.append("")
    return "\n".join(lines)


def vj_v12_run_mock_self_test(out_dir: Path | None = None) -> tuple[int, dict[str, Any]]:
    w, h = 64, 48
    black_rgb = bytes(w * h * 3)
    good_rgb = bytes([(35 + (x * 3 + y * 5) % 210) for y in range(h) for x in range(w) for _ in range(3)])
    vk_in = {
        "phase_frame_times_ms": {
            "boot_and_progscan": [16.670, 16.681, 16.681, 17.019, 16.680],
            "post_progscan_steady": [16.55] * 10 + [16.60] * 6 + [16.682, 17.40, 18.065, 31.267],
        },
        "overlay_text_count": 0,
        "frame_samples": [
            {"width": w, "height": h, "rgb": black_rgb},
            {"width": w, "height": h, "rgb": good_rgb},
        ],
    }
    d3_in = {
        "phase_frame_times_ms": {
            "boot_and_progscan": [16.550, 16.640, 16.681, 16.950, 16.670],
            "post_progscan_steady": [16.45] * 10 + [16.61] * 6 + [16.680, 17.20, 17.850, 29.500],
        },
        "overlay_text_count": 0,
        "frame_samples": [
            {"width": w, "height": h, "rgb": black_rgb},
            {"width": w, "height": h, "rgb": black_rgb},
            {"width": w, "height": h, "rgb": good_rgb},
        ],
        "d3d11_diag": {"dxgi_occluded": False},
    }
    report = vj_v12_evaluate_dual_backend_gate(vulkan_input=vk_in, d3d11_input=d3_in, windowed=True)
    tmp_ctx = tempfile.TemporaryDirectory() if out_dir is None else None
    try:
        target = Path(tmp_ctx.name) if tmp_ctx is not None else out_dir
        assert target is not None
        target.mkdir(parents=True, exist_ok=True)
        (target / "v12_dual_60fps_report.json").write_text(
            json.dumps(report, indent=2, ensure_ascii=False) + "\n", encoding="utf-8"
        )
        (target / "v12_dual_60fps_report.md").write_text(
            vj_v12_render_dual_markdown(report), encoding="utf-8"
        )
        return (0 if report["passed"] else 2), report
    finally:
        if tmp_ctx is not None:
            tmp_ctx.cleanup()


def vj_v12_collect_live_metrics(exe: Path, iso: Path, backend: str, out_dir: Path) -> dict[str, Any]:
    client = McpStdioClient(exe, [
        "--windowed", "--backend", backend, "--aspect", "16:9", "--lang", "zh-CN",
        "--log-dir", str(out_dir / f"{backend}_logs"),
    ])
    phases: dict[str, list[float]] = {}
    evidence: dict[str, Any] = {"blockers": [], "timing": "MCP step wall time per completed live output"}
    data: dict[str, Any] = {"live_evidence": evidence, "phase_frame_times_ms": phases}
    present_states: set[str] = set()

    def diag() -> dict[str, Any]:
        result = client.call_tool("gx_diag")
        present_states.add(result["dxgi_present_status"])
        return result

    def sample_phase(name: str) -> None:
        times = phases[name] = []
        previous = diag()["completed_output_frames"]
        time_since_output = 0.0
        multi_output_intervals = 0
        for _ in range(160):
            start = perf_counter()
            vj_v12_step(client, 1, 300_000)
            time_since_output += (perf_counter() - start) * 1000
            gx = diag()
            current = gx["completed_output_frames"]
            advanced = current - previous
            if advanced == 1 and gx["live_game_frame"]:
                times.append(time_since_output)
            elif advanced > 1:
                multi_output_intervals += 1
            if advanced:
                time_since_output = 0.0
            previous = current
            if len(times) == 30:
                break
        if len(times) < 30 or multi_output_intervals:
            evidence["blockers"].append(
                f"{name}: {len(times)}/30 individual live outputs, {multi_output_intervals} multi-output intervals"
            )

    try:
        vj_v12_boot(client, iso)
        skipped = 0
        for probe in range(VJV12_MAX_FADEIN_SKIP_STEPS):
            vj_v12_step(client, 12 if probe == 0 else 4, 300_000)
            gx = diag()
            if gx["live_game_frame"]:
                visual = _capture_and_grade(client, out_dir / f"{backend}_progscan.png", aspect="16:9",
                                            min_non_black_ratio=VJV12_PROGSCAN_MIN_NON_BLACK_RATIO)
                data["visual_metrics"] = {
                    "non_black_ratio": visual.non_black_ratio, "repeated_tile_ratio": visual.repeated_tile_ratio,
                    "visual_ok": visual.visual_ok, "skipped_black_frames": skipped, "probed_frames": probe + 1,
                }
                if visual.non_black_ratio >= VJV12_PROGSCAN_MIN_NON_BLACK_RATIO:
                    break
            skipped += 1
        l10n = client.call_tool("l10n_diag")
        if l10n.get("active_locale") != "zh_CN" or l10n.get("translated_font_texels", 0) == 0:
            evidence["blockers"].append("Missing in-place Chinese ProgScan glyph evidence")
        data["overlay_text_count"] = l10n.get("overlay_text_count")
        sample_phase("boot_and_progscan")
        before = client.call_tool("framebuffer_info")
        vj_v12_pulse(client, VJV12_BTN_A, 4, 20)
        after = client.call_tool("framebuffer_info")
        evidence["progscan_frame_changed"] = bool(
            before.get("has_pixels") and after.get("has_pixels")
            and before["hash_fnv1a"] != after["hash_fnv1a"]
        )
        if not evidence["progscan_frame_changed"]:
            evidence["blockers"].append("Progressive Scan confirmation produced no framebuffer change")
        sample_phase("post_progscan_steady")
        gx = diag()
        evidence["gx_diag"] = gx
        if (gx["gpu_backend"] != {"vulkan": "Vulkan13", "d3d11": "Direct3D11"}[backend]
                or not gx["gpu_hardware_accelerated"] or not gx["windowed"]):
            evidence["blockers"].append("Requested windowed hardware backend was not active")
    except (OSError, RuntimeError, ValueError, KeyError) as exc:
        evidence["blockers"].append(str(exc))
    finally:
        client.close()
    evidence["dxgi_present_states"] = sorted(present_states)
    if "occluded" in present_states:
        data["d3d11_diag"] = {"dxgi_occluded": True}
    elif "active" in present_states:
        data["d3d11_diag"] = {"dxgi_occluded": False}
    return data


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="VjV12 NTSC 59.94Hz Dual-Backend 60 FPS & Occlusion Gate")
    parser.add_argument("--input-metrics", type=Path, default=None)
    parser.add_argument("--windowed", action=argparse.BooleanOptionalAction, default=True)
    parser.add_argument("--port-exe", type=Path)
    parser.add_argument("--iso", type=Path)
    parser.add_argument("--out-dir", type=Path, default=Path("build"))
    parser.add_argument("--mock-self-test", action="store_true")
    args = parser.parse_args(argv)

    if args.mock_self_test:
        rc, report = vj_v12_run_mock_self_test()
        print(json.dumps(report, indent=2, ensure_ascii=False))
        return rc

    args.out_dir.mkdir(parents=True, exist_ok=True)
    if args.input_metrics is not None and args.port_exe is None and args.iso is None:
        raw = json.loads(args.input_metrics.read_text(encoding="utf-8"))
        source = "imported_metrics"
    elif args.port_exe is not None and args.iso is not None and args.input_metrics is None and args.windowed:
        raw = {name: vj_v12_collect_live_metrics(args.port_exe, args.iso, name, args.out_dir)
               for name in ("vulkan", "d3d11")}
        (args.out_dir / "v12_dual_60fps_samples.json").write_text(json.dumps(raw, indent=2) + "\n", encoding="utf-8")
        source = "live_mcp_stdio"
    else:
        parser.error("Supply --input-metrics or both --port-exe and --iso for a windowed run")

    report = vj_v12_evaluate_dual_backend_gate(
        vulkan_input=raw.get("vulkan", {}), d3d11_input=raw.get("d3d11", {}), windowed=args.windowed,
    )
    report["evidence_source"] = source
    (args.out_dir / "v12_dual_60fps_report.json").write_text(
        json.dumps(report, indent=2, ensure_ascii=False) + "\n", encoding="utf-8"
    )
    (args.out_dir / "v12_dual_60fps_report.md").write_text(
        vj_v12_render_dual_markdown(report), encoding="utf-8"
    )
    print(json.dumps(report, indent=2, ensure_ascii=False))
    return 0 if report["passed"] else 2


if __name__ == "__main__":
    raise SystemExit(main())

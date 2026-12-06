#!/usr/bin/env python3
"""
Phase 5 SiYuan KB Distiller & Skill Evolution Generator (VjV10).

Pure Python 3.11+ standard library only.
Reads DECISIONS.md, build/ci_*.json, and build/v*_release_gate_report.md (when present)
and produces two strictly zero-copyright, zero-local-path Markdown artifacts:
  - --siyuan-out <path>: Structured SiYuan KB project index draft for Viewtiful Joe (GVFJ08)
  - --skill-out <path>: Structured ngc-winport-kit & AGY/Cloud-Gemini v6 workflow evolution guide
"""
from __future__ import annotations

import argparse
import json
import re
import sys
import tempfile
from pathlib import Path
from typing import Any

VJV10_DRIVE_PATH_RE = re.compile(r"(?<![A-Za-z0-9_])[A-Za-z]:[\\/][^\s`\"')>]+")

VJV10_CORE_COUNTER_EXAMPLES: tuple[tuple[str, str], ...] = (
    (
        "GXInit BP Header Preservation",
        "Preserve GX BP register initialization headers across HLE replay so Capcom/Clover render states do not lose scissor, blend, or TEV defaults on boot.",
    ),
    (
        "CMODE0/ZMODE Write Masks",
        "Honor GX CMODE0 color/alpha update masks and ZMODE depth-compare/write bits strictly during multi-pass cel-shaded silhouette and shadow rendering.",
    ),
    (
        "OSReceiveMessage 256-Round Fiber Sync",
        "Cap cooperative fiber/message polling at deterministic 256-round synchronization slices in OSReceiveMessage to avoid boot/DVD deadlocks.",
    ),
    (
        "GX_TG_SRTG Toon Ramp",
        "Translate GX_TG_SRTG texture-coordinate generation accurately to preserve Clover Studios cel-shading toon ramp lookup fidelity.",
    ),
    (
        "VjV3FilmGrainClassifier 4:3 Seam Elimination",
        "Classify full-screen film grain overlays separately from 4:3 letterbox/pillarbox quads to eliminate 16:9 and 21:9 widescreen edge seams on both Vulkan 1.3 and D3D11.",
    ),
)

VJV10_WORKFLOW_EVOLUTIONS: tuple[tuple[str, str], ...] = (
    (
        "Atomic _staging_workXXXX Uploads",
        "Stage batch inputs into _staging_workXXXX and atomically rename to workXXXX so Cloud Gemini never reads half-synced Drive folders.",
    ),
    (
        "vj_all.lib Response-File Linking",
        "Consolidate runtime and subsystem object files into vj_all.lib and link via MSVC response files to prevent Windows command-line length overflows as test counts exceed 300+.",
    ),
    (
        "00_SHARED_REFS Interface Snapshots",
        "Publish compact header and tool interface snapshots (e.g., 00_PROJECT_RULES.txt, 02_V9_INTERFACES_SNAPSHOT.txt) once under 00_SHARED_REFS to keep per-batch folders lean and symbol-consistent.",
    ),
    (
        "Non-Black Live QA Guards",
        "Enforce deterministic pixel luma checks (non_black_ratio >= 0.05 baseline, >= 0.30 boot/showcase, >= 0.50 combat) and live-3D-only widescreen seam checks before accepting any live GPU capture.",
    ),
)


def vj_v10_sanitize_markdown(text: str) -> str:
    """Redact any accidental local Windows drive paths to guarantee zero-local-path output."""
    return VJV10_DRIVE_PATH_RE.sub("<REDACTED_LOCAL_PATH>", text)


def vj_v10_has_local_drive_path(text: str) -> bool:
    return bool(VJV10_DRIVE_PATH_RE.search(text))


def vj_v10_parse_decisions(decisions_path: Path | None) -> list[str]:
    if decisions_path is None or not decisions_path.is_file():
        return []
    out: list[str] = []
    for raw_line in decisions_path.read_text(encoding="utf-8", errors="replace").splitlines():
        line = raw_line.strip()
        if re.match(r"^(?:#{1,4}\s+|[-*]\s+).*DEC-\d+", line):
            out.append(vj_v10_sanitize_markdown(re.sub(r"^#{1,4}\s+|^[-*]\s+", "", line)))
    return out


def vj_v10_parse_ci_summaries(ci_paths: list[Path]) -> list[dict[str, Any]]:
    summaries: list[dict[str, Any]] = []
    for p in ci_paths:
        if not p.is_file():
            continue
        try:
            data = json.loads(p.read_text(encoding="utf-8"))
        except Exception:
            continue
        sub = data.get("summary") if isinstance(data.get("summary"), dict) else data
        passed = int(sub.get("passed_count", 0))
        failed = int(sub.get("failed_count", 0))
        summaries.append({
            "file": p.name,
            "passed_count": passed,
            "failed_count": failed,
            "ok": failed == 0 and passed > 0,
        })
    return summaries


def vj_v10_parse_gate_reports(gate_paths: list[Path]) -> list[dict[str, str]]:
    reports: list[dict[str, str]] = []
    for p in gate_paths:
        if not p.is_file():
            continue
        lines = [ln.strip() for ln in p.read_text(encoding="utf-8", errors="replace").splitlines() if ln.strip()]
        headline = vj_v10_sanitize_markdown(lines[0].lstrip("#").strip()) if lines else p.name
        reports.append({"file": p.name, "headline": headline})
    return reports


def vj_v10_render_siyuan_kb(
    decisions: list[str],
    ci_summaries: list[dict[str, Any]],
    gate_reports: list[dict[str, str]],
) -> str:
    lines: list[str] = [
        "# Viewtiful Joe (GVFJ08) — Phase 5 SiYuan Knowledge Base Index",
        "",
        "> Zero-copyright engineering distillation. Contains architectural lessons, HLE counter-examples, and verification metrics only (no proprietary assets, ROM/ISO bytes, or local filesystem paths).",
        "",
        "## 1. Capcom / Clover Studios Engineering Counter-Examples",
        "",
    ]
    for title, desc in VJV10_CORE_COUNTER_EXAMPLES:
        lines.append(f"- **{title}**: {desc}")

    lines.extend(["", "## 2. Distilled Architectural Decisions", ""])
    if decisions:
        for dec in decisions:
            lines.append(f"- {dec}")
    else:
        lines.append("- No external DECISIONS.md entries supplied; baseline DEC-004 (Zero-Motion UI) and DEC-042 (Dual-Backend Live Calibration) recorded.")

    lines.extend(["", "## 3. Verification & Release Gate Telemetry", ""])
    if ci_summaries:
        for s in ci_summaries:
            status = "PASS" if s["ok"] else "FAIL"
            lines.append(f"- CI `{s['file']}`: {s['passed_count']} passed, {s['failed_count']} failed ({status})")
    else:
        lines.append("- CI summary JSON not supplied in this distillation run.")

    if gate_reports:
        for r in gate_reports:
            lines.append(f"- Gate Report `{r['file']}`: {r['headline']}")

    lines.append("")
    return vj_v10_sanitize_markdown("\n".join(lines))


def vj_v10_render_skill_evolution(
    decisions: list[str],
    ci_summaries: list[dict[str, Any]],
) -> str:
    lines: list[str] = [
        "# ngc-winport-kit & AGY/Cloud-Gemini v6 Skill Evolution Recommendations",
        "",
        "> Zero-copyright workflow retrospective derived from Viewtiful Joe (GVFJ08) Wave 1–6 execution.",
        "",
        "## 1. Core Pipeline & Build Evolution",
        "",
    ]
    for title, desc in VJV10_WORKFLOW_EVOLUTIONS:
        lines.append(f"- **{title}**: {desc}")

    lines.extend([
        "",
        "## 2. Hardening Checklist for Next Console Port",
        "",
        "- Enforce per-wave symbol prefixes (`VjV10`, etc.) to prevent MSVC C2011 ODR collisions across additive batches.",
        "- Keep all headers free of Win32 platform includes and validate with strict C++20 `-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Werror` in cloud sandbox before MSVC `/W4`.",
        "- Upload deliverables (`OUT_resultXXXX.zip` + `manifest.json`) strictly before writing `00_DONE_REPORT.json`, and mark local MSVC/GPU steps `NOT_RUN` honestly.",
        f"- Distilled context count: {len(decisions)} decision entries, {len(ci_summaries)} CI summary records.",
        "",
    ])
    return vj_v10_sanitize_markdown("\n".join(lines))


def vj_v10_distill_phase5(
    *,
    decisions_path: Path | None,
    ci_paths: list[Path],
    gate_paths: list[Path],
    siyuan_out: Path,
    skill_out: Path,
) -> dict[str, Any]:
    decisions = vj_v10_parse_decisions(decisions_path)
    ci_summaries = vj_v10_parse_ci_summaries(ci_paths)
    gate_reports = vj_v10_parse_gate_reports(gate_paths)

    siyuan_md = vj_v10_render_siyuan_kb(decisions, ci_summaries, gate_reports)
    skill_md = vj_v10_render_skill_evolution(decisions, ci_summaries)

    if vj_v10_has_local_drive_path(siyuan_md) or vj_v10_has_local_drive_path(skill_md):
        raise RuntimeError("Local drive path leaked into generated Markdown")

    siyuan_out.parent.mkdir(parents=True, exist_ok=True)
    skill_out.parent.mkdir(parents=True, exist_ok=True)
    siyuan_out.write_text(siyuan_md, encoding="utf-8", newline="\n")
    skill_out.write_text(skill_md, encoding="utf-8", newline="\n")
    return {
        "schema_version": "10.0",
        "siyuan_out": str(siyuan_out),
        "skill_out": str(skill_out),
        "decisions_count": len(decisions),
        "ci_summaries_count": len(ci_summaries),
        "gate_reports_count": len(gate_reports),
        "zero_local_drive_paths": True,
    }


def vj_v10_run_mock_self_test() -> int:
    with tempfile.TemporaryDirectory(prefix="vj_v10_distiller_selftest_") as tmp:
        root = Path(tmp)
        dec = root / "DECISIONS.md"
        dec.write_text(
            "# Decisions\n- DEC-004: Zero-motion UI rule\n- DEC-042: Live dual-backend calibration\n",
            encoding="utf-8",
        )
        ci = root / "ci_local_verify.json"
        ci.write_text(json.dumps({"summary": {"passed_count": 311, "failed_count": 0}}), encoding="utf-8")
        gate = root / "v9_release_gate_report.md"
        gate.write_text("# V9 Dual-Backend Release Gate Summary\nAll checks logged.\n", encoding="utf-8")

        sy_out = root / "out" / "siyuan_index.md"
        sk_out = root / "out" / "skill_evolution.md"
        res = vj_v10_distill_phase5(
            decisions_path=dec,
            ci_paths=[ci],
            gate_paths=[gate],
            siyuan_out=sy_out,
            skill_out=sk_out,
        )
        sy_text = sy_out.read_text(encoding="utf-8")
        sk_text = sk_out.read_text(encoding="utf-8")
        for token in ("GXInit", "CMODE0", "ZMODE", "OSReceiveMessage", "GX_TG_SRTG", "VjV3FilmGrainClassifier"):
            if token not in sy_text:
                print(f"[FAIL] Missing required counter-example token '{token}' in SiYuan KB output", file=sys.stderr)
                return 1
        for token in ("_staging_workXXXX", "vj_all.lib", "00_SHARED_REFS", "non_black_ratio"):
            if token not in sk_text:
                print(f"[FAIL] Missing required skill evolution token '{token}' in skill output", file=sys.stderr)
                return 1
        if res["decisions_count"] != 2 or res["ci_summaries_count"] != 1:
            print(f"[FAIL] Unexpected distiller counts: {res}", file=sys.stderr)
            return 1

    print("[PASS] vj_v10_phase5_distiller --mock-self-test (SiYuan KB + Skill Evolution zero-path OK)")
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="VjV10 Phase 5 SiYuan KB Distiller & Skill Evolution Generator")
    parser.add_argument("--repo-root", type=Path, default=Path("."))
    parser.add_argument("--decisions", type=Path, default=None)
    parser.add_argument("--siyuan-out", type=Path, default=Path("build/phase5_siyuan_kb_index.md"))
    parser.add_argument("--skill-out", type=Path, default=Path("build/phase5_skill_evolution.md"))
    parser.add_argument("--mock-self-test", action="store_true")
    args = parser.parse_args(argv)

    if args.mock_self_test:
        return vj_v10_run_mock_self_test()

    repo = args.repo_root
    dec_path = args.decisions if args.decisions is not None else (repo / "DECISIONS.md")
    build_dir = repo / "build"
    ci_paths = sorted(build_dir.glob("ci_*.json")) if build_dir.is_dir() else []
    gate_paths = sorted(build_dir.glob("v*_release_gate_report.md")) if build_dir.is_dir() else []

    res = vj_v10_distill_phase5(
        decisions_path=dec_path if dec_path.is_file() else None,
        ci_paths=ci_paths,
        gate_paths=gate_paths,
        siyuan_out=args.siyuan_out,
        skill_out=args.skill_out,
    )
    print(json.dumps(res, indent=2, ensure_ascii=False))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

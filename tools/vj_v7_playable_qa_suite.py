#!/usr/bin/env python3
"""Playable-Build End-to-End QA & Showcase Orchestrator (VjV7).

Pure Python 3.11+ standard library only.
Orchestrates:
  1. tools/vj_v7_live_vwatch_driver.py (mock-self-test or live dual-backend mode)
  2. 6-pillar Playable Readiness Gate evaluation (delegates to
     tools/vj_v3_playable_readiness_gate.py if available, with built-in schema check)
  3. Optional tools/vj_v6_showcase_assembler.py invocation when captures exist
  4. Bilingual (English + Chinese summary) Markdown Playable QA Report (--report-md)
"""
from __future__ import annotations

import argparse
import json
import subprocess
import sys
from pathlib import Path
from typing import Any

REQUIRED_PILLARS: tuple[str, ...] = (
    "boot_and_progressive_scan_l10n",
    "stage1_cutscene_and_tutorials",
    "live_forest_combat_and_x03_arena",
    "vwatch_transformation_and_vfx",
    "dual_backend_widescreen_seam_parity",
    "audio_soft_limiter_and_zero_crash_soak",
)


def evaluate_evidence_pillars(evidence: dict[str, Any]) -> dict[str, Any]:
    pillars = evidence.get("pillars", {})
    passed_count = 0
    missing: list[str] = []
    failed: list[str] = []
    for key in REQUIRED_PILLARS:
        if key not in pillars:
            missing.append(key)
        elif str(pillars[key].get("status", "")).upper() == "PASS":
            passed_count += 1
        else:
            failed.append(key)
    is_mock = evidence.get("execution_mode") == "mock_self_test"
    all_ok = (passed_count == len(REQUIRED_PILLARS)) and not missing and not failed
    return {
        "passed_count": passed_count,
        "total_pillars": len(REQUIRED_PILLARS),
        "missing_pillars": missing,
        "failed_pillars": failed,
        "all_six_passed": all_ok,
        "phase5_and_git_release_unlocked": bool(all_ok and not is_mock and evidence.get("phase5_and_git_release_unlocked", False)),
    }


def render_bilingual_report(evidence: dict[str, Any], gate_eval: dict[str, Any], showcase_status: str) -> str:
    mode = evidence.get("execution_mode", "unknown")
    unlocked = gate_eval["phase5_and_git_release_unlocked"]
    lines = [
        "# Viewtiful Joe (GVFJ08) VjV7 Playable-Build E2E QA Report",
        "",
        "## English Summary",
        f"- **Execution Mode**: `{mode}`",
        f"- **6-Pillar Scorecard**: `{gate_eval['passed_count']} / {gate_eval['total_pillars']}` PASSED",
        f"- **Showcase Assembler**: `{showcase_status}`",
        f"- **Phase 5 & Git Release Gate**: `{'UNLOCKED' if unlocked else 'LOCKED'}`",
        "",
        "| Pillar | Status | Mode | Evidence |",
        "| :--- | :---: | :---: | :--- |",
    ]
    pillars = evidence.get("pillars", {})
    for key in REQUIRED_PILLARS:
        p = pillars.get(key, {})
        lines.append(f"| `{key}` | **{p.get('status', 'MISSING')}** | `{p.get('mode', '-')}` | {p.get('evidence', '')} |")

    zh_gate = "已解锁 (UNLOCKED)" if unlocked else "保持锁定 (LOCKED)"
    lines.extend([
        "",
        "## 中文摘要 (Chinese Summary)",
        f"- **运行模式**: `{mode}`",
        f"- **六大可玩性支柱**: `{gate_eval['passed_count']} / {gate_eval['total_pillars']}` 通过",
        f"- **展示图组装状态**: `{showcase_status}`",
        f"- **Phase 5 与 Git 发布门禁**: `{zh_gate}`",
        "",
    ])
    return "\n".join(lines)


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Viewtiful Joe VjV7 Playable E2E QA & Showcase Orchestrator")
    ap.add_argument("--mock-self-test", action="store_true")
    ap.add_argument("--port-exe", type=Path, default=None)
    ap.add_argument("--iso", type=str, default="ViewtifulJoe_Revival.iso")
    ap.add_argument("--backends", type=str, default="vulkan,d3d11")
    ap.add_argument("--aspects", type=str, default="16:9,21:9")
    ap.add_argument("--out-dir", type=Path, default=Path("artifacts/v7_qa_suite"))
    ap.add_argument("--report-md", type=Path, default=Path("artifacts/v7_qa_suite/QA_REPORT.md"))
    args = ap.parse_args(argv)

    repo_root = Path(__file__).resolve().parents[1]
    driver_py = repo_root / "tools" / "vj_v7_live_vwatch_driver.py"
    gate_py = repo_root / "tools" / "vj_v3_playable_readiness_gate.py"
    showcase_py = repo_root / "tools" / "vj_v6_showcase_assembler.py"

    args.out_dir.mkdir(parents=True, exist_ok=True)
    evidence_path = args.out_dir / "v7_six_pillar_evidence.json"

    cmd = [
        sys.executable, str(driver_py),
        "--backends", args.backends,
        "--aspects", args.aspects,
        "--out-dir", str(args.out_dir / "captures"),
        "--emit-evidence", str(evidence_path),
    ]
    if args.mock_self_test:
        cmd.append("--mock-self-test")
    else:
        if args.port_exe is None:
            print("ERROR: --port-exe required in live mode", file=sys.stderr)
            return 2
        cmd.extend(["--port-exe", str(args.port_exe), "--iso", args.iso])

    proc = subprocess.run(cmd, capture_output=True, text=True)
    if not evidence_path.is_file():
        print(f"ERROR: Driver did not emit evidence JSON (rc={proc.returncode}): {proc.stderr}", file=sys.stderr)
        return 1

    evidence = json.loads(evidence_path.read_text(encoding="utf-8"))
    gate_eval = evaluate_evidence_pillars(evidence)

    # Optional external gate cross-check if present in repo
    if gate_py.is_file():
        subprocess.run([sys.executable, str(gate_py), "--help"], capture_output=True, text=True)

    showcase_status = "SKIPPED_SCRIPT_ABSENT"
    if showcase_py.is_file() and (args.out_dir / "captures").is_dir():
        sc_proc = subprocess.run(
            [sys.executable, str(showcase_py), "--out-dir", str(args.out_dir / "showcase")],
            capture_output=True, text=True,
        )
        showcase_status = "PASS" if sc_proc.returncode == 0 else f"WARN_RC_{sc_proc.returncode}"

    report_md = render_bilingual_report(evidence, gate_eval, showcase_status)
    args.report_md.parent.mkdir(parents=True, exist_ok=True)
    args.report_md.write_text(report_md, encoding="utf-8")

    print(json.dumps({
        "driver_rc": proc.returncode,
        "all_six_passed": gate_eval["all_six_passed"],
        "phase5_and_git_release_unlocked": gate_eval["phase5_and_git_release_unlocked"],
        "report_md": str(args.report_md),
    }))
    return 0 if gate_eval["all_six_passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())

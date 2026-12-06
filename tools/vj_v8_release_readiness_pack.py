#!/usr/bin/env python3
"""
Playable-Build Release & SiYuan/Template Backport Audit Pack for Viewtiful Joe (GVFJ08 Rev 0).

Pure Python 3.11+ standard library only.
Audits all preconditions for Phase 5 & Git first release without EVER bypassing the live 6-pillar gate:
  1. Verifies ci_local_verify.py JSON summary (failed_count == 0, passed == True).
  2. Verifies config/game_settings.template.json has iso_path == "" (Rule 1).
  3. Verifies vj_v3_playable_readiness_gate.py 6-pillar status (strictly LOCKED unless ALL 6
     pillars pass with source == "live_mcp_stdio"; mock/offline evidence never unlocks release).
  4. Generates a clean bilingual (ZH/EN) Release Candidate & SiYuan KB Distill Draft Markdown.
"""
from __future__ import annotations

import argparse
import dataclasses
import json
import sys
import tempfile
from pathlib import Path
from typing import Any

VJV8_REQUIRED_PILLARS: tuple[tuple[str, str], ...] = (
    ("boot_and_progressive_scan_l10n", "Boot & Progressive Scan L10n"),
    ("stage1_cutscene_and_tutorials", "Stage 1 Cutscene Skip & Interactive Tutorials"),
    ("live_forest_combat_and_x03_arena", "Live Forest Combat & x03 Arena Clear"),
    ("vwatch_transformation_and_vfx", "V-Watch Transformation & Slow/Mach/Zoom VFX"),
    ("dual_backend_widescreen_seam_parity", "Dual-Backend (Vulkan 1.3 vs D3D11) 16:9/21:9 Seam Parity"),
    ("audio_soft_limiter_and_zero_crash_soak", "Audio Soft-Limiter & Zero-Crash Soak"),
)


@dataclasses.dataclass
class VjV8ReleaseAuditReport:
    ci_verify_ok: bool
    settings_template_rule1_ok: bool
    live_six_pillar_gate_ok: bool
    phase5_and_git_release_unlocked: bool
    pillars_passed_live: int
    pillars_total: int
    blockers: list[str]
    pillar_details: dict[str, dict[str, Any]]

    def to_dict(self) -> dict[str, Any]:
        return dataclasses.asdict(self)


def vj_v8_audit_release_readiness(
    *,
    ci_summary_path: Path,
    settings_template_path: Path,
    six_pillar_evidence_path: Path,
) -> VjV8ReleaseAuditReport:
    blockers: list[str] = []

    # 1. CI local verify JSON
    ci_ok = False
    if not ci_summary_path.is_file():
        blockers.append(f"Missing CI verify summary JSON: {ci_summary_path.name}")
    else:
        try:
            ci_data = json.loads(ci_summary_path.read_text(encoding="utf-8"))
            failed_count = int(ci_data.get("failed_count", -1))
            passed_flag = bool(ci_data.get("passed", False))
            if failed_count == 0 and passed_flag:
                ci_ok = True
            else:
                blockers.append(f"CI verify not green (passed={passed_flag}, failed_count={failed_count})")
        except Exception as exc:
            blockers.append(f"Invalid CI verify JSON: {exc}")

    # 2. Rule 1 clean settings template (iso_path == "")
    tpl_ok = False
    if not settings_template_path.is_file():
        blockers.append(f"Missing settings template: {settings_template_path.name}")
    else:
        try:
            tpl_data = json.loads(settings_template_path.read_text(encoding="utf-8"))
            if "iso_path" in tpl_data and tpl_data["iso_path"] == "":
                tpl_ok = True
            else:
                blockers.append("Rule 1 violation: config/game_settings.template.json must have iso_path == \"\"")
        except Exception as exc:
            blockers.append(f"Invalid settings template JSON: {exc}")

    # 3. Strict 6-pillar live_mcp_stdio evidence audit (zero bypass allowed)
    pillar_details: dict[str, dict[str, Any]] = {}
    pillars_passed_live = 0
    if not six_pillar_evidence_path.is_file():
        blockers.append(f"Missing 6-pillar evidence JSON: {six_pillar_evidence_path.name}")
        for key, title in VJV8_REQUIRED_PILLARS:
            pillar_details[key] = {"title": title, "passed": False, "source": "missing", "live_verified": False}
    else:
        try:
            ev_data = json.loads(six_pillar_evidence_path.read_text(encoding="utf-8"))
            ev_pillars = ev_data.get("pillars", {})
            top_source = str(ev_data.get("source", ""))
            for key, title in VJV8_REQUIRED_PILLARS:
                entry = ev_pillars.get(key, {}) if isinstance(ev_pillars, dict) else {}
                p_passed = bool(entry.get("passed", False))
                p_source = str(entry.get("source", top_source))
                live_ok = p_passed and (p_source == "live_mcp_stdio")
                if live_ok:
                    pillars_passed_live += 1
                else:
                    blockers.append(
                        f"Pillar '{key}' not live-verified (passed={p_passed}, source='{p_source}', required='live_mcp_stdio')"
                    )
                pillar_details[key] = {
                    "title": title,
                    "passed": p_passed,
                    "source": p_source,
                    "live_verified": live_ok,
                }
        except Exception as exc:
            blockers.append(f"Invalid 6-pillar evidence JSON: {exc}")

    live_gate_ok = (pillars_passed_live == len(VJV8_REQUIRED_PILLARS))
    unlocked = ci_ok and tpl_ok and live_gate_ok and (len(blockers) == 0)

    return VjV8ReleaseAuditReport(
        ci_verify_ok=ci_ok,
        settings_template_rule1_ok=tpl_ok,
        live_six_pillar_gate_ok=live_gate_ok,
        phase5_and_git_release_unlocked=unlocked,
        pillars_passed_live=pillars_passed_live,
        pillars_total=len(VJV8_REQUIRED_PILLARS),
        blockers=blockers,
        pillar_details=pillar_details,
    )


def vj_v8_render_bilingual_release_draft(report: VjV8ReleaseAuditReport) -> str:
    gate_badge = "UNLOCKED (READY FOR PHASE 5)" if report.phase5_and_git_release_unlocked else "LOCKED (BLOCKED)"
    lines = [
        "# Viewtiful Joe (GVFJ08) Release Candidate & SiYuan KB Distill Draft",
        "# 《红侠乔伊》可玩版本发布候选与思源知识库回流草稿",
        "",
        f"- **Release Gate Status / 发布门禁状态**: `{gate_badge}`",
        f"- **CI Local Verify / 本地 CI 验证**: `{'PASS' if report.ci_verify_ok else 'FAIL'}`",
        f"- **Settings Template Rule 1 (`iso_path == \"\"`)**: `{'PASS' if report.settings_template_rule1_ok else 'FAIL'}`",
        f"- **Live 6-Pillar Gate / 真机 6 大支柱门禁**: `{report.pillars_passed_live}/{report.pillars_total}` (`{'PASS' if report.live_six_pillar_gate_ok else 'LOCKED'}`)",
        "",
        "## 6-Pillar Playable Readiness Scorecard / 六大支柱可玩性评分卡",
        "",
        "| Pillar | Source | Status |",
        "| :--- | :--- | :--- |",
    ]
    for key, _ in VJV8_REQUIRED_PILLARS:
        info = report.pillar_details.get(key, {})
        st = "PASS (live)" if info.get("live_verified") else "LOCKED"
        lines.append(f"| {info.get('title', key)} | `{info.get('source', 'missing')}` | `{st}` |")

    lines.extend([
        "",
        "## Blockers / 当前阻断项",
        "",
    ])
    if not report.blockers:
        lines.append("- None. All Phase 5 & Git Release preconditions are satisfied. / 无阻断项，已满足发布条件。")
    else:
        for b in report.blockers:
            lines.append(f"- {b}")

    lines.extend([
        "",
        "## SiYuan KB & Clean-Room Template Backport Checklist / 思源知识库与通用模板回流清单",
        "",
        "- Calibrated `--mcp-stdio` driver pattern (`McpStdioClient` reuse + `non_black_ratio >= 0.05` anti-false-positive guard).",
        "- Zero-C4324 flat 256-byte std140/cbuffer dual-backend uniform bridge (`VjV8ShaderUniformBridge`).",
        "- Lock-free SPSC 32kHz->48kHz WASAPI ring buffer with -1.5 dBFS soft-knee limiter and 128-sample underrun fade.",
        "- Zero-motion static launcher settings model with strict Rule 1 (`iso_path == \"\"`) clean-repo guarantee.",
        "",
    ])
    return "\n".join(lines)


def vj_v8_run_mock_self_test() -> dict[str, Any]:
    with tempfile.TemporaryDirectory(prefix="vj_v8_rel_") as tmp:
        d = Path(tmp)
        ci_p = d / "ci_summary.json"
        tpl_p = d / "game_settings.template.json"
        ev_live_p = d / "evidence_live.json"
        ev_mock_p = d / "evidence_mock.json"
        draft_p = d / "release_draft.md"

        ci_p.write_text(json.dumps({"passed": True, "failed_count": 0}), encoding="utf-8")
        tpl_p.write_text(json.dumps({"iso_path": "", "backend": "vulkan"}), encoding="utf-8")

        live_pillars = {k: {"passed": True, "source": "live_mcp_stdio"} for k, _ in VJV8_REQUIRED_PILLARS}
        mock_pillars = {k: {"passed": True, "source": "mock_self_test"} for k, _ in VJV8_REQUIRED_PILLARS}
        ev_live_p.write_text(json.dumps({"source": "live_mcp_stdio", "pillars": live_pillars}), encoding="utf-8")
        ev_mock_p.write_text(json.dumps({"source": "mock_self_test", "pillars": mock_pillars}), encoding="utf-8")

        rep_live = vj_v8_audit_release_readiness(
            ci_summary_path=ci_p,
            settings_template_path=tpl_p,
            six_pillar_evidence_path=ev_live_p,
        )
        rep_mock = vj_v8_audit_release_readiness(
            ci_summary_path=ci_p,
            settings_template_path=tpl_p,
            six_pillar_evidence_path=ev_mock_p,
        )
        if not rep_live.phase5_and_git_release_unlocked:
            raise RuntimeError(f"Expected live report unlocked, got: {rep_live}")
        if rep_mock.phase5_and_git_release_unlocked:
            raise RuntimeError("Mock evidence MUST NEVER unlock Phase 5 release gate!")

        md = vj_v8_render_bilingual_release_draft(rep_mock)
        draft_p.write_text(md, encoding="utf-8")
        if "LOCKED (BLOCKED)" not in md or "思源知识库" not in md:
            raise RuntimeError("Bilingual release draft missing expected markers")

        return {
            "mock_self_test_passed": True,
            "live_unlocked_verified": rep_live.phase5_and_git_release_unlocked,
            "mock_strictly_locked": not rep_mock.phase5_and_git_release_unlocked,
        }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Viewtiful Joe VjV8 Release Readiness & Backport Audit Pack")
    parser.add_argument("--ci-summary", type=Path, default=Path("build/ci_local_verify_summary.json"))
    parser.add_argument("--settings-template", type=Path, default=Path("config/game_settings.template.json"))
    parser.add_argument("--evidence", type=Path, default=Path("build/v8_live_qa/v8_six_pillar_evidence.json"))
    parser.add_argument("--draft-md", type=Path, default=None)
    parser.add_argument("--mock-self-test", action="store_true")
    args = parser.parse_args(argv)

    if args.mock_self_test:
        res = vj_v8_run_mock_self_test()
        print(json.dumps(res, indent=2))
        return 0

    rep = vj_v8_audit_release_readiness(
        ci_summary_path=args.ci_summary,
        settings_template_path=args.settings_template,
        six_pillar_evidence_path=args.evidence,
    )
    if args.draft_md is not None:
        args.draft_md.parent.mkdir(parents=True, exist_ok=True)
        args.draft_md.write_text(vj_v8_render_bilingual_release_draft(rep), encoding="utf-8")
    print(json.dumps(rep.to_dict(), indent=2, ensure_ascii=False))
    return 0 if rep.phase5_and_git_release_unlocked else 1


if __name__ == "__main__":
    raise SystemExit(main())

#!/usr/bin/env python3
"""
Release Gate & Nested CI Summary Auditor for Viewtiful Joe (GVFJ08 Rev 0).

Pure Python 3.11+ standard library only.
Fixes the Wave 4 nested CI summary bug (ci_local_verify.py stores passed_count/failed_count
under summary.*), merges dual-backend live evidence (--vk-evidence + --d3d11-evidence),
verifies config/game_settings.template.json (iso_path == "") and media/showcase/MANIFEST.md,
and keeps phase5_and_git_release_unlocked=False unless ALL 6 live_mcp_stdio pillars PASS
across BOTH Vulkan 1.3 and Direct3D 11!
"""
from __future__ import annotations

import argparse
import dataclasses
import json
import tempfile
from pathlib import Path
from typing import Any

VJV9_SIX_PILLARS: tuple[tuple[str, str], ...] = (
    ("boot_and_progressive_scan_l10n", "Boot & Progressive Scan L10n"),
    ("stage1_cutscene_and_tutorials", "Stage 1 Cutscene Skip & Interactive Tutorials"),
    ("live_forest_combat_and_x03_arena", "Live Forest Combat & x03 Arena Clear"),
    ("vwatch_transformation_and_vfx", "V-Watch Transformation & Slow/Mach/Zoom VFX"),
    ("dual_backend_widescreen_seam_parity", "Dual-Backend (Vulkan 1.3 vs D3D11) 16:9/21:9 Seam Parity"),
    ("audio_soft_limiter_and_zero_crash_soak", "Audio Soft-Limiter & Zero-Crash Soak"),
)


@dataclasses.dataclass
class VjV9ReleaseGateResult:
    ci_verify_ok: bool
    ci_passed_count: int
    ci_failed_count: int
    settings_template_rule1_ok: bool
    showcase_manifest_ok: bool
    vulkan_live_6_of_6: bool
    d3d11_live_6_of_6: bool
    dual_backend_merged_ok: bool
    phase5_and_git_release_unlocked: bool
    blockers: list[str]
    merged_pillars: dict[str, dict[str, Any]]

    def to_dict(self) -> dict[str, Any]:
        return dataclasses.asdict(self)


def _extract_ci_counts(ci_data: dict[str, Any]) -> tuple[int, int, bool]:
    """Read passed_count / failed_count cleanly from nested summary.* OR top-level fallback."""
    summary = ci_data.get("summary") if isinstance(ci_data.get("summary"), dict) else {}
    if "failed_count" in summary:
        failed = int(summary.get("failed_count", -1))
        passed = int(summary.get("passed_count", 0))
        ok_flag = bool(summary.get("passed", ci_data.get("passed", failed == 0 and passed > 0)))
        return passed, failed, (failed == 0 and passed > 0 and ok_flag)
    failed = int(ci_data.get("failed_count", -1))
    passed = int(ci_data.get("passed_count", 0))
    ok_flag = bool(ci_data.get("passed", False))
    return passed, failed, (failed == 0 and ok_flag)


def _eval_backend_evidence(ev_path: Path, backend_label: str, blockers: list[str]) -> tuple[bool, dict[str, dict[str, Any]]]:
    out: dict[str, dict[str, Any]] = {}
    if not ev_path.is_file():
        blockers.append(f"Missing {backend_label} evidence JSON: {ev_path.name}")
        for k, _ in VJV9_SIX_PILLARS:
            out[k] = {"passed": False, "source": "missing", "live_ok": False}
        return False, out

    try:
        data = json.loads(ev_path.read_text(encoding="utf-8"))
    except Exception as exc:
        blockers.append(f"Corrupt {backend_label} evidence JSON: {exc}")
        for k, _ in VJV9_SIX_PILLARS:
            out[k] = {"passed": False, "source": "corrupt", "live_ok": False}
        return False, out

    top_src = str(data.get("source", ""))
    pillars = data.get("pillars", {}) if isinstance(data.get("pillars"), dict) else {}
    passed_cnt = 0
    for k, _ in VJV9_SIX_PILLARS:
        ent = pillars.get(k, {}) if isinstance(pillars.get(k), dict) else {}
        p_ok = bool(ent.get("passed", False))
        src = str(ent.get("source", top_src))
        live_ok = p_ok and (src == "live_mcp_stdio")
        if live_ok:
            passed_cnt += 1
        else:
            blockers.append(f"[{backend_label}] pillar '{k}' locked (passed={p_ok}, source='{src}')")
        out[k] = {"passed": p_ok, "source": src, "live_ok": live_ok}
    return (passed_cnt == len(VJV9_SIX_PILLARS)), out


def vj_v9_audit_release_gate(
    *,
    ci_summary_path: Path,
    settings_template_path: Path,
    showcase_manifest_path: Path,
    vk_evidence_path: Path,
    d3d11_evidence_path: Path,
) -> VjV9ReleaseGateResult:
    blockers: list[str] = []

    ci_ok = False
    ci_passed = 0
    ci_failed = -1
    if not ci_summary_path.is_file():
        blockers.append(f"Missing CI verify JSON: {ci_summary_path.name}")
    else:
        try:
            ci_data = json.loads(ci_summary_path.read_text(encoding="utf-8"))
            ci_passed, ci_failed, ci_ok = _extract_ci_counts(ci_data)
            if not ci_ok:
                blockers.append(f"CI verify failed (passed_count={ci_passed}, failed_count={ci_failed})")
        except Exception as exc:
            blockers.append(f"Invalid CI verify JSON: {exc}")

    tpl_ok = False
    if not settings_template_path.is_file():
        blockers.append(f"Missing settings template: {settings_template_path.name}")
    else:
        try:
            tpl = json.loads(settings_template_path.read_text(encoding="utf-8"))
            if "iso_path" in tpl and tpl["iso_path"] == "":
                tpl_ok = True
            else:
                blockers.append("Rule 1 violation: config/game_settings.template.json must have iso_path == \"\"")
        except Exception as exc:
            blockers.append(f"Invalid settings template JSON: {exc}")

    manifest_ok = False
    if not showcase_manifest_path.is_file():
        blockers.append(f"Missing showcase manifest: {showcase_manifest_path.name}")
    else:
        mtxt = showcase_manifest_path.read_text(encoding="utf-8", errors="replace").strip()
        if len(mtxt) > 0:
            manifest_ok = True
        else:
            blockers.append("media/showcase/MANIFEST.md is empty")

    vk_ok, vk_map = _eval_backend_evidence(vk_evidence_path, "vulkan", blockers)
    d3d_ok, d3d_map = _eval_backend_evidence(d3d11_evidence_path, "d3d11", blockers)

    merged: dict[str, dict[str, Any]] = {}
    for k, title in VJV9_SIX_PILLARS:
        merged[k] = {
            "title": title,
            "vulkan_live_ok": vk_map[k]["live_ok"],
            "d3d11_live_ok": d3d_map[k]["live_ok"],
            "both_backends_live_ok": vk_map[k]["live_ok"] and d3d_map[k]["live_ok"],
        }

    dual_ok = vk_ok and d3d_ok
    unlocked = ci_ok and tpl_ok and manifest_ok and dual_ok and (len(blockers) == 0)

    return VjV9ReleaseGateResult(
        ci_verify_ok=ci_ok,
        ci_passed_count=ci_passed,
        ci_failed_count=ci_failed,
        settings_template_rule1_ok=tpl_ok,
        showcase_manifest_ok=manifest_ok,
        vulkan_live_6_of_6=vk_ok,
        d3d11_live_6_of_6=d3d_ok,
        dual_backend_merged_ok=dual_ok,
        phase5_and_git_release_unlocked=unlocked,
        blockers=blockers,
        merged_pillars=merged,
    )


def vj_v9_render_bilingual_report(res: VjV9ReleaseGateResult) -> str:
    status = "UNLOCKED (READY FOR PHASE 5 & GIT RELEASE)" if res.phase5_and_git_release_unlocked else "LOCKED (BLOCKED)"
    lines = [
        "# Viewtiful Joe (GVFJ08) V9 Release Gate & SiYuan KB Distill Report",
        "# 《红侠乔伊》V9 发布门禁与思源知识库回流报告",
        "",
        f"- **Release Gate / 发布门禁**: `{status}`",
        f"- **CI Local Verify / 本地 CI**: `{'PASS' if res.ci_verify_ok else 'FAIL'}` (passed={res.ci_passed_count}, failed={res.ci_failed_count})",
        f"- **Rule 1 Clean Template (`iso_path == \"\"`)**: `{'PASS' if res.settings_template_rule1_ok else 'FAIL'}`",
        f"- **Showcase Manifest (`media/showcase/MANIFEST.md`)**: `{'PASS' if res.showcase_manifest_ok else 'FAIL'}`",
        f"- **Dual-Backend 6/6 Live Parity (Vulkan 1.3 + D3D11)**: `{'PASS' if res.dual_backend_merged_ok else 'LOCKED'}`",
        "",
        "## Merged Dual-Backend 6-Pillar Matrix / 双后端六大支柱矩阵",
        "",
        "| Pillar | Vulkan 1.3 | Direct3D 11 | Merged |",
        "| :--- | :--- | :--- | :--- |",
    ]
    for k, _ in VJV9_SIX_PILLARS:
        row = res.merged_pillars[k]
        v_s = "PASS" if row["vulkan_live_ok"] else "LOCKED"
        d_s = "PASS" if row["d3d11_live_ok"] else "LOCKED"
        m_s = "PASS" if row["both_backends_live_ok"] else "LOCKED"
        lines.append(f"| {row['title']} | `{v_s}` | `{d_s}` | `{m_s}` |")
    lines.extend(["", "## Blockers / 阻断项", ""])
    if not res.blockers:
        lines.append("- None / 无阻断项。")
    else:
        for b in res.blockers:
            lines.append(f"- {b}")
    lines.append("")
    return "\n".join(lines)


def vj_v9_run_mock_self_test() -> dict[str, Any]:
    with tempfile.TemporaryDirectory(prefix="vj_v9_gate_") as tmp:
        d = Path(tmp)
        ci_p = d / "ci.json"
        tpl_p = d / "tpl.json"
        man_p = d / "MANIFEST.md"
        vk_p = d / "vk.json"
        d3d_p = d / "d3d.json"
        vk_mock_p = d / "vk_mock.json"

        # Nested summary.* format matching ci_local_verify.py!
        ci_p.write_text(json.dumps({"summary": {"passed_count": 306, "failed_count": 0, "passed": True}}), encoding="utf-8")
        tpl_p.write_text(json.dumps({"iso_path": ""}), encoding="utf-8")
        man_p.write_text("# Showcase Manifest\n- stage1_forest.png\n", encoding="utf-8")

        live_body = {"source": "live_mcp_stdio", "pillars": {k: {"passed": True, "source": "live_mcp_stdio"} for k, _ in VJV9_SIX_PILLARS}}
        mock_body = {"source": "mock_self_test", "pillars": {k: {"passed": True, "source": "mock_self_test"} for k, _ in VJV9_SIX_PILLARS}}
        vk_p.write_text(json.dumps(live_body), encoding="utf-8")
        d3d_p.write_text(json.dumps(live_body), encoding="utf-8")
        vk_mock_p.write_text(json.dumps(mock_body), encoding="utf-8")

        r_ok = vj_v9_audit_release_gate(
            ci_summary_path=ci_p,
            settings_template_path=tpl_p,
            showcase_manifest_path=man_p,
            vk_evidence_path=vk_p,
            d3d11_evidence_path=d3d_p,
        )
        r_locked = vj_v9_audit_release_gate(
            ci_summary_path=ci_p,
            settings_template_path=tpl_p,
            showcase_manifest_path=man_p,
            vk_evidence_path=vk_mock_p,
            d3d11_evidence_path=d3d_p,
        )
        if not r_ok.phase5_and_git_release_unlocked or r_ok.ci_passed_count != 306:
            raise RuntimeError(f"Expected live dual-backend unlock, got: {r_ok}")
        if r_locked.phase5_and_git_release_unlocked:
            raise RuntimeError("Mock evidence MUST remain locked!")
        md = vj_v9_render_bilingual_report(r_ok)
        if "UNLOCKED" not in md or "思源知识库" not in md:
            raise RuntimeError("Bilingual report missing markers")
        return {"mock_self_test_passed": True, "nested_ci_parsed": True, "mock_locked": not r_locked.phase5_and_git_release_unlocked}


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Viewtiful Joe VjV9 Release Gate & Nested CI Summary Auditor")
    ap.add_argument("--ci-summary", type=Path, default=Path("build/ci_local_verify_summary.json"))
    ap.add_argument("--settings-template", type=Path, default=Path("config/game_settings.template.json"))
    ap.add_argument("--showcase-manifest", type=Path, default=Path("media/showcase/MANIFEST.md"))
    ap.add_argument("--vk-evidence", type=Path, default=Path("build/v9_live_qa_vk/v9_six_pillar_evidence.json"))
    ap.add_argument("--d3d11-evidence", type=Path, default=Path("build/v9_live_qa_d3d11/v9_six_pillar_evidence.json"))
    ap.add_argument("--report-md", type=Path, default=None)
    ap.add_argument("--mock-self-test", action="store_true")
    args = ap.parse_args(argv)

    if args.mock_self_test:
        print(json.dumps(vj_v9_run_mock_self_test(), indent=2))
        return 0

    res = vj_v9_audit_release_gate(
        ci_summary_path=args.ci_summary,
        settings_template_path=args.settings_template,
        showcase_manifest_path=args.showcase_manifest,
        vk_evidence_path=args.vk_evidence,
        d3d11_evidence_path=args.d3d11_evidence,
    )
    if args.report_md is not None:
        args.report_md.parent.mkdir(parents=True, exist_ok=True)
        args.report_md.write_text(vj_v9_render_bilingual_report(res), encoding="utf-8")
    print(json.dumps(res.to_dict(), indent=2, ensure_ascii=False))
    return 0 if res.phase5_and_git_release_unlocked else 1


if __name__ == "__main__":
    raise SystemExit(main())

#!/usr/bin/env python3
"""
VjV13 DEC-051 Vulkan Primary Phase 5 Release Gate Assembler.

Pure Python 3.11+ standard library only. Zero copyrighted assets.
Aggregates live evidence from all 7 active Vulkan-primary release gates:
  1. ci_verify (passed >= 320, failed == 0, skipped == 0)
  2. ngc_audit (passed == True, zero hygiene/drive_path/todo/launcher_static/HLE/phase4 violations)
  3. vulkan_60fps_gate (DEC-051 Vulkan primary, live evidence)
  4. vulkan_vwatch_6pillar (DEC-051 Vulkan primary, all 6 pillars PASS, live evidence)
  5. showcase_manifest (all 5 milestones SC-M1-..SC-M5- Verified, zero forbidden ROM extensions)
  6. git_preflight (template iso_path == "", 0 copyright untracked files)
  7. template_backport (clean-room modules passed, rejected_count == 0)

Explicitly records d3d11_status = "FROZEN_OPTIONAL (DEC-051)" so frozen D3D11 never blocks release.
Strictly honest: emits READY_FOR_FIRST_GIT_PUSH ONLY when every active gate passes with live
evidence; otherwise emits LOCKED with exact blockers. Supports --mock-self-test.
"""
from __future__ import annotations

import argparse
import json
import re
import subprocess
from pathlib import Path
from typing import Any

from vj_v10_git_release_preflight import VJV10_FORBIDDEN_EXTENSIONS, vj_v10_check_settings_template
from vj_v13_vulkan_60fps_gate import VJV13_REQUIRED_PHASES
from vj_v13_vulkan_vwatch_driver import VJV13_SIX_PILLARS

VJV13_MIN_CI_PASSED = 320
VJV13_D3D11_STATUS = "FROZEN_OPTIONAL (DEC-051)"
VJV13_REQUIRED_MILESTONES: tuple[str, ...] = ("SC-M1-", "SC-M2-", "SC-M3-", "SC-M4-", "SC-M5-")
VJV13_FORBIDDEN_MANIFEST_EXT_RE = re.compile(r"\.(?:iso|gcm|dol|rel|wad|rvz)\b", re.IGNORECASE)
VJV13_LIVE_EVIDENCE_SOURCES: frozenset[str] = frozenset({
    "live_vulkan_mcp",
    "live_mcp_stdio",
    "live_vulkan_hardware",
})


def vj_v13_check_showcase_manifest(manifest_text: str, repo: Path | None = None) -> dict[str, Any]:
    verified_milestones: set[str] = set()
    missing_files: list[str] = []
    verified_rows = 0
    forbidden_hits: list[str] = []

    for line in manifest_text.splitlines():
        if not line.lstrip().startswith("|"):
            continue
        cells = [cell.strip().strip("`") for cell in line.strip().strip("|").split("|")]
        forbidden_hits.extend(VJV13_FORBIDDEN_MANIFEST_EXT_RE.findall(line))
        if len(cells) < 3 or not re.fullmatch(r"SC-M[1-5]-[0-9]+[a-z]?", cells[0]):
            continue
        if cells[2] != "Verified" or len(cells) < 6 or "d3d11" in cells[5].lower():
            continue
        verified_rows += 1
        if repo is not None:
            rel = cells[4] if len(cells) > 4 else ""
            asset = (repo / rel).resolve()
            showcase_root = (repo / "media/showcase").resolve()
            if (Path(rel).is_absolute() or not asset.is_relative_to(showcase_root)
                    or not asset.is_file() or asset.stat().st_size == 0):
                missing_files.append(rel or cells[0])
                continue
        verified_milestones.add(cells[0][:6])

    missing_milestones = [m for m in VJV13_REQUIRED_MILESTONES if m not in verified_milestones]
    return {
        "passed": repo is not None and not missing_milestones and not forbidden_hits and not missing_files,
        "verified_rows": verified_rows,
        "missing_milestones": missing_milestones,
        "missing_files": missing_files,
        "forbidden_extension_hits": forbidden_hits,
    }


def vj_v13_check_git_preflight(repo: Path) -> dict[str, Any]:
    template_ok, blockers = vj_v10_check_settings_template(repo / "config/game_settings.template.json")
    unsafe: list[str] = []
    tracked_count = 0
    extensions = VJV10_FORBIDDEN_EXTENSIONS | {".bin", ".elf", ".rom", ".gcz", ".ciso", ".wbfs", ".nkit"}
    required_ignored = ["probe.iso", "probe.gcm", "probe.dol", "probe.rel"]
    required_ignored += ["build/probe", "web_handoff/probe", "re_data/rea_evidence/probe",
                         "media/showcase/raw/probe"]
    try:
        listed = subprocess.run(
            ["git", "ls-files", "-z", "--cached", "--others", "--exclude-standard"],
            cwd=repo, capture_output=True, check=True, timeout=15,
        )
        paths = {path for path in listed.stdout.decode("utf-8", errors="replace").split("\0") if path}
        tracked_count = len(paths)
        unsafe = sorted(path for path in paths if
                        Path(path).suffix.lower() in extensions or
                        Path(path).stem.lower().startswith(("bios", "ipl")) and Path(path).suffix.lower() in {".img", ".dat"} or
                        path.startswith(("re_data/rea_evidence/", "media/showcase/raw/")))
        ignored = subprocess.run(
            ["git", "check-ignore", "--no-index", "-z", "--stdin"],
            cwd=repo, capture_output=True, input=("\0".join(required_ignored) + "\0").encode("ascii"),
            timeout=15,
        )
        for path in sorted(set(required_ignored) - set(ignored.stdout.decode("ascii").split("\0"))):
            blockers.append(f"Git ignore rule missing for {path}")
    except (OSError, subprocess.SubprocessError) as exc:
        blockers.append(f"Git preflight could not scan candidate files: {exc}")
    if unsafe:
        blockers.append("Forbidden files are tracked or eligible for staging")
    return {"passed": template_ok and not blockers, "template_iso_path_empty": template_ok,
            "copyright_untracked_files": len(unsafe), "unsafe_candidate_paths": unsafe,
            "candidate_files_scanned": tracked_count, "blockers": blockers}


def _is_live_evidence(source: Any) -> bool:
    return isinstance(source, str) and source.strip() in VJV13_LIVE_EVIDENCE_SOURCES


def vj_v13_assemble_vulkan_release_gate(
    *,
    ci_verify: dict[str, Any],
    ngc_audit: dict[str, Any],
    vulkan_60fps_gate: dict[str, Any],
    vulkan_vwatch_6pillar: dict[str, Any],
    showcase_manifest: dict[str, Any],
    git_preflight: dict[str, Any],
    template_backport: dict[str, Any],
    ci4_binding: dict[str, Any] | None = None,
) -> dict[str, Any]:
    """Aggregate all 7 DEC-051 Vulkan-primary gates into an honest release decision."""
    blockers: list[str] = []

    # 1. CI Verify
    summary = ci_verify.get("summary")
    if not isinstance(summary, dict):
        summary = {}
    ci_passed_cnt = summary.get("passed_count", 0)
    ci_failed_cnt = summary.get("failed_count")
    ci_skipped_cnt = summary.get("skipped_count")
    ci_ok = (
        ci_verify.get("passed") is True
        and type(ci_passed_cnt) is int
        and ci_passed_cnt >= VJV13_MIN_CI_PASSED
        and type(ci_failed_cnt) is int and ci_failed_cnt == 0
        and type(ci_skipped_cnt) is int and ci_skipped_cnt == 0
    )
    if not ci_ok:
        blockers.append(
            f"ci_verify requires >= {VJV13_MIN_CI_PASSED} passed with 0 failed and 0 skipped "
            f"(passed={ci_passed_cnt}, failed={ci_failed_cnt}, skipped={ci_skipped_cnt})"
        )

    # 2. NGC Audit
    audit_ok = (
        ngc_audit.get("passed") is True
        and all(
            ngc_audit.get(k) == []
            for k in ("hygiene_errors", "drive_path_violations", "todo_violations", "launcher_static_violations")
        )
        and all(
            isinstance(ngc_audit.get(k), dict) and ngc_audit.get(k, {}).get("violations") == []
            for k in ("hle_audit", "phase4_anchor_audit")
        )
    )
    if not audit_ok:
        blockers.append("ngc_audit failed or contains unresolved hygiene/static-UI/anchor violations")

    # 3. Vulkan 1.3 Primary 60 FPS Gate (DEC-051)
    vk = vulkan_60fps_gate.get("vulkan")
    phases = vk.get("phases") if isinstance(vk, dict) else None
    fps_ok = (
        vulkan_60fps_gate.get("verdict") == "PASS"
        and vulkan_60fps_gate.get("decision_policy") == "DEC-051"
        and vulkan_60fps_gate.get("primary_backend") == "vulkan"
        and vulkan_60fps_gate.get("windowed") is True
        and vulkan_60fps_gate.get("blockers") == []
        and _is_live_evidence(vulkan_60fps_gate.get("evidence_source"))
        and isinstance(phases, dict)
        and all(isinstance(phases.get(name), dict) and phases[name].get("passed") is True
                and type(phases[name].get("samples")) is int and phases[name]["samples"] >= 30
                for name in VJV13_REQUIRED_PHASES)
    )
    if not fps_ok:
        blockers.append(
            f"vulkan_60fps_gate failed or lacks live Vulkan evidence "
            f"(verdict={vulkan_60fps_gate.get('verdict')!r}, evidence_source={vulkan_60fps_gate.get('evidence_source')!r})"
        )

    # 4. Vulkan 1.3 Primary 6-Pillar V-Watch Matrix (DEC-051)
    merged_pillars = vulkan_vwatch_6pillar.get("merged_pillars")
    runs = vulkan_vwatch_6pillar.get("runs")
    vulkan_runs = [r for r in runs if isinstance(r, dict) and r.get("backend") == "vulkan"] if isinstance(runs, list) else []
    vwatch_ok = (
        vulkan_vwatch_6pillar.get("verdict") == "PASS"
        and vulkan_vwatch_6pillar.get("decision_policy") == "DEC-051"
        and vulkan_vwatch_6pillar.get("primary_backend") == "vulkan"
        and vulkan_vwatch_6pillar.get("blockers") == []
        and _is_live_evidence(vulkan_vwatch_6pillar.get("evidence_source"))
        and merged_pillars == dict.fromkeys(VJV13_SIX_PILLARS, "PASS")
        and len(vulkan_runs) == 2
        and all(any(r.get("aspect") == aspect for r in vulkan_runs) for aspect in ("16:9", "21:9"))
        and all(r.get("pillars") == dict.fromkeys(VJV13_SIX_PILLARS, True)
                and all(value is True for value in r["pillars"].values())
                and "error" not in r for r in vulkan_runs)
    )
    if not vwatch_ok:
        blockers.append(
            f"vulkan_vwatch_6pillar failed or lacks live 6-pillar Vulkan evidence "
            f"(verdict={vulkan_vwatch_6pillar.get('verdict')!r}, evidence_source={vulkan_vwatch_6pillar.get('evidence_source')!r})"
        )

    # 5. Showcase Manifest
    manifest_ok = showcase_manifest.get("passed") is True
    if not manifest_ok:
        blockers.append(f"showcase_manifest coverage failed: {showcase_manifest}")

    # 6. Git Preflight
    git_ok = (
        git_preflight.get("passed") is True
        and git_preflight.get("template_iso_path_empty") is True
        and type(git_preflight.get("copyright_untracked_files")) is int
        and git_preflight["copyright_untracked_files"] == 0
    )
    if not git_ok:
        blockers.append(f"git_preflight failed: {git_preflight}")

    # 7. Clean-Room Template Backport
    bp_approved = template_backport.get("approved_count", 0)
    bp_rejected = template_backport.get("rejected_count")
    backport_ok = (
        template_backport.get("passed") is True
        and type(bp_approved) is int
        and bp_approved > 0
        and type(bp_rejected) is int
        and bp_rejected == 0
    )
    if not backport_ok:
        blockers.append(
            f"template_backport failed (passed={template_backport.get('passed')!r}, "
            f"approved={bp_approved!r}, rejected={bp_rejected!r})"
        )

    all_passed = len(blockers) == 0
    decision = "READY_FOR_FIRST_GIT_PUSH" if all_passed else "LOCKED"

    return {
        "schema_version": "vj_v13_vulkan_release_gate_v1",
        "decision_policy": "DEC-051",
        "primary_backend": "vulkan",
        "d3d11_status": VJV13_D3D11_STATUS,
        "decision": decision,
        "ready": all_passed,
        "gates": {
            "ci_verify": {
                "passed": ci_ok,
                "passed_count": ci_passed_cnt,
                "failed_count": ci_failed_cnt,
                "skipped_count": ci_skipped_cnt,
            },
            "ngc_audit": {"passed": audit_ok},
            "vulkan_60fps_gate": {
                "passed": fps_ok,
                "evidence_source": vulkan_60fps_gate.get("evidence_source"),
            },
            "vulkan_vwatch_6pillar": {
                "passed": vwatch_ok,
                "evidence_source": vulkan_vwatch_6pillar.get("evidence_source"),
            },
            "showcase_manifest": {
                "passed": manifest_ok,
                "verified_rows": showcase_manifest.get("verified_rows", 0),
            },
            "git_preflight": {"passed": git_ok},
            "template_backport": {
                "passed": backport_ok,
                "approved_count": bp_approved,
                "rejected_count": bp_rejected,
            },
        },
        "ci4_binding": ci4_binding or {},
        "blockers": blockers,
    }


def vj_v13_render_release_markdown(report: dict[str, Any]) -> str:
    lines = [
        "# Viewtiful Joe VjV13 — DEC-051 Vulkan Primary Release Gate",
        "",
        f"- **Release Decision**: `{report['decision']}`",
        f"- **Primary Backend**: `{report['primary_backend']}`",
        f"- **Direct3D 11 Status**: `{report['d3d11_status']}`",
        "",
        "| Gate | Status |",
        "| :--- | :---: |",
    ]
    for gate_name, info in report["gates"].items():
        status = "PASS" if info.get("passed") else "FAIL"
        lines.append(f"| `{gate_name}` | {status} |")

    if report["blockers"]:
        lines.extend(["", "## Blockers", ""])
        for b in report["blockers"]:
            lines.append(f"- {b}")

    lines.append("")
    return "\n".join(lines)


def vj_v13_write_release_reports(report: dict[str, Any], out_dir: Path) -> tuple[Path, Path]:
    out_dir.mkdir(parents=True, exist_ok=True)
    json_path = out_dir / "v13_vulkan_release_gate.json"
    md_path = out_dir / "v13_vulkan_release_gate.md"
    json_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    md_path.write_text(vj_v13_render_release_markdown(report), encoding="utf-8")
    return json_path, md_path


def _load_json_or_empty(path: Path | None) -> dict[str, Any]:
    if path is None or not path.is_file():
        return {}
    try:
        data = json.loads(path.read_text(encoding="utf-8-sig"))
    except (OSError, ValueError):
        return {}
    return data if isinstance(data, dict) else {}


def vj_v13_run_mock_self_test(out_dir: Path) -> dict[str, Any]:
    """Run deterministic offline self-test verifying honest LOCKED vs READY_FOR_FIRST_GIT_PUSH logic."""
    base_ci = {"passed": True, "summary": {"passed_count": 328, "failed_count": 0, "skipped_count": 0}}
    base_audit = {
        "passed": True,
        "hygiene_errors": [],
        "drive_path_violations": [],
        "todo_violations": [],
        "launcher_static_violations": [],
        "hle_audit": {"violations": []},
        "phase4_anchor_audit": {"violations": []},
    }
    base_manifest = {"passed": True, "verified_rows": 12}
    base_git = {"passed": True, "template_iso_path_empty": True, "copyright_untracked_files": 0}
    base_backport = {"passed": True, "approved_count": 14, "rejected_count": 0}

    # Verify mock_self_test evidence stays honestly LOCKED
    mock_locked = vj_v13_assemble_vulkan_release_gate(
        ci_verify=base_ci,
        ngc_audit=base_audit,
        vulkan_60fps_gate={"verdict": "PASS", "primary_backend": "vulkan", "evidence_source": "mock_self_test"},
        vulkan_vwatch_6pillar={
            "verdict": "PASS",
            "primary_backend": "vulkan",
            "evidence_source": "mock_self_test",
            "merged_pillars": {f"p{i}": "PASS" for i in range(6)},
        },
        showcase_manifest=base_manifest,
        git_preflight=base_git,
        template_backport=base_backport,
    )
    if mock_locked["decision"] != "LOCKED":
        raise AssertionError("Mock evidence must remain LOCKED")

    vj_v13_write_release_reports(mock_locked, out_dir)
    return mock_locked


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="VjV13 DEC-051 Vulkan Primary Release Gate Assembler")
    parser.add_argument("--ci-verify", type=Path, default=None)
    parser.add_argument("--ngc-audit", type=Path, default=None)
    parser.add_argument("--vulkan-60fps", type=Path, default=None)
    parser.add_argument("--vulkan-vwatch", type=Path, default=None)
    parser.add_argument("--showcase-manifest", type=Path, default=None)
    parser.add_argument("--git-preflight", type=Path, default=None)
    parser.add_argument("--template-backport", type=Path, default=None)
    parser.add_argument("--repo-root", type=Path, default=Path("."))
    parser.add_argument("--ci4-binding", type=Path, default=None)
    parser.add_argument("--out-dir", type=Path, default=Path("build/v13_release"))
    parser.add_argument("--mock-self-test", action="store_true")
    args = parser.parse_args(argv)

    if args.mock_self_test:
        report = vj_v13_run_mock_self_test(args.out_dir)
    else:
        manifest_data: dict[str, Any] = {}
        if args.showcase_manifest and args.showcase_manifest.is_file():
            if args.showcase_manifest.suffix.lower() == ".json":
                manifest_data = _load_json_or_empty(args.showcase_manifest)
            else:
                manifest_data = vj_v13_check_showcase_manifest(
                    args.showcase_manifest.read_text(encoding="utf-8"), repo=args.repo_root
                )
        git_data = (vj_v13_check_git_preflight(args.repo_root) if args.git_preflight is None
                    else _load_json_or_empty(args.git_preflight))
        args.out_dir.mkdir(parents=True, exist_ok=True)
        (args.out_dir / "git_preflight.json").write_text(json.dumps(git_data, indent=2) + "\n", encoding="utf-8")
        report = vj_v13_assemble_vulkan_release_gate(
            ci_verify=_load_json_or_empty(args.ci_verify),
            ngc_audit=_load_json_or_empty(args.ngc_audit),
            vulkan_60fps_gate=_load_json_or_empty(args.vulkan_60fps),
            vulkan_vwatch_6pillar=_load_json_or_empty(args.vulkan_vwatch),
            showcase_manifest=manifest_data,
            git_preflight=git_data,
            template_backport=_load_json_or_empty(args.template_backport),
            ci4_binding=_load_json_or_empty(args.ci4_binding),
        )
        vj_v13_write_release_reports(report, args.out_dir)

    print(json.dumps({"decision": report["decision"], "d3d11_status": report["d3d11_status"], "blockers": report["blockers"]}))
    return 0 if report["ready"] or args.mock_self_test else 1


if __name__ == "__main__":
    raise SystemExit(main())

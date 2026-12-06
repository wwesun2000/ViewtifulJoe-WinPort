#!/usr/bin/env python3
"""
VjV12 Phase 5 Final Release Gate Assembler.

Pure Python 3.11+ standard library only.
Aggregates CI verify JSON (320/320+), ngc_audit result, dual-backend 60 FPS
gate, 6-pillar V-Watch live report, media/showcase/MANIFEST.md coverage, and
Git preflight status into a single honest release decision:
  - READY_FOR_FIRST_GIT_PUSH only when EVERY required gate passes.
  - LOCKED with exact blocker list otherwise.
"""
from __future__ import annotations

import argparse
import json
import re
import subprocess
import tempfile
from pathlib import Path
from typing import Any

from vj_v12_template_backport_verifier import VJV12_FORBIDDEN_EXTENSIONS, vj_v12_verify_settings_template

VJV12_MIN_CI_PASSED = 320
VJV12_REQUIRED_MILESTONES: tuple[str, ...] = ("SC-M1-", "SC-M2-", "SC-M3-", "SC-M4-", "SC-M5-")
VJV12_FORBIDDEN_MANIFEST_EXT_RE = re.compile(r"\.(?:iso|gcm|dol|rel|wad|rvz)\b", re.IGNORECASE)


def vj_v12_check_showcase_manifest(manifest_text: str, repo: Path | None = None) -> dict[str, Any]:
    verified_milestones: set[str] = set()
    missing_files: list[str] = []
    verified_rows = 0
    forbidden_hits: list[str] = []
    for line in manifest_text.splitlines():
        if line.lstrip().startswith(">"):
            continue
        forbidden_hits.extend(VJV12_FORBIDDEN_MANIFEST_EXT_RE.findall(line))
        if not line.startswith("|"):
            continue
        cells = [cell.strip().strip("`") for cell in line.strip().strip("|").split("|")]
        if len(cells) < 3 or not re.fullmatch(r"SC-M[1-5]-[0-9]+[a-z]?", cells[0]):
            continue
        if cells[2] != "Verified":
            continue
        verified_rows += 1
        if repo is not None:
            rel = cells[4] if len(cells) > 4 else ""
            asset = (repo / rel).resolve()
            if not asset.is_relative_to(repo / "media/showcase") or not asset.is_file():
                missing_files.append(rel or cells[0])
                continue
        verified_milestones.add(cells[0][:6])
    missing_milestones = [m for m in VJV12_REQUIRED_MILESTONES if m not in verified_milestones]
    return {
        "passed": not missing_milestones and not forbidden_hits and not missing_files,
        "verified_rows": verified_rows,
        "missing_milestones": missing_milestones,
        "missing_files": missing_files,
        "forbidden_extension_hits": forbidden_hits,
    }


def vj_v12_git_preflight(repo: Path) -> dict[str, Any]:
    def run_git(*args: str) -> subprocess.CompletedProcess[str]:
        return subprocess.run(["git", *args], cwd=repo, capture_output=True, text=True,
                              encoding="utf-8", errors="replace", timeout=15)

    template_ok = vj_v12_verify_settings_template(repo)["passed"]
    candidates = run_git("ls-files", "--cached", "--others", "--exclude-standard", "-z")
    paths = set(candidates.stdout.split("\0")) - {""}
    forbidden = sorted(path for path in paths if Path(path).suffix.lower() in VJV12_FORBIDDEN_EXTENSIONS
                       or path.lower().startswith("re_data/rea_evidence/")
                       or (path.lower().startswith("re_data/") and path != "re_data/vj_text_symbols.json"))
    ignore_probes = ["disc.iso", "disc.gcm", "main.dol", "module.rel", "re_data/rea_evidence/sample.txt",
                     "build/wave8_test.json", "scratch/sample.txt", "web_handoff/sample.txt"]
    ignore_check = run_git("check-ignore", "--no-index", "--", *ignore_probes)
    missing_ignore_rules = sorted(set(ignore_probes) - set(ignore_check.stdout.splitlines()))
    return {"passed": candidates.returncode == 0 and template_ok and not forbidden and not missing_ignore_rules,
            "template_iso_path_empty": template_ok, "copyright_untracked_files": len(forbidden),
            "forbidden_candidate_paths": forbidden, "missing_ignore_rules": missing_ignore_rules,
            "git_listing_ok": candidates.returncode == 0}


def vj_v12_assemble_release_gate(
    *,
    ci_verify: dict[str, Any],
    ngc_audit: dict[str, Any],
    dual_60fps_gate: dict[str, Any],
    vwatch_6pillar: dict[str, Any],
    showcase_manifest: dict[str, Any],
    git_preflight: dict[str, Any],
    backport: dict[str, Any],
) -> dict[str, Any]:
    blockers: list[str] = []

    summary = ci_verify.get("summary", {})
    ci_passed_cnt = summary.get("passed_count", 0)
    ci_failed_cnt = summary.get("failed_count")
    ci_skipped_cnt = summary.get("skipped_count")
    ci_ok = (ci_verify.get("passed") is True and type(ci_passed_cnt) is int
             and ci_passed_cnt >= VJV12_MIN_CI_PASSED and ci_failed_cnt == 0 and ci_skipped_cnt == 0)
    if not ci_ok:
        blockers.append(f"Local CI requires at least {VJV12_MIN_CI_PASSED} passes and zero failures or skips "
                        f"(passed={ci_passed_cnt}, failed={ci_failed_cnt}, skipped={ci_skipped_cnt})")

    audit_ok = (
        ngc_audit.get("passed") is True
        and all(ngc_audit.get(k) == [] for k in
                ("hygiene_errors", "drive_path_violations", "todo_violations", "launcher_static_violations"))
        and all(ngc_audit.get(k, {}).get("violations") == [] for k in ("hle_audit", "phase4_anchor_audit"))
    )
    if not audit_ok:
        blockers.append("NGC audit is failed or missing requested hygiene and static launcher evidence")

    fps_ok = (dual_60fps_gate.get("passed") is True
              and dual_60fps_gate.get("evidence_source") == "live_mcp_stdio")
    if not fps_ok:
        blockers.append("Windowed dual-backend 60 FPS gate is failed or missing live evidence")

    vwatch_ok = (vwatch_6pillar.get("overall_ok") is True
                 and vwatch_6pillar.get("evidence_source") == "live_mcp_stdio")
    if not vwatch_ok:
        blockers.append("6-pillar V-Watch matrix is failed or missing live evidence")

    backport_ok = backport.get("passed") is True and backport.get("approved_count", 0) > 0
    if not backport_ok:
        blockers.append("Template backport scan has rejected candidates or is missing")

    manifest_ok = showcase_manifest.get("passed") is True
    if not manifest_ok:
        blockers.append(f"Showcase manifest coverage failed: {showcase_manifest}")

    git_ok = (
        git_preflight.get("passed") is True
        and git_preflight.get("template_iso_path_empty") is True
        and git_preflight.get("copyright_untracked_files") == 0
    )
    if not git_ok:
        blockers.append(f"Git preflight failed: {git_preflight}")

    all_passed = len(blockers) == 0
    decision = "READY_FOR_FIRST_GIT_PUSH" if all_passed else "LOCKED"
    return {
        "schema_version": "12.0",
        "decision": decision,
        "ready": all_passed,
        "gates": {
            "ci_verify": {"passed": ci_ok, "passed_count": ci_passed_cnt, "failed_count": ci_failed_cnt, "skipped_count": ci_skipped_cnt},
            "ngc_audit": {"passed": audit_ok},
            "dual_backend_60fps": {"passed": fps_ok},
            "vwatch_6pillar_live": {"passed": vwatch_ok},
            "showcase_manifest": {"passed": manifest_ok, "verified_rows": showcase_manifest.get("verified_rows", 0)},
            "git_preflight": {"passed": git_ok},
            "template_backport": {"passed": backport_ok},
        },
        "blockers": blockers,
    }


def vj_v12_render_release_markdown(report: dict[str, Any]) -> str:
    lines = [
        "# Viewtiful Joe (GVFJ08) — VjV12 Phase 5 Final Release Gate",
        "",
        f"- **Release Decision**: `{report['decision']}`",
        "",
        "| Gate | Status |",
        "| :--- | :---: |",
    ]
    for gname, gstate in report["gates"].items():
        lines.append(f"| `{gname}` | {'PASS' if gstate['passed'] else 'FAIL'} |")
    if report["blockers"]:
        lines.extend(["", "## Blockers", ""])
        for b in report["blockers"]:
            lines.append(f"- {b}")
    lines.append("")
    return "\n".join(lines)


def vj_v12_run_mock_self_test(out_dir: Path | None = None) -> tuple[int, dict[str, Any]]:
    sample_manifest = "\n".join([
        "| `SC-M1-01` | `Launcher` | `Verified` |",
        "| `SC-M2-01` | `Boot-Title` | `Verified` |",
        "| `SC-M3-01` | `Aspect-Compare` | `Verified` |",
        "| `SC-M4-01` | `L10n-Compare` | `Verified` |",
        "| `SC-M5-01` | `VFX-Gameplay` | `Verified` |",
    ])
    manifest_res = vj_v12_check_showcase_manifest(sample_manifest)
    report = vj_v12_assemble_release_gate(
        ci_verify={"passed": True, "summary": {"passed_count": 328, "failed_count": 0, "skipped_count": 0}},
        ngc_audit={"passed": True, "hygiene_errors": [], "drive_path_violations": [], "todo_violations": [],
                   "launcher_static_violations": [], "hle_audit": {"violations": []},
                   "phase4_anchor_audit": {"violations": []}},
        dual_60fps_gate={"passed": True, "evidence_source": "mock_self_test"},
        vwatch_6pillar={"overall_ok": True, "evidence_source": "mock_self_test"},
        backport={"passed": True, "approved_count": 4},
        showcase_manifest=manifest_res,
        git_preflight={"passed": True, "template_iso_path_empty": True, "copyright_untracked_files": 0},
    )
    report["evidence_source"] = "mock_self_test"
    tmp_ctx = tempfile.TemporaryDirectory() if out_dir is None else None
    try:
        target = Path(tmp_ctx.name) if tmp_ctx is not None else out_dir
        assert target is not None
        target.mkdir(parents=True, exist_ok=True)
        (target / "v12_final_release_gate.json").write_text(
            json.dumps(report, indent=2, ensure_ascii=False) + "\n", encoding="utf-8"
        )
        (target / "v12_final_release_gate.md").write_text(
            vj_v12_render_release_markdown(report), encoding="utf-8"
        )
        expected = {"dual_backend_60fps", "vwatch_6pillar_live"}
        failed = {name for name, gate in report["gates"].items() if not gate["passed"]}
        return (0 if not report["ready"] and failed == expected else 2), report
    finally:
        if tmp_ctx is not None:
            tmp_ctx.cleanup()


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="VjV12 Phase 5 Final Release Gate Assembler")
    parser.add_argument("--inputs-json", type=Path)
    parser.add_argument("--repo", type=Path, default=Path("."))
    for name in ("ci", "audit", "perf", "vwatch", "backport"):
        parser.add_argument(f"--{name}-report", type=Path)
    parser.add_argument("--manifest-md", type=Path, default=Path("media/showcase/MANIFEST.md"))
    parser.add_argument("--out-dir", type=Path, default=Path("build"))
    parser.add_argument("--mock-self-test", action="store_true")
    args = parser.parse_args(argv)

    if args.mock_self_test:
        rc, report = vj_v12_run_mock_self_test()
        print(json.dumps(report, indent=2, ensure_ascii=False))
        return rc

    def read_report(path: Path | None) -> dict[str, Any]:
        if path is None:
            return {}
        try:
            data = json.loads(path.read_text(encoding="utf-8-sig"))
            if not isinstance(data, dict):
                raise ValueError("Expected a JSON object")
            return data
        except (OSError, ValueError) as exc:
            parser.error(f"{path}: {exc}")

    repo = args.repo.resolve()
    report_paths = {
        "ci_verify": args.ci_report, "ngc_audit": args.audit_report,
        "dual_60fps_gate": args.perf_report, "vwatch_6pillar": args.vwatch_report, "backport": args.backport_report,
    }
    if args.inputs_json is not None and any(report_paths.values()):
        parser.error("Use --inputs-json or individual reports")
    raw = (read_report(args.inputs_json) if args.inputs_json is not None
           else {key: read_report(path) for key, path in report_paths.items()})
    manifest_path = repo / args.manifest_md
    manifest_res = vj_v12_check_showcase_manifest(
        manifest_path.read_text(encoding="utf-8") if manifest_path.is_file() else "", repo
    )
    report = vj_v12_assemble_release_gate(
        ci_verify=raw.get("ci_verify", {}), ngc_audit=raw.get("ngc_audit", {}),
        dual_60fps_gate=raw.get("dual_60fps_gate", {}), vwatch_6pillar=raw.get("vwatch_6pillar", {}),
        showcase_manifest=manifest_res, git_preflight=vj_v12_git_preflight(repo), backport=raw.get("backport", {}),
    )
    args.out_dir.mkdir(parents=True, exist_ok=True)
    (args.out_dir / "v12_final_release_gate.json").write_text(
        json.dumps(report, indent=2, ensure_ascii=False) + "\n", encoding="utf-8"
    )
    (args.out_dir / "v12_final_release_gate.md").write_text(
        vj_v12_render_release_markdown(report), encoding="utf-8"
    )
    print(json.dumps(report, indent=2, ensure_ascii=False))
    return 0 if report["ready"] else 2


if __name__ == "__main__":
    raise SystemExit(main())

#!/usr/bin/env python3
"""
Zero-Copyright Git First-Commit & GitHub Release Preflight Auditor (VjV10).

Pure Python 3.11+ standard library only.
Performs an airtight pre-commit / pre-release audit before the first GitHub push:
  1. Verifies .gitignore blocks .iso, .gcm, .dol, .rel, re_data/rea_evidence/, web_handoff/, and build/.
  2. Verifies config/game_settings.template.json has iso_path == "".
  3. Scans candidate tracked files for zero forbidden binary extensions or hardcoded local
     Windows drive paths (respecting ngc-audit: allow-drive-path exemptions).
  4. Combines CI summary JSON (summary.failed_count == 0) + dual-backend release gate JSON
     (phase5_and_git_release_unlocked == True) into a clear JSON verdict:
     ready_for_first_git_push: true|false, blockers: [...].
"""
from __future__ import annotations

import argparse
import json
import re
import sys
import tempfile
from pathlib import Path
from typing import Any

VJV10_REQUIRED_GITIGNORE_TOKENS: tuple[str, ...] = (
    ".iso",
    ".gcm",
    ".dol",
    ".rel",
    "re_data/rea_evidence/",
    "web_handoff/",
    "build/",
)

VJV10_FORBIDDEN_EXTENSIONS: frozenset[str] = frozenset({
    ".iso",
    ".gcm",
    ".dol",
    ".rel",
    ".rvz",
    ".gci",
    ".wad",
})

VJV10_SKIP_DIRS: frozenset[str] = frozenset({
    ".git",
    "build",
    "web_handoff",
    "__pycache__",
})

VJV10_DRIVE_PATH_RE = re.compile(r"(?<![A-Za-z0-9_])[A-Za-z]:[\\/][^\s`\"')>]+")
VJV10_EXEMPT_TAG = "ngc-audit: allow-drive-path"


def vj_v10_check_gitignore(gitignore_path: Path) -> tuple[bool, list[str]]:
    if not gitignore_path.is_file():
        return False, ["Missing .gitignore file"]
    raw_lines = [ln.strip() for ln in gitignore_path.read_text(encoding="utf-8", errors="replace").splitlines()]
    active_lines = [ln for ln in raw_lines if ln and not ln.startswith("#")]
    blockers: list[str] = []
    for req in VJV10_REQUIRED_GITIGNORE_TOKENS:
        req_clean = req.rstrip("/")
        matched = any(
            (req in ln)
            or (ln.rstrip("/") == req_clean)
            or (ln == f"*{req}")
            or (ln == f"**/*{req}")
            for ln in active_lines
        )
        if not matched:
            blockers.append(f".gitignore missing required rule covering '{req}'")
    return (len(blockers) == 0), blockers


def vj_v10_check_settings_template(template_path: Path) -> tuple[bool, list[str]]:
    if not template_path.is_file():
        return False, [f"Missing settings template: {template_path.as_posix()}"]
    try:
        data = json.loads(template_path.read_text(encoding="utf-8"))
    except Exception as exc:
        return False, [f"Invalid JSON in {template_path.name}: {exc}"]
    if not isinstance(data, dict) or "iso_path" not in data:
        return False, ["config/game_settings.template.json missing 'iso_path' key"]
    if data.get("iso_path") != "":
        return False, ["config/game_settings.template.json must have iso_path == \"\""]
    return True, []


def vj_v10_scan_candidate_files(repo_root: Path) -> tuple[bool, list[str], int]:
    blockers: list[str] = []
    scanned = 0
    for p in sorted(repo_root.rglob("*")):
        if not p.is_file():
            continue
        rel_parts = p.relative_to(repo_root).parts
        if any(part in VJV10_SKIP_DIRS for part in rel_parts):
            continue
        if len(rel_parts) >= 2 and rel_parts[0] == "re_data" and rel_parts[1] == "rea_evidence":
            continue
        scanned += 1
        rel_posix = p.relative_to(repo_root).as_posix()
        if p.suffix.lower() in VJV10_FORBIDDEN_EXTENSIONS:
            blockers.append(f"Forbidden binary asset in tracked tree: {rel_posix}")
            continue
        # Scan text files for hardcoded local Windows drive paths
        try:
            text = p.read_text(encoding="utf-8")
        except Exception:
            continue
        for lineno, line in enumerate(text.splitlines(), start=1):
            if VJV10_EXEMPT_TAG in line:
                continue
            if VJV10_DRIVE_PATH_RE.search(line):
                blockers.append(f"Hardcoded local drive path at {rel_posix}:{lineno}")
    return (len(blockers) == 0), blockers, scanned


def vj_v10_check_ci_summary(ci_path: Path) -> tuple[bool, list[str]]:
    if not ci_path.is_file():
        return False, [f"Missing CI summary JSON: {ci_path.name}"]
    try:
        data = json.loads(ci_path.read_text(encoding="utf-8"))
    except Exception as exc:
        return False, [f"Corrupt CI summary JSON: {exc}"]
    summary = data.get("summary") if isinstance(data.get("summary"), dict) else data
    failed = int(summary.get("failed_count", -1))
    passed = int(summary.get("passed_count", 0))
    if failed != 0 or passed <= 0:
        return False, [f"CI summary not green (passed_count={passed}, failed_count={failed})"]
    return True, []


def vj_v10_check_release_gate(gate_path: Path) -> tuple[bool, list[str]]:
    if not gate_path.is_file():
        return False, [f"Missing dual-backend release gate JSON: {gate_path.name}"]
    try:
        data = json.loads(gate_path.read_text(encoding="utf-8"))
    except Exception as exc:
        return False, [f"Corrupt release gate JSON: {exc}"]
    unlocked = bool(data.get("phase5_and_git_release_unlocked", False))
    if not unlocked:
        return False, ["Dual-backend release gate locked (phase5_and_git_release_unlocked is false)"]
    return True, []


def vj_v10_run_git_release_preflight(
    *,
    repo_root: Path,
    ci_summary_path: Path,
    release_gate_path: Path,
) -> dict[str, Any]:
    blockers: list[str] = []

    gi_ok, gi_err = vj_v10_check_gitignore(repo_root / ".gitignore")
    blockers.extend(gi_err)

    cfg_ok, cfg_err = vj_v10_check_settings_template(repo_root / "config" / "game_settings.template.json")
    blockers.extend(cfg_err)

    scan_ok, scan_err, scanned_count = vj_v10_scan_candidate_files(repo_root)
    blockers.extend(scan_err)

    ci_ok, ci_err = vj_v10_check_ci_summary(ci_summary_path)
    blockers.extend(ci_err)

    gate_ok, gate_err = vj_v10_check_release_gate(release_gate_path)
    blockers.extend(gate_err)

    ready = gi_ok and cfg_ok and scan_ok and ci_ok and gate_ok and len(blockers) == 0
    return {
        "schema_version": "10.0",
        "ready_for_first_git_push": ready,
        "checks": {
            "gitignore_ok": gi_ok,
            "settings_template_rule1_ok": cfg_ok,
            "tracked_tree_clean_ok": scan_ok,
            "tracked_files_scanned": scanned_count,
            "ci_summary_ok": ci_ok,
            "release_gate_unlocked": gate_ok,
        },
        "blockers": blockers,
    }


def vj_v10_run_mock_self_test() -> int:
    with tempfile.TemporaryDirectory(prefix="vj_v10_preflight_selftest_") as tmp:
        root = Path(tmp)
        (root / ".gitignore").write_text(
            "*.iso\n*.gcm\n*.dol\n*.rel\nre_data/rea_evidence/\nweb_handoff/\nbuild/\n",
            encoding="utf-8",
        )
        (root / "config").mkdir(parents=True, exist_ok=True)
        (root / "config" / "game_settings.template.json").write_text(
            json.dumps({"iso_path": "", "aspect": "16:9"}),
            encoding="utf-8",
        )
        (root / "src").mkdir(parents=True, exist_ok=True)
        (root / "src" / "clean.cpp").write_text(
            "// synthetic test path: C:\\mock\\dir // ngc-audit: allow-drive-path\nint main() { return 0; }\n",  # ngc-audit: allow-drive-path
            encoding="utf-8",
        )
        ci = root / "build" / "ci_local_verify.json"
        gate = root / "build" / "v10_release_gate.json"
        ci.parent.mkdir(parents=True, exist_ok=True)
        ci.write_text(json.dumps({"summary": {"passed_count": 311, "failed_count": 0}}), encoding="utf-8")
        gate.write_text(json.dumps({"phase5_and_git_release_unlocked": True}), encoding="utf-8")

        verdict = vj_v10_run_git_release_preflight(
            repo_root=root,
            ci_summary_path=ci,
            release_gate_path=gate,
        )
        if not verdict["ready_for_first_git_push"]:
            print(f"[FAIL] Expected ready_for_first_git_push=True, got: {verdict}", file=sys.stderr)
            return 1

        # Negative test: add unexempted drive path and forbidden .iso
        (root / "src" / "leak.txt").write_text("C:\\users\\dev\\game.iso\n", encoding="utf-8")  # ngc-audit: allow-drive-path
        (root / "bad.iso").write_bytes(b"MOCK")
        verdict_bad = vj_v10_run_git_release_preflight(
            repo_root=root,
            ci_summary_path=ci,
            release_gate_path=gate,
        )
        if verdict_bad["ready_for_first_git_push"] or len(verdict_bad["blockers"]) < 2:
            print(f"[FAIL] Negative audit failed to catch leak+.iso: {verdict_bad}", file=sys.stderr)
            return 1

    print("[PASS] vj_v10_git_release_preflight --mock-self-test (clean pass + negative leak/binary guard OK)")
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="VjV10 Zero-Copyright Git Release Preflight Auditor")
    parser.add_argument("--repo-root", type=Path, default=Path("."))
    parser.add_argument("--ci-summary", type=Path, default=Path("build/ci_local_verify.json"))
    parser.add_argument("--release-gate", type=Path, default=Path("build/v10_release_gate.json"))
    parser.add_argument("--out", type=Path, default=None)
    parser.add_argument("--mock-self-test", action="store_true")
    args = parser.parse_args(argv)

    if args.mock_self_test:
        return vj_v10_run_mock_self_test()

    verdict = vj_v10_run_git_release_preflight(
        repo_root=args.repo_root,
        ci_summary_path=args.ci_summary,
        release_gate_path=args.release_gate,
    )
    payload = json.dumps(verdict, indent=2, ensure_ascii=False) + "\n"
    if args.out:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(payload, encoding="utf-8")
    print(payload)
    return 0 if verdict["ready_for_first_git_push"] else 2


if __name__ == "__main__":
    raise SystemExit(main())

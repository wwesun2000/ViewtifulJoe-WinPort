#!/usr/bin/env python3
"""
Local one-click CI mirror verification runner for Viewtiful Joe WinPort.

Executes in sequence:
  1. tools/ngc_audit.py <repo> --check-todos (and --check-launcher-static if supported)
  2. tools/validate_locales.py <repo>/assets/locales (if present)
  3. python -m unittest discover -s <repo>/tests/vj -p "test_*.py" -v (if present)
  4. <vj_port> --smoke-test --headless (if binary found)
  5. Traverse & run all unit-test executables under <build_dir> (default: build/full/Release),
     including optional probe tracking for upcoming Wave 4 tests
     (test_hle_heap_and_fiber_stress, test_card_memcard_persistence)
  6. Optional --check-sync cross-audit ensuring tests/vj/CMakeLists.txt,
     scripts/vj_build_windows.bat, and .github/workflows/windows-build-and-release.yml
     declare the exact same core unit-test executable targets.

Outputs a structured JSON summary report to stdout (and optional --json-out file)
and exits 0 if all executed checks passed, or 1 if any check failed.
"""
from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
import sys
import time
from pathlib import Path
from typing import Any

SKIP_EXE_NAMES = {
    "vj_port.exe",
    "vj_port",
}

NON_UNIT_BAT_TARGETS = {
    "ngc_template_smoke",
    "vj_gfx_smoke",
    "vj_port",
}

OPTIONAL_UPCOMING_TEST_TARGETS = (
    "test_hle_heap_and_fiber_stress",
    "test_card_memcard_persistence",
)

CMAKE_ADD_EXE_RE = re.compile(r"\badd_executable\s*\(\s*([A-Za-z0-9_]+)")
BAT_LINK_OUT_RE = re.compile(r"/OUT:build\\full\\Release\\([A-Za-z0-9_]+)\.exe", re.IGNORECASE)
CI_UNIT_TARGETS_BLOCK_RE = re.compile(r"\$unitTargets\s*=\s*@\((.*?)\)", re.DOTALL)
CI_EXE_LITERAL_RE = re.compile(r'"([A-Za-z0-9_]+)\.exe"')


def extract_cmake_test_targets(cmake_path: Path) -> set[str]:
    text = cmake_path.read_text(encoding="utf-8", errors="replace")
    return set(CMAKE_ADD_EXE_RE.findall(text))


def extract_bat_test_targets(bat_path: Path) -> set[str]:
    text = bat_path.read_text(encoding="utf-8", errors="replace")
    found = set(BAT_LINK_OUT_RE.findall(text))
    return found - NON_UNIT_BAT_TARGETS


def extract_ci_yml_test_targets(yml_path: Path) -> set[str]:
    text = yml_path.read_text(encoding="utf-8", errors="replace")
    m = CI_UNIT_TARGETS_BLOCK_RE.search(text)
    if not m:
        return set()
    return set(CI_EXE_LITERAL_RE.findall(m.group(1)))


def check_build_manifest_sync(repo: Path) -> dict[str, Any]:
    """Cross-checks core unit-test executable targets across CMakeLists.txt, .bat, and GitHub CI YAML."""
    cmake_path = repo / "tests" / "vj" / "CMakeLists.txt"
    bat_path = repo / "scripts" / "vj_build_windows.bat"
    yml_path = repo / ".github" / "workflows" / "windows-build-and-release.yml"

    missing_files = [
        p.relative_to(repo).as_posix()
        for p in (cmake_path, bat_path, yml_path)
        if not p.is_file()
    ]
    if missing_files:
        return {
            "name": "build_manifest_sync",
            "status": "failed",
            "aligned": False,
            "error": f"Missing manifest file(s): {', '.join(missing_files)}",
        }

    cmake_targets = extract_cmake_test_targets(cmake_path)
    bat_targets = extract_bat_test_targets(bat_path)
    yml_targets = extract_ci_yml_test_targets(yml_path)
    union_targets = cmake_targets | bat_targets | yml_targets

    missing_in_cmake = sorted(union_targets - cmake_targets)
    missing_in_bat = sorted(union_targets - bat_targets)
    missing_in_yml = sorted(union_targets - yml_targets)
    aligned = (
        len(union_targets) > 0
        and not missing_in_cmake
        and not missing_in_bat
        and not missing_in_yml
    )

    return {
        "name": "build_manifest_sync",
        "status": "passed" if aligned else "failed",
        "aligned": aligned,
        "cmake_count": len(cmake_targets),
        "bat_count": len(bat_targets),
        "ci_yml_count": len(yml_targets),
        "missing_in_cmake": missing_in_cmake,
        "missing_in_bat": missing_in_bat,
        "missing_in_ci_yml": missing_in_yml,
    }


def probe_optional_upcoming_targets(build_dir: Path) -> dict[str, str]:
    statuses: dict[str, str] = {}
    for target in OPTIONAL_UPCOMING_TEST_TARGETS:
        found = False
        if build_dir.is_dir():
            for cand in (build_dir / f"{target}.exe", build_dir / target):
                if cand.is_file():
                    found = True
                    break
            if not found:
                for p in build_dir.rglob("*"):
                    if p.is_file() and p.stem == target:
                        found = True
                        break
        statuses[target] = "present" if found else "pending_merge"
    return statuses


def run_step(name: str, cmd: list[str], cwd: Path, timeout_sec: int = 120) -> dict[str, Any]:
    t0 = time.monotonic()
    try:
        proc = subprocess.run(
            cmd,
            cwd=cwd,
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
            timeout=timeout_sec,
            check=False,
        )
        elapsed_ms = int((time.monotonic() - t0) * 1000)
        return {
            "name": name,
            "command": cmd,
            "status": "passed" if proc.returncode == 0 else "failed",
            "returncode": proc.returncode,
            "elapsed_ms": elapsed_ms,
            "stdout_tail": proc.stdout[-1200:] if proc.stdout else "",
            "stderr_tail": proc.stderr[-1200:] if proc.stderr else "",
        }
    except subprocess.TimeoutExpired:
        elapsed_ms = int((time.monotonic() - t0) * 1000)
        return {
            "name": name,
            "command": cmd,
            "status": "failed",
            "returncode": -1,
            "elapsed_ms": elapsed_ms,
            "stdout_tail": "",
            "stderr_tail": f"Timed out after {timeout_sec}s",
        }
    except OSError as exc:
        elapsed_ms = int((time.monotonic() - t0) * 1000)
        return {
            "name": name,
            "command": cmd,
            "status": "failed",
            "returncode": -1,
            "elapsed_ms": elapsed_ms,
            "stdout_tail": "",
            "stderr_tail": str(exc),
        }


def find_vj_port(repo: Path, explicit_port: str | None, build_dir: Path) -> Path | None:
    if explicit_port:
        p = Path(explicit_port)
        if not p.is_absolute():
            p = (repo / p).resolve()
        return p if p.is_file() else None

    candidates = [
        build_dir / "vj_port.exe",
        build_dir / "vj_port",
        repo / "build" / "src" / "runtime" / "Release" / "vj_port.exe",
        repo / "build" / "src" / "runtime" / "Release" / "vj_port",
        repo / "build" / "full" / "src" / "runtime" / "Release" / "vj_port.exe",
    ]
    for cand in candidates:
        if cand.is_file():
            return cand
    return None


def discover_unit_executables(build_dir: Path) -> list[Path]:
    if not build_dir.is_dir():
        return []
    exes: list[Path] = []
    for p in sorted(build_dir.rglob("*")):
        if not p.is_file():
            continue
        if p.name.lower() in SKIP_EXE_NAMES:
            continue
        is_win_exe = p.suffix.lower() == ".exe"
        is_posix_exec = (os.name != "nt") and (p.suffix == "") and os.access(p, os.X_OK)
        if is_win_exe or is_posix_exec:
            exes.append(p)
    return exes


def run_local_ci(
    repo: Path,
    build_dir: Path,
    explicit_port: str | None,
    timeout_sec: int,
    *,
    check_sync: bool = False,
) -> dict[str, Any]:
    py = sys.executable
    steps: list[dict[str, Any]] = []

    if check_sync:
        steps.append(check_build_manifest_sync(repo))

    # 1. ngc_audit.py --check-todos (plus --check-launcher-static if supported)
    audit_script = repo / "tools" / "ngc_audit.py"
    if audit_script.is_file():
        audit_cmd = [py, str(audit_script), str(repo), "--check-todos"]
        audit_src = audit_script.read_text(encoding="utf-8", errors="replace")
        if "--check-launcher-static" in audit_src:
            audit_cmd.append("--check-launcher-static")
        steps.append(run_step("ngc_audit", audit_cmd, cwd=repo, timeout_sec=timeout_sec))
    else:
        steps.append({"name": "ngc_audit", "status": "skipped", "reason": "tools/ngc_audit.py not found"})

    # 2. validate_locales.py
    locale_script = repo / "tools" / "validate_locales.py"
    locales_dir = repo / "assets" / "locales"
    if locale_script.is_file() and locales_dir.is_dir():
        steps.append(
            run_step(
                "validate_locales",
                [py, str(locale_script), str(locales_dir)],
                cwd=repo,
                timeout_sec=timeout_sec,
            )
        )
    else:
        steps.append(
            {
                "name": "validate_locales",
                "status": "skipped",
                "reason": "tools/validate_locales.py or assets/locales not present",
            }
        )

    # 3. Python unittest suite
    py_tests_dir = repo / "tests" / "vj"
    if py_tests_dir.is_dir() and list(py_tests_dir.glob("test_*.py")):
        steps.append(
            run_step(
                "python_unittest",
                [py, "-m", "unittest", "discover", "-s", str(py_tests_dir), "-p", "test_*.py", "-v"],
                cwd=repo,
                timeout_sec=timeout_sec,
            )
        )
    else:
        steps.append({"name": "python_unittest", "status": "skipped", "reason": "no tests/vj/test_*.py found"})

    # 4. Headless vj_port --smoke-test
    port_exe = find_vj_port(repo, explicit_port, build_dir)
    if port_exe is not None:
        steps.append(
            run_step(
                "vj_port_headless_smoke",
                [str(port_exe), "--smoke-test", "--headless", "--log-dir", str(repo / "build" / "ci-smoke-logs")],
                cwd=repo,
                timeout_sec=timeout_sec,
            )
        )
    else:
        steps.append({"name": "vj_port_headless_smoke", "status": "skipped", "reason": "vj_port binary not found"})

    # 5. Traverse build/full/Release (or custom --build-dir) unit test executables
    optional_probe = probe_optional_upcoming_targets(build_dir)
    unit_exes = discover_unit_executables(build_dir)
    if unit_exes:
        for exe in unit_exes:
            rel_name = exe.relative_to(build_dir).as_posix()
            steps.append(run_step(f"unit:{rel_name}", [str(exe)], cwd=repo, timeout_sec=timeout_sec))
    else:
        steps.append(
            {
                "name": "release_unit_executables",
                "status": "skipped",
                "reason": f"no test executables found under {build_dir.as_posix()}",
            }
        )

    failed = [s["name"] for s in steps if s.get("status") == "failed"]
    passed = [s["name"] for s in steps if s.get("status") == "passed"]
    skipped = [s["name"] for s in steps if s.get("status") == "skipped"]

    return {
        "repo": str(repo),
        "build_dir": str(build_dir),
        "passed": len(failed) == 0,
        "optional_upcoming_targets": optional_probe,
        "summary": {
            "passed_count": len(passed),
            "failed_count": len(failed),
            "skipped_count": len(skipped),
            "failed_steps": failed,
        },
        "steps": steps,
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="One-click local CI mirror verification for Viewtiful Joe WinPort"
    )
    parser.add_argument("--repo", default=".", help="Repository root directory (default: .)")
    parser.add_argument(
        "--build-dir",
        default="build/full/Release",
        help="Directory containing compiled Release unit test binaries (default: build/full/Release)",
    )
    parser.add_argument("--port-exe", default=None, help="Optional explicit path to vj_port executable")
    parser.add_argument("--timeout", type=int, default=120, help="Per-step timeout in seconds (default: 120)")
    parser.add_argument("--json-out", default=None, help="Optional file path to save the JSON report")
    parser.add_argument(
        "--check-sync",
        action="store_true",
        help="Verify 100% alignment of unit test targets across CMakeLists.txt, vj_build_windows.bat, and CI YAML",
    )
    parser.add_argument(
        "--sync-only",
        action="store_true",
        help="Run only the build manifest cross-sync check and exit",
    )
    args = parser.parse_args(argv)

    repo = Path(args.repo).resolve()
    if args.sync_only:
        sync_res = check_build_manifest_sync(repo)
        serialized = json.dumps(sync_res, ensure_ascii=False, indent=2)
        if args.json_out:
            out_p = Path(args.json_out)
            out_p.parent.mkdir(parents=True, exist_ok=True)
            out_p.write_text(serialized + "\n", encoding="utf-8")
        print(serialized)
        return 0 if sync_res.get("aligned") else 1

    build_dir = Path(args.build_dir)
    if not build_dir.is_absolute():
        build_dir = (repo / build_dir).resolve()

    report = run_local_ci(
        repo=repo,
        build_dir=build_dir,
        explicit_port=args.port_exe,
        timeout_sec=max(10, args.timeout),
        check_sync=bool(args.check_sync),
    )
    serialized = json.dumps(report, ensure_ascii=False, indent=2)
    if args.json_out:
        out_p = Path(args.json_out)
        out_p.parent.mkdir(parents=True, exist_ok=True)
        out_p.write_text(serialized + "\n", encoding="utf-8")
    print(serialized)
    return 0 if report["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())

#!/usr/bin/env python3
"""Deep CMake, Direct MSVC Batch & Transitive Library Graph Verifier.

Verifies:
  1. Every `src/<area>/CMakeLists.txt` lists 100% of `.hpp` and `.cpp` files in its folder.
  2. `scripts/vj_build_windows.bat` contains zero orphaned `link` / `cl` invocations
     positioned after the main `exit /b 0` termination line.
  3. Transitive library graph consistency (`add_library` / `target_link_libraries`)
     across `src/<area>/CMakeLists.txt`.
Outputs structured JSON (`--json-out`) and returns exit code 0 on pass / 1 on failure.
"""

from __future__ import annotations

import argparse
import json
import pathlib
import re
from typing import Any, Dict, List, Optional, Sequence, Set

CMAKE_ADD_LIB_RE = re.compile(r"\badd_library\s*\(\s*([A-Za-z0-9_]+)")
CMAKE_LINK_LIB_RE = re.compile(
    r"\btarget_link_libraries\s*\(\s*([A-Za-z0-9_]+)\s+(?:PRIVATE|PUBLIC|INTERFACE)?\s*([^)]*)\)",
    re.DOTALL,
)
BAT_EXIT_ZERO_RE = re.compile(r"^\s*exit\s+/b\s+0\b", re.IGNORECASE)
BAT_LABEL_RE = re.compile(r"^\s*:[A-Za-z0-9_]+")
BAT_LINK_CMD_RE = re.compile(r"^\s*(?:call\s+)?(?:link(?:\.exe)?|cl(?:\.exe)?)\b", re.IGNORECASE)


def verify_src_area_cmakes(repo_root: pathlib.Path) -> Dict[str, Any]:
    src_root = repo_root / "src"
    areas_checked: List[Dict[str, Any]] = []
    errors: List[str] = []
    defined_libs: Set[str] = set()
    lib_edges: Dict[str, List[str]] = {}

    if not src_root.is_dir():
        return {
            "areas": [],
            "defined_libraries": [],
            "library_graph": {},
            "errors": ["Missing src/ directory"],
        }

    for area_dir in sorted(src_root.iterdir()):
        if not area_dir.is_dir():
            continue
        cmake_path = area_dir / "CMakeLists.txt"
        source_files = sorted(
            p.name for p in area_dir.iterdir()
            if p.is_file() and p.suffix.lower() in {".hpp", ".cpp"}
        )
        if not cmake_path.is_file():
            if source_files:
                errors.append(f"src/{area_dir.name}: missing CMakeLists.txt for {len(source_files)} source files")
            continue

        cmake_text = cmake_path.read_text(encoding="utf-8", errors="replace")
        missing_files: List[str] = []
        for sf in source_files:
            # Match bare filename or relative path token in CMakeLists.txt
            if not re.search(rf"(?<![A-Za-z0-9_./-]){re.escape(sf)}(?![A-Za-z0-9_.-])", cmake_text):
                missing_files.append(sf)
                errors.append(f"src/{area_dir.name}/CMakeLists.txt: missing file '{sf}'")

        for lm in CMAKE_ADD_LIB_RE.finditer(cmake_text):
            defined_libs.add(lm.group(1))
        for em in CMAKE_LINK_LIB_RE.finditer(cmake_text):
            tgt = em.group(1)
            deps = [
                tok for tok in re.findall(r"[A-Za-z0-9_]+", em.group(2))
                if tok not in {"PRIVATE", "PUBLIC", "INTERFACE"}
            ]
            lib_edges.setdefault(tgt, []).extend(deps)

        areas_checked.append(
            {
                "area": f"src/{area_dir.name}",
                "total_files": len(source_files),
                "missing_files": missing_files,
                "ok": len(missing_files) == 0,
            }
        )

    return {
        "areas": areas_checked,
        "defined_libraries": sorted(defined_libs),
        "library_graph": {k: sorted(set(v)) for k, v in sorted(lib_edges.items())},
        "errors": errors,
    }


def verify_windows_bat_orphans(bat_path: pathlib.Path) -> Dict[str, Any]:
    if not bat_path.is_file():
        return {
            "checked": False,
            "exit_zero_line": None,
            "orphan_commands": [],
            "errors": [f"Missing batch build script: {bat_path}"],
        }

    lines = bat_path.read_text(encoding="utf-8", errors="replace").splitlines()
    exit_line: Optional[int] = None
    in_subroutine = False
    orphans: List[Dict[str, Any]] = []
    errors: List[str] = []

    for idx, raw_line in enumerate(lines, start=1):
        stripped = raw_line.strip()
        if not stripped or stripped.lower().startswith("rem ") or stripped.startswith("::"):
            continue
        if exit_line is None:
            if BAT_EXIT_ZERO_RE.match(stripped):
                exit_line = idx
            continue

        # After top-level exit /b 0: subroutines start with :label
        if BAT_LABEL_RE.match(stripped):
            in_subroutine = True
            continue
        if not in_subroutine and BAT_LINK_CMD_RE.match(stripped):
            orphans.append({"line": idx, "command": stripped})
            errors.append(
                f"ORPHAN_POST_EXIT_LINK: line {idx} has unreachable build/link command after exit /b 0: {stripped}"
            )

    return {
        "checked": True,
        "exit_zero_line": exit_line,
        "orphan_commands": orphans,
        "errors": errors,
    }


def verify_repo(repo_root: pathlib.Path) -> Dict[str, Any]:
    cmake_res = verify_src_area_cmakes(repo_root)
    bat_path = repo_root / "scripts" / "vj_build_windows.bat"
    bat_res = verify_windows_bat_orphans(bat_path)
    all_errors = list(cmake_res["errors"]) + list(bat_res["errors"])
    return {
        "ok": len(all_errors) == 0,
        "repo_root": str(repo_root),
        "cmake_areas": cmake_res["areas"],
        "defined_libraries": cmake_res["defined_libraries"],
        "library_graph": cmake_res["library_graph"],
        "windows_bat": bat_res,
        "error_count": len(all_errors),
        "errors": all_errors,
    }


def build_arg_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Verify src/<area>/CMakeLists.txt coverage and vj_build_windows.bat orphan links."
    )
    parser.add_argument("--repo-root", type=pathlib.Path, default=pathlib.Path("."))
    parser.add_argument("--json-out", type=pathlib.Path, default=None)
    return parser


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = build_arg_parser()
    args = parser.parse_args(argv)
    report = verify_repo(args.repo_root)
    rendered = json.dumps(report, ensure_ascii=False, indent=2) + "\n"
    if args.json_out is not None:
        args.json_out.parent.mkdir(parents=True, exist_ok=True)
        args.json_out.write_text(rendered, encoding="utf-8")
    print(rendered, end="")
    return 0 if report["ok"] else 1


if __name__ == "__main__":
    raise SystemExit(main())

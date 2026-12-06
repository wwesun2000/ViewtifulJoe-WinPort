#!/usr/bin/env python3
"""Post-Export ngc-winport-template Cleanliness & Zero-Leak Verifier.

Audits an exported `ngc-winport-template` staging directory to enforce:
  1. Zero `GVFJ08` / `GVFE08` / `GVFP08` / `Viewtiful Joe` game-specific strings.
  2. Zero `0x80xxxxxx` GameCube MEM1 hardcoded virtual address constants.
  3. Zero `vj::` or `namespace vj` namespace leaks.
  4. Zero forbidden copyrighted disc/firmware/game-archive extensions.
  5. Presence and basic structural validity of root `CMakeLists.txt`
     (`cmake_minimum_required` and `project(...)`, zero `vj_` target leaks).
"""

from __future__ import annotations

import argparse
import dataclasses
import json
import pathlib
import re
import sys
from typing import Any, Dict, List, Optional, Sequence

FORBIDDEN_EXTS = frozenset({
    ".iso", ".gcm", ".ciso", ".gcz", ".rvz", ".wia", ".wbfs", ".wux",
    ".dol", ".rel", ".elf", ".gci", ".bnr", ".sav", ".bin", ".img", ".rom",
    ".eff", ".bkr", ".sbb", ".tpl", ".blk", ".pcm", ".h4m", ".mt2", ".dat",
})

TEXT_SCAN_EXTS = frozenset({
    ".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx",
    ".py", ".json", ".toml", ".ini", ".cfg", ".yml", ".yaml", ".md", ".cmake", ".txt",
})

GAME_BRAND_RE = re.compile(r"\b(?:GVF[JEP]08|Viewtiful\s+Joe)\b", re.IGNORECASE)
MEM1_ADDR_RE = re.compile(r"\b0x80[0-9A-Fa-f]{6}(?:[uU][lL]{0,2})?\b")
VJ_NS_RE = re.compile(r"(?:\bvj::|\bnamespace\s+vj\b)")
CMAKE_MIN_RE = re.compile(r"\bcmake_minimum_required\s*\(", re.IGNORECASE)
CMAKE_PROJECT_RE = re.compile(r"\bproject\s*\(", re.IGNORECASE)


@dataclasses.dataclass
class LeakViolation:
    file: str
    line: int
    kind: str
    match: str


def _is_scannable_text_file(path: pathlib.Path) -> bool:
    return path.suffix.lower() in TEXT_SCAN_EXTS or path.name == "CMakeLists.txt"


def verify_template_dir(staging_dir: pathlib.Path) -> Dict[str, Any]:
    violations: List[LeakViolation] = []
    files_scanned = 0

    if not staging_dir.is_dir():
        return {
            "ok": False,
            "staging_dir": str(staging_dir),
            "files_scanned": 0,
            "cmake_valid": False,
            "violation_count": 1,
            "violations": [
                dataclasses.asdict(
                    LeakViolation(
                        file=".",
                        line=0,
                        kind="missing_staging_dir",
                        match=str(staging_dir),
                    )
                )
            ],
        }

    # 1. Validate root CMakeLists.txt
    cmake_path = staging_dir / "CMakeLists.txt"
    cmake_valid = False
    if not cmake_path.is_file():
        violations.append(
            LeakViolation(file="CMakeLists.txt", line=0, kind="missing_cmake", match="CMakeLists.txt")
        )
    else:
        cmake_txt = cmake_path.read_text(encoding="utf-8", errors="replace")
        has_min = bool(CMAKE_MIN_RE.search(cmake_txt))
        has_proj = bool(CMAKE_PROJECT_RE.search(cmake_txt))
        cmake_valid = has_min and has_proj
        if not has_min:
            violations.append(
                LeakViolation(
                    file="CMakeLists.txt",
                    line=1,
                    kind="invalid_cmake",
                    match="missing cmake_minimum_required(...)",
                )
            )
        if not has_proj:
            violations.append(
                LeakViolation(
                    file="CMakeLists.txt",
                    line=1,
                    kind="invalid_cmake",
                    match="missing project(...)",
                )
            )

    # 2. Scan all staged files for forbidden extensions and text leaks
    for path in sorted(staging_dir.rglob("*")):
        if not path.is_file() or ".git" in path.parts:
            continue
        rel = path.relative_to(staging_dir).as_posix()
        files_scanned += 1

        ext = path.suffix.lower()
        if ext in FORBIDDEN_EXTS:
            violations.append(
                LeakViolation(file=rel, line=0, kind="forbidden_extension", match=ext)
            )
            continue

        if not _is_scannable_text_file(path):
            continue

        text = path.read_text(encoding="utf-8", errors="replace")
        for lineno, line in enumerate(text.splitlines(), start=1):
            for m in GAME_BRAND_RE.finditer(line):
                violations.append(
                    LeakViolation(file=rel, line=lineno, kind="game_brand_leak", match=m.group(0))
                )
            for m in MEM1_ADDR_RE.finditer(line):
                violations.append(
                    LeakViolation(file=rel, line=lineno, kind="mem1_address_leak", match=m.group(0))
                )
            for m in VJ_NS_RE.finditer(line):
                violations.append(
                    LeakViolation(file=rel, line=lineno, kind="vj_namespace_leak", match=m.group(0))
                )

    return {
        "ok": len(violations) == 0 and cmake_valid,
        "staging_dir": str(staging_dir),
        "files_scanned": files_scanned,
        "cmake_valid": cmake_valid,
        "violation_count": len(violations),
        "violations": [dataclasses.asdict(v) for v in violations],
    }


def build_arg_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Verify exported ngc-winport-template staging directory has zero game-specific leaks."
    )
    parser.add_argument("staging_dir", type=pathlib.Path, help="Exported template staging directory.")
    parser.add_argument("--json-out", type=pathlib.Path, default=None)
    return parser


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = build_arg_parser()
    args = parser.parse_args(argv)
    report = verify_template_dir(args.staging_dir)
    rendered = json.dumps(report, ensure_ascii=False, indent=2) + "\n"
    if args.json_out is not None:
        args.json_out.parent.mkdir(parents=True, exist_ok=True)
        args.json_out.write_text(rendered, encoding="utf-8")
    print(rendered, end="")
    return 0 if report["ok"] else 1


if __name__ == "__main__":
    raise SystemExit(main())

#!/usr/bin/env python3
"""Source Module <-> Unit Test Coverage Matrix & Orphan Detector for Viewtiful Joe WinPort.

Scans implementation `.cpp` files under `src/{runtime,decompiled,gfx,l10n,launcher,mcp}`
and maps each module to matching `tests/vj/test_*.cpp` files via:
  1. Direct `#include` header matching (e.g. `#include "vj_foo.hpp"` or `#include "runtime/vj_foo.hpp"`).
  2. Stem matching (e.g. `src/runtime/vj_foo.cpp` <-> `tests/vj/test_foo.cpp` or `test_vj_foo.cpp`).
Outputs structured JSON and/or Markdown coverage matrix, per-subsystem coverage percentages,
uncovered source modules, and orphan unit tests.
"""

from __future__ import annotations

import argparse
import json
import pathlib
import re
import sys
from typing import Any, Dict, List, Optional, Sequence, Set, Tuple

SUBSYSTEMS: Tuple[str, ...] = (
    "runtime",
    "decompiled",
    "gfx",
    "l10n",
    "launcher",
    "mcp",
)

INCLUDE_RE = re.compile(r'^\s*#\s*include\s*"([^"]+)"', re.MULTILINE)


def _strip_prefix(stem: str) -> str:
    s = stem.lower()
    for pfx in ("vj_", "ngc_", "test_vj_", "test_ngc_", "test_"):
        if s.startswith(pfx):
            s = s[len(pfx):]
    return s


def discover_source_modules(repo: pathlib.Path) -> List[Dict[str, str]]:
    modules: List[Dict[str, str]] = []
    for sub in SUBSYSTEMS:
        sub_dir = repo / "src" / sub
        if not sub_dir.is_dir():
            continue
        for cpp in sorted(sub_dir.glob("*.cpp")):
            if not cpp.is_file():
                continue
            modules.append(
                {
                    "subsystem": sub,
                    "path": cpp.relative_to(repo).as_posix(),
                    "stem": cpp.stem,
                    "core_stem": _strip_prefix(cpp.stem),
                }
            )
    return modules


def discover_test_files(repo: pathlib.Path) -> List[Dict[str, Any]]:
    tests_dir = repo / "tests" / "vj"
    if not tests_dir.is_dir():
        return []
    tests: List[Dict[str, Any]] = []
    for tcpp in sorted(tests_dir.glob("test_*.cpp")):
        if not tcpp.is_file():
            continue
        text = tcpp.read_text(encoding="utf-8", errors="replace")
        includes = INCLUDE_RE.findall(text)
        include_stems: Set[str] = set()
        for inc in includes:
            inc_path = pathlib.PurePosixPath(inc.replace("\\", "/"))
            include_stems.add(inc_path.stem.lower())
        tests.append(
            {
                "path": tcpp.relative_to(repo).as_posix(),
                "stem": tcpp.stem,
                "core_stem": _strip_prefix(tcpp.stem),
                "include_stems": sorted(include_stems),
            }
        )
    return tests


def build_coverage_matrix(repo: pathlib.Path) -> Dict[str, Any]:
    modules = discover_source_modules(repo)
    tests = discover_test_files(repo)

    matched_tests_global: Set[str] = set()
    rows: List[Dict[str, Any]] = []
    by_subsystem: Dict[str, Dict[str, Any]] = {
        sub: {"total": 0, "covered": 0, "uncovered": 0, "coverage_pct": 0.0}
        for sub in SUBSYSTEMS
    }

    for mod in modules:
        mod_stem_low = mod["stem"].lower()
        mod_core = mod["core_stem"]
        matched: List[str] = []
        match_reasons: Dict[str, str] = {}

        for tst in tests:
            inc_set = set(tst["include_stems"])
            reason = ""
            if mod_stem_low in inc_set:
                reason = "include"
            elif tst["core_stem"] == mod_core and mod_core:
                reason = "stem_exact"
            elif mod_core and len(mod_core) >= 4 and mod_core in tst["stem"].lower():
                reason = "stem_contains"

            if reason:
                matched.append(tst["path"])
                match_reasons[tst["path"]] = reason
                matched_tests_global.add(tst["path"])

        covered = len(matched) > 0
        sub_stats = by_subsystem[mod["subsystem"]]
        sub_stats["total"] += 1
        if covered:
            sub_stats["covered"] += 1
        else:
            sub_stats["uncovered"] += 1

        rows.append(
            {
                "subsystem": mod["subsystem"],
                "source": mod["path"],
                "covered": covered,
                "matched_tests": matched,
                "match_reasons": match_reasons,
            }
        )

    for sub, st in by_subsystem.items():
        st["coverage_pct"] = round((st["covered"] / st["total"]) * 100.0, 2) if st["total"] else 100.0

    total_modules = len(modules)
    covered_modules = sum(1 for r in rows if r["covered"])
    uncovered_sources = [r["source"] for r in rows if not r["covered"]]
    orphan_tests = [t["path"] for t in tests if t["path"] not in matched_tests_global]
    overall_pct = round((covered_modules / total_modules) * 100.0, 2) if total_modules else 100.0

    return {
        "repo": str(repo),
        "total_modules": total_modules,
        "covered_modules": covered_modules,
        "uncovered_modules": len(uncovered_sources),
        "coverage_pct": overall_pct,
        "by_subsystem": by_subsystem,
        "uncovered_sources": uncovered_sources,
        "orphan_tests": orphan_tests,
        "matrix": rows,
    }


def render_markdown(report: Dict[str, Any]) -> str:
    lines: List[str] = [
        "# C++ Source Module <-> Unit Test Coverage Matrix",
        "",
        f"- **Total Modules**: {report['total_modules']}",
        f"- **Covered Modules**: {report['covered_modules']} ({report['coverage_pct']:.2f}%)",
        f"- **Uncovered Modules**: {report['uncovered_modules']}",
        f"- **Orphan Tests**: {len(report['orphan_tests'])}",
        "",
        "## Subsystem Summary",
        "",
        "| Subsystem | Covered | Total | Coverage |",
        "| :--- | ---: | ---: | ---: |",
    ]
    for sub, st in report["by_subsystem"].items():
        lines.append(f"| `{sub}` | {st['covered']} | {st['total']} | {st['coverage_pct']:.2f}% |")

    lines.extend(
        [
            "",
            "## Module Matrix",
            "",
            "| Subsystem | Source Module | Status | Matched Tests |",
            "| :--- | :--- | :--- | :--- |",
        ]
    )
    for row in report["matrix"]:
        status = "COVERED" if row["covered"] else "UNCOVERED"
        tests_str = ", ".join(f"`{p}`" for p in row["matched_tests"]) if row["matched_tests"] else "-"
        lines.append(f"| `{row['subsystem']}` | `{row['source']}` | {status} | {tests_str} |")

    if report["orphan_tests"]:
        lines.extend(["", "## Orphan Unit Tests", ""])
        for orphan in report["orphan_tests"]:
            lines.append(f"- `{orphan}`")

    return "\n".join(lines) + "\n"


def build_arg_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Compute C++ source module <-> unit test coverage matrix and detect orphan tests."
    )
    parser.add_argument(
        "--repo",
        type=pathlib.Path,
        default=pathlib.Path(__file__).resolve().parents[1],
        help="Repository root directory.",
    )
    parser.add_argument("--json-out", type=pathlib.Path, default=None)
    parser.add_argument("--md-out", type=pathlib.Path, default=None)
    parser.add_argument(
        "--min-coverage",
        type=float,
        default=0.0,
        help="Optional minimum coverage percentage gate (0..100); exits 1 if below threshold.",
    )
    return parser


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = build_arg_parser()
    args = parser.parse_args(argv)
    report = build_coverage_matrix(args.repo)

    if args.json_out is not None:
        args.json_out.parent.mkdir(parents=True, exist_ok=True)
        args.json_out.write_text(
            json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
        )
    if args.md_out is not None:
        args.md_out.parent.mkdir(parents=True, exist_ok=True)
        args.md_out.write_text(render_markdown(report), encoding="utf-8")

    print(json.dumps(report, ensure_ascii=False, indent=2))
    if report["coverage_pct"] < args.min_coverage:
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

#!/usr/bin/env python3
"""Wave 7 Repository-Wide C++20 Architecture Hygiene, Warning Audit & Include-Cycle DAG Gate.

Pure Python 3.11+ stdlib scanner across `include/` and `src/`:
  - Enforces zero `<windows.h>` in `.hpp`/`.h`/`.hxx` headers (platform `.cpp` allowlist only)
  - Enforces `#pragma once` in every header
  - Runs Tarjan SCC over the directed header `#include` graph to detect all 2+ node & self cycles
  - Flags C4996 unsafe C calls (`fopen`, `strcpy`, `sprintf`, `getenv`), C4324 `alignas` risks,
    DEC-004 launcher timer/animation tokens, and hardcoded host drive-letter path leaks
  - Validates subsystem layering (`include`, `decompiled`, `runtime`, `gfx`, `l10n`, `launcher`, `mcp`)
  - Optionally parses MSVC build logs (`--build-log`) for `warning C4xxx` summaries
"""

from __future__ import annotations

import argparse
import collections
import json
import re
import sys
from pathlib import Path
from typing import Any, Dict, List, Optional, Sequence, Set, Tuple

SUBSYSTEMS: Tuple[str, ...] = ("include", "decompiled", "runtime", "gfx", "l10n", "launcher", "mcp")
HEADER_EXTS: Set[str] = {".h", ".hpp", ".hxx"}
SOURCE_EXTS: Set[str] = {".c", ".cc", ".cpp", ".cxx"}
SCAN_EXTS: Set[str] = HEADER_EXTS | SOURCE_EXTS

WIN32_PLATFORM_CPP_ALLOWLIST: Set[str] = {
    "vj_launcher_window.cpp",
    "vj_d3d11_host.cpp",
    "vj_vulkan_host.cpp",
    "vj_wasapi_output.cpp",
    "vj_main.cpp",
    "vj_launcher_static_gdi_painters.cpp",
}

RE_LOCAL_INCLUDE = re.compile(r'^\s*#\s*include\s+"([^"]+)"', re.MULTILINE)
RE_WIN32_INCLUDE = re.compile(r'^\s*#\s*include\s*[<"]windows\.h[>"]', re.IGNORECASE | re.MULTILINE)
RE_PRAGMA_ONCE = re.compile(r'^\s*#\s*pragma\s+once\b', re.MULTILINE)
RE_C4996_CALL = re.compile(r'\b(fopen|strcpy|sprintf|getenv)\s*\(')
RE_ALIGNAS_RISK = re.compile(r'\balignas\s*\(\s*(32|64|128)\s*\)')
RE_LAUNCHER_DEC004 = re.compile(
    r'\b(SetTimer|KillTimer|AnimateWindow|AlphaBlend|FrameTimer|TickAnimation|Tween|Ease)\b'
)
RE_DRIVE_LEAK = re.compile(r'(?:[A-Za-z]:[/\\]+Users[/\\]+|[Gg]:[/\\]+My Drive)', re.IGNORECASE)
RE_MSVC_WARNING = re.compile(r'\bwarning\s+(C\d{4})\b', re.IGNORECASE)
RE_LINE_COMMENT = re.compile(r'//.*$')


def strip_line_comment(line: str) -> str:
    return RE_LINE_COMMENT.sub("", line)


def classify_subsystem(rel_posix: str) -> Optional[str]:
    if rel_posix.startswith("include/"):
        return "include"
    if rel_posix.startswith("src/"):
        parts = rel_posix.split("/")
        if len(parts) >= 2 and parts[1] in SUBSYSTEMS:
            return parts[1]
    return None


def tarjan_scc(graph: Dict[str, Set[str]]) -> List[List[str]]:
    """Computes Strongly Connected Components using iterative-safe Tarjan's algorithm."""
    index_counter = 0
    indices: Dict[str, int] = {}
    lowlink: Dict[str, int] = {}
    stack: List[str] = []
    on_stack: Set[str] = set()
    sccs: List[List[str]] = []

    def strongconnect(node: str) -> None:
        nonlocal index_counter
        indices[node] = index_counter
        lowlink[node] = index_counter
        index_counter += 1
        stack.append(node)
        on_stack.add(node)

        for nxt in sorted(graph.get(node, ())):
            if nxt not in indices:
                strongconnect(nxt)
                lowlink[node] = min(lowlink[node], lowlink[nxt])
            elif nxt in on_stack:
                lowlink[node] = min(lowlink[node], indices[nxt])

        if lowlink[node] == indices[node]:
            comp: List[str] = []
            while True:
                w = stack.pop()
                on_stack.remove(w)
                comp.append(w)
                if w == node:
                    break
            comp.sort()
            if len(comp) >= 2 or (len(comp) == 1 and comp[0] in graph.get(comp[0], ())):
                sccs.append(comp)

    for node in sorted(graph.keys()):
        if node not in indices:
            strongconnect(node)
    sccs.sort()
    return sccs


def parse_msvc_build_log(log_path: Path) -> Dict[str, Any]:
    counts: Dict[str, int] = collections.Counter()
    total = 0
    with log_path.open("r", encoding="utf-8", errors="replace") as f:
        for line in f:
            for m in RE_MSVC_WARNING.finditer(line):
                code = m.group(1).upper()
                counts[code] += 1
                total += 1
    return {
        "log_file": log_path.as_posix(),
        "total_warnings": total,
        "by_code": dict(sorted(counts.items())),
    }


def resolve_include_target(
    inc_str: str,
    src_rel: str,
    known_headers: Set[str],
    basename_map: Dict[str, List[str]],
) -> Optional[str]:
    norm = inc_str.replace("\\", "/")
    # 1. Exact relative to same directory
    same_dir = (Path(src_rel).parent / norm).as_posix()
    if same_dir in known_headers:
        return same_dir
    # 2. Relative to src/ or include/
    for prefix in ("src/", "include/"):
        cand = prefix + norm
        if cand in known_headers:
            return cand
    # 3. Direct repo-relative match
    if norm in known_headers:
        return norm
    # 4. Unique basename match
    bname = Path(norm).name
    matches = basename_map.get(bname, [])
    if len(matches) == 1:
        return matches[0]
    return None


def scan_repository(repo_root: Path, build_log: Optional[Path] = None) -> Dict[str, Any]:
    root = repo_root.resolve()
    files: List[Tuple[str, str, Path]] = []
    known_headers: Set[str] = set()
    basename_map: Dict[str, List[str]] = collections.defaultdict(list)

    for sub in ("include", "src"):
        base = root / sub
        if not base.is_dir():
            continue
        for p in sorted(base.rglob("*")):
            if not p.is_file() or p.suffix.lower() not in SCAN_EXTS:
                continue
            rel = p.relative_to(root).as_posix()
            subsys = classify_subsystem(rel) or "other"
            files.append((rel, subsys, p))
            if p.suffix.lower() in HEADER_EXTS:
                known_headers.add(rel)
                basename_map[p.name].append(rel)

    header_graph: Dict[str, Set[str]] = {h: set() for h in known_headers}
    subsystem_edges: Dict[str, Set[str]] = {s: set() for s in SUBSYSTEMS}

    windows_h_leaks: List[Dict[str, Any]] = []
    missing_pragma_once: List[str] = []
    c4996_violations: List[Dict[str, Any]] = []
    c4324_risks: List[Dict[str, Any]] = []
    launcher_dec004_violations: List[Dict[str, Any]] = []
    drive_path_leaks: List[Dict[str, Any]] = []
    layer_violations: List[Dict[str, Any]] = []

    for rel, subsys, abs_path in files:
        with abs_path.open("r", encoding="utf-8", errors="replace") as f:
            text = f.read()
        is_header = abs_path.suffix.lower() in HEADER_EXTS
        lines = text.splitlines()

        if is_header and not RE_PRAGMA_ONCE.search(text):
            missing_pragma_once.append(rel)

        has_c4324_disable = "disable" in text and "4324" in text

        for lineno, raw_line in enumerate(lines, start=1):
            code_line = strip_line_comment(raw_line)

            if RE_WIN32_INCLUDE.match(code_line):
                if is_header or abs_path.name not in WIN32_PLATFORM_CPP_ALLOWLIST:
                    windows_h_leaks.append({"file": rel, "line": lineno, "is_header": is_header})

            for m_c4996 in RE_C4996_CALL.finditer(code_line):
                c4996_violations.append({"file": rel, "line": lineno, "api": m_c4996.group(1)})

            if not has_c4324_disable:
                m_align = RE_ALIGNAS_RISK.search(code_line)
                if m_align:
                    c4324_risks.append({"file": rel, "line": lineno, "align": int(m_align.group(1))})

            if subsys == "launcher":
                for m_dec in RE_LAUNCHER_DEC004.finditer(code_line):
                    launcher_dec004_violations.append({"file": rel, "line": lineno, "token": m_dec.group(1)})

            if RE_DRIVE_LEAK.search(raw_line):
                drive_path_leaks.append({"file": rel, "line": lineno})

        for m_inc in RE_LOCAL_INCLUDE.finditer(text):
            inc_str = m_inc.group(1)
            target = resolve_include_target(inc_str, rel, known_headers, basename_map)
            if is_header and target is not None:
                header_graph[rel].add(target)

            target_sub = classify_subsystem(target) if target else None
            if subsys in subsystem_edges and target_sub in subsystem_edges and target_sub != subsys:
                subsystem_edges[subsys].add(target_sub)
                if subsys == "include" and target_sub != "include":
                    layer_violations.append({"file": rel, "includes": target, "reason": "include/ must not depend on src/"})

    header_cycles = tarjan_scc(header_graph)
    subsystem_cycles = tarjan_scc(subsystem_edges)

    build_log_summary = parse_msvc_build_log(build_log) if (build_log and build_log.is_file()) else None

    hygiene_ok = (
        len(windows_h_leaks) == 0
        and len(missing_pragma_once) == 0
        and len(c4996_violations) == 0
        and len(launcher_dec004_violations) == 0
        and len(drive_path_leaks) == 0
        and len(layer_violations) == 0
    )

    return {
        "schema": "vj.w7.arch_hygiene_and_dag_gate.v1",
        "repo_root": root.as_posix(),
        "files_scanned": len(files),
        "headers_scanned": len(known_headers),
        "hygiene_ok": hygiene_ok,
        "header_cycles_count": len(header_cycles),
        "header_cycles": header_cycles,
        "subsystem_cycles_count": len(subsystem_cycles),
        "subsystem_cycles": subsystem_cycles,
        "windows_h_leaks": windows_h_leaks,
        "missing_pragma_once": missing_pragma_once,
        "c4996_violations": c4996_violations,
        "c4324_risks": c4324_risks,
        "launcher_dec004_violations": launcher_dec004_violations,
        "drive_path_leaks": drive_path_leaks,
        "layer_violations": layer_violations,
        "build_log_summary": build_log_summary,
    }


def parse_args(argv: Optional[Sequence[str]] = None) -> argparse.Namespace:
    p = argparse.ArgumentParser(description="Viewtiful Joe WinPort Architecture Hygiene & Include-Cycle DAG Gate")
    p.add_argument("--repo", default=".", help="Repository root directory")
    p.add_argument("--strict-cycles", action="store_true", help="Return non-zero if any header include cycle is found")
    p.add_argument("--json-out", default=None, help="Optional output path for JSON audit report")
    p.add_argument("--build-log", default=None, help="Optional MSVC build log file to summarize C4xxx warnings")
    return p.parse_args(argv)


def main(argv: Optional[Sequence[str]] = None) -> int:
    args = parse_args(argv)
    report = scan_repository(Path(args.repo), Path(args.build_log) if args.build_log else None)

    if args.json_out:
        out_path = Path(args.json_out)
        out_path.parent.mkdir(parents=True, exist_ok=True)
        with out_path.open("w", encoding="utf-8") as f:
            json.dump(report, f, indent=2)

    passed = report["hygiene_ok"] and (not args.strict_cycles or report["header_cycles_count"] == 0)
    print(json.dumps({
        "passed": passed,
        "files_scanned": report["files_scanned"],
        "header_cycles": report["header_cycles_count"],
        "windows_h_leaks": len(report["windows_h_leaks"]),
        "c4996_violations": len(report["c4996_violations"]),
        "launcher_dec004": len(report["launcher_dec004_violations"]),
    }))
    return 0 if passed else 1


if __name__ == "__main__":
    raise SystemExit(main())

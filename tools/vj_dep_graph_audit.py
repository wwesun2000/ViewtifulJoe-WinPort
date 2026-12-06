#!/usr/bin/env python3
"""C++20 #include Architecture Layering, Cycle & <windows.h> Header Leak Auditor."""

from __future__ import annotations

import argparse
import collections
import json
import re
import sys
from pathlib import Path
from typing import Any, Dict, List, Set, Tuple

MODULES = ("include", "runtime", "gfx", "l10n", "launcher", "mcp", "decompiled")
SCAN_EXTS = {".h", ".hpp", ".hxx", ".c", ".cc", ".cpp", ".cxx"}
HEADER_EXTS = {".h", ".hpp", ".hxx"}

LOCAL_INC_RE = re.compile(r'^\s*#\s*include\s+"([^"]+)"', re.MULTILINE)
WIN32_INC_RE = re.compile(r'^\s*#\s*include\s*[<"]windows\.h[>"]', re.IGNORECASE | re.MULTILINE)


def classify_module(rel_posix: str) -> str | None:
    if rel_posix.startswith("include/"):
        return "include"
    if rel_posix.startswith("src/"):
        parts = rel_posix.split("/")
        if len(parts) >= 2 and parts[1] in MODULES:
            return parts[1]
    return None


def find_cycles(graph: Dict[str, Set[str]]) -> List[List[str]]:
    cycles: List[List[str]] = []
    seen_canonical: Set[Tuple[str, ...]] = set()
    nodes = sorted(graph.keys())

    def dfs(node: str, path: List[str], on_stack: Set[str]) -> None:
        for nxt in sorted(graph.get(node, ())):
            if nxt == node:
                continue
            if nxt in on_stack:
                idx = path.index(nxt)
                cyc = path[idx:] + [nxt]
                # Canonicalize cycle rotation to avoid duplicates
                body = cyc[:-1]
                min_i = body.index(min(body))
                canon = tuple(body[min_i:] + body[:min_i])
                if canon not in seen_canonical:
                    seen_canonical.add(canon)
                    cycles.append(list(canon) + [canon[0]])
            elif nxt not in path:
                path.append(nxt)
                on_stack.add(nxt)
                dfs(nxt, path, on_stack)
                on_stack.remove(nxt)
                path.pop()

    for start in nodes:
        dfs(start, [start], {start})
    return cycles


def audit_repo(repo_root: Path) -> Dict[str, Any]:
    root = repo_root.resolve()
    files: List[Tuple[str, str, Path]] = []  # (rel_posix, module, abs_path)
    basename_to_mod: Dict[str, str] = {}

    for sub in ("include", "src"):
        base = root / sub
        if not base.is_dir():
            continue
        for p in sorted(base.rglob("*")):
            if not p.is_file() or p.suffix.lower() not in SCAN_EXTS:
                continue
            rel = p.relative_to(root).as_posix()
            mod = classify_module(rel)
            if mod is None:
                continue
            files.append((rel, mod, p))
            if p.suffix.lower() in HEADER_EXTS:
                basename_to_mod[p.name] = mod

    mod_edges: Dict[str, Set[str]] = {m: set() for m in MODULES}
    fan_out: Dict[str, int] = {m: 0 for m in MODULES}
    fan_in: Dict[str, int] = {m: 0 for m in MODULES}
    windows_h_leaks: List[Dict[str, Any]] = []
    adapter_violations: List[str] = []

    for rel, mod, p in files:
        text = p.read_text(encoding="utf-8", errors="replace")

        # 1. Check <windows.h> leak in headers
        if p.suffix.lower() in HEADER_EXTS:
            for line_no, line in enumerate(text.splitlines(), start=1):
                if WIN32_INC_RE.match(line):
                    windows_h_leaks.append({"file": rel, "line": line_no, "module": mod})

        # 2. Parse local #include "..." edges
        for m in LOCAL_INC_RE.finditer(text):
            inc = m.group(1).replace("\\", "/")
            if rel == "include/ngc_game_adapter.hpp" and ("vj_" in inc or inc.startswith("decompiled/")):
                adapter_violations.append(f"include/ngc_game_adapter.hpp includes game-specific header '{inc}'")

            target_mod: str | None = None
            first_seg = inc.split("/")[0]
            if first_seg in MODULES:
                target_mod = first_seg
            else:
                bname = inc.split("/")[-1]
                target_mod = basename_to_mod.get(bname)

            if target_mod and target_mod != mod:
                mod_edges[mod].add(target_mod)

    for src_m, targets in mod_edges.items():
        fan_out[src_m] = len(targets)
        for dst_m in targets:
            fan_in[dst_m] += 1

    cycles = find_cycles(mod_edges)
    errors: List[str] = []
    for cyc in cycles:
        errors.append(f"Circular module dependency: {' -> '.join(cyc)}")
    for leak in windows_h_leaks:
        errors.append(f"Forbidden <windows.h> leak in header {leak['file']}:{leak['line']}")
    errors.extend(adapter_violations)

    return {
        "ok": len(errors) == 0,
        "repo_root": str(repo_root),
        "files_scanned": len(files),
        "module_edges": {k: sorted(v) for k, v in mod_edges.items()},
        "fan_in": fan_in,
        "fan_out": fan_out,
        "cycles": cycles,
        "windows_h_header_leaks": windows_h_leaks,
        "adapter_violations": adapter_violations,
        "errors": errors,
    }


def main(argv: List[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Audit C++20 #include layering, cycles, and <windows.h> header leaks.")
    parser.add_argument("--repo-root", type=Path, default=Path("."), help="Repository root directory")
    parser.add_argument("--json-out", type=Path, default=None, help="Optional JSON output path")
    args = parser.parse_args(argv)

    rep = audit_repo(args.repo_root)
    rendered = json.dumps(rep, ensure_ascii=False, indent=2)
    if args.json_out is not None:
        args.json_out.parent.mkdir(parents=True, exist_ok=True)
        args.json_out.write_text(rendered + "\n", encoding="utf-8")
    else:
        print(rendered)
    return 0 if rep["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())

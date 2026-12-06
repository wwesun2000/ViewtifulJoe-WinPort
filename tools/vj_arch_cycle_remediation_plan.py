#!/usr/bin/env python3
"""
Header Layering Cycle Resolver & <windows.h> Leak Remediation Planner.

Inspects all `#include` cycles and `<windows.h>` header inclusions reported by
`tools/vj_dep_graph_audit.py` across `src/` and `include/`, computes minimal
header-split refactoring recommendations (forward declarations, interface
headers, PIMPL isolation), and emits deterministic JSON + Markdown reports.
"""

from __future__ import annotations

import argparse
import importlib.util
import json
import re
import sys
from pathlib import Path
from typing import Any, Dict, List, Optional, Set, Tuple

MODULES = ("include", "runtime", "gfx", "l10n", "launcher", "mcp", "decompiled")
SCAN_EXTS = {".h", ".hpp", ".hxx", ".c", ".cc", ".cpp", ".cxx"}
HEADER_EXTS = {".h", ".hpp", ".hxx"}

LOCAL_INC_RE = re.compile(r'^\s*#\s*include\s+"([^"]+)"', re.MULTILINE)
WIN32_INC_RE = re.compile(r'^\s*#\s*include\s*[<"]windows\.h[>"]', re.IGNORECASE | re.MULTILINE)


def _load_dep_graph_audit(repo_root: Path) -> Any:
    """Loads tools/vj_dep_graph_audit.py if present in repo_root or sibling tools/."""
    candidates = [
        repo_root / "tools" / "vj_dep_graph_audit.py",
        Path(__file__).resolve().parent / "vj_dep_graph_audit.py",
    ]
    for path in candidates:
        if path.is_file():
            spec = importlib.util.spec_from_file_location("vj_dep_graph_audit", path)
            if spec is not None and spec.loader is not None:
                mod = importlib.util.module_from_spec(spec)
                spec.loader.exec_module(mod)
                return mod
    return None


def classify_module(rel_posix: str) -> Optional[str]:
    if rel_posix.startswith("include/"):
        return "include"
    if rel_posix.startswith("src/"):
        parts = rel_posix.split("/")
        if len(parts) >= 2 and parts[1] in MODULES:
            return parts[1]
    return None


def _find_cycles(graph: Dict[str, Set[str]]) -> List[List[str]]:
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


def scan_file_include_graph(repo_root: Path) -> Dict[str, Any]:
    root = repo_root.resolve()
    files: List[Tuple[str, str, Path]] = []
    basename_to_rel: Dict[str, str] = {}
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
                basename_to_rel[p.name] = rel
                basename_to_mod[p.name] = mod

    file_edges: Dict[str, Set[str]] = {}
    mod_edges: Dict[str, Set[str]] = {m: set() for m in MODULES}
    mod_pair_files: Dict[Tuple[str, str], List[Dict[str, Any]]] = {}
    windows_h_leaks: List[Dict[str, Any]] = []

    for rel, mod, p in files:
        text = p.read_text(encoding="utf-8", errors="replace")
        is_header = p.suffix.lower() in HEADER_EXTS

        if is_header:
            for lineno, line in enumerate(text.splitlines(), start=1):
                if WIN32_INC_RE.match(line):
                    windows_h_leaks.append({
                        "file": rel,
                        "line": lineno,
                        "module": mod,
                        "raw_line": line.strip(),
                    })

        for lineno, line in enumerate(text.splitlines(), start=1):
            m = LOCAL_INC_RE.match(line)
            if not m:
                continue
            inc = m.group(1).replace("\\", "/")
            bname = inc.split("/")[-1]
            target_rel = basename_to_rel.get(bname)
            first_seg = inc.split("/")[0]
            target_mod = first_seg if first_seg in MODULES else basename_to_mod.get(bname)

            if is_header and target_rel and target_rel != rel:
                file_edges.setdefault(rel, set()).add(target_rel)

            if target_mod and target_mod != mod:
                mod_edges[mod].add(target_mod)
                mod_pair_files.setdefault((mod, target_mod), []).append({
                    "source_file": rel,
                    "target_include": inc,
                    "resolved_target": target_rel or inc,
                    "line": lineno,
                    "is_header": is_header,
                })

    return {
        "files_scanned": len(files),
        "file_edges": {k: sorted(v) for k, v in file_edges.items()},
        "file_cycles": _find_cycles(file_edges),
        "module_edges": {k: sorted(v) for k, v in mod_edges.items()},
        "module_cycles": _find_cycles(mod_edges),
        "mod_pair_files": mod_pair_files,
        "windows_h_leaks": windows_h_leaks,
    }


def _recommend_cycle_fix(
    cycle: List[str],
    mod_pair_files: Dict[Tuple[str, str], List[Dict[str, Any]]],
) -> Dict[str, Any]:
    """Selects the minimal-edge cut across a module cycle and proposes a concrete split."""
    best_edge: Optional[Tuple[str, str]] = None
    best_refs: List[Dict[str, Any]] = []
    for i in range(len(cycle) - 1):
        pair = (cycle[i], cycle[i + 1])
        refs = mod_pair_files.get(pair, [])
        if best_edge is None or len(refs) < len(best_refs):
            best_edge = pair
            best_refs = refs

    src_mod, dst_mod = best_edge if best_edge else (cycle[0], cycle[1])
    header_refs = [r for r in best_refs if r.get("is_header")]
    if len(header_refs) <= 1:
        strategy = "forward_declaration"
        action = (
            f"Replace header include from `{src_mod}` -> `{dst_mod}` with a forward declaration "
            f"and move the `#include` into the `.cpp` implementation file."
        )
    elif len(header_refs) <= 3:
        strategy = "interface_header_split"
        action = (
            f"Extract shared POD/enum types from `{dst_mod}` into a lightweight leaf header "
            f"(e.g., `include/ngc_{dst_mod}_types.hpp`) included by both `{src_mod}` and `{dst_mod}`."
        )
    else:
        strategy = "pimpl_isolation"
        action = (
            f"Isolate `{src_mod}` dependency on `{dst_mod}` behind a PIMPL `std::unique_ptr<Impl>` "
            f"or abstract interface header to eliminate transitive header coupling."
        )

    return {
        "cycle": cycle,
        "recommended_cut_edge": f"{src_mod} -> {dst_mod}",
        "affected_include_count": len(best_refs),
        "affected_files": best_refs,
        "strategy": strategy,
        "recommendation": action,
    }


def _recommend_windows_h_fix(leak: Dict[str, Any], repo_root: Path) -> Dict[str, Any]:
    rel = leak["file"]
    p = repo_root / rel
    text = p.read_text(encoding="utf-8", errors="replace") if p.is_file() else ""
    uses_hwnd = bool(re.search(r"\b(HWND|HINSTANCE|HMODULE|HDC)\b", text))
    uses_com = bool(re.search(r"\b(ID3D11\w*|IDXGI\w*|ComPtr|HRESULT)\b", text))

    if uses_com:
        strategy = "pimpl_isolation"
        action = (
            f"Move D3D11/DXGI COM members out of `{rel}` into a `.cpp`-only `Impl` struct "
            f"(PIMPL) so `<windows.h>` is never pulled into public headers."
        )
    elif uses_hwnd:
        strategy = "opaque_handle_forward_decl"
        action = (
            f"Replace `<windows.h>` in `{rel}` with opaque native handle typedefs (`void*` or "
            f"`struct HWND__*`) and include `<windows.h>` strictly inside the `.cpp` file."
        )
    else:
        strategy = "move_include_to_cpp"
        action = (
            f"Remove `#include <windows.h>` from `{rel}` (line {leak['line']}) and include it "
            f"only inside the corresponding `.cpp` translation unit with `WIN32_LEAN_AND_MEAN`."
        )

    return {
        "file": rel,
        "line": leak["line"],
        "module": leak["module"],
        "strategy": strategy,
        "recommendation": action,
    }


def build_remediation_plan(repo_root: Path) -> Dict[str, Any]:
    root = repo_root.resolve()
    dep_mod = _load_dep_graph_audit(root)
    dep_audit = dep_mod.audit_repo(root) if dep_mod is not None else None
    scan = scan_file_include_graph(root)

    module_cycles = dep_audit["cycles"] if dep_audit is not None else scan["module_cycles"]
    win_leaks = dep_audit["windows_h_header_leaks"] if dep_audit is not None else scan["windows_h_leaks"]
    adapter_violations = dep_audit["adapter_violations"] if dep_audit is not None else []

    cycle_plans = [_recommend_cycle_fix(cyc, scan["mod_pair_files"]) for cyc in module_cycles]
    file_cycle_plans = [
        {
            "cycle": cyc,
            "strategy": "forward_declaration",
            "recommendation": (
                f"Break direct header cycle `{cyc[0]}` -> `{cyc[1]}` via forward declarations "
                f"or a shared types header."
            ),
        }
        for cyc in scan["file_cycles"]
    ]
    win_plans = [_recommend_windows_h_fix(leak, root) for leak in win_leaks]

    clean = (
        len(module_cycles) == 0
        and len(scan["file_cycles"]) == 0
        and len(win_leaks) == 0
        and len(adapter_violations) == 0
    )

    return {
        "ok": clean,
        "repo_root": str(root),
        "dep_graph_audit_loaded": dep_mod is not None,
        "files_scanned": scan["files_scanned"],
        "module_cycle_count": len(module_cycles),
        "file_cycle_count": len(scan["file_cycles"]),
        "windows_h_leak_count": len(win_leaks),
        "adapter_violation_count": len(adapter_violations),
        "module_cycle_remediations": cycle_plans,
        "file_cycle_remediations": file_cycle_plans,
        "windows_h_remediations": win_plans,
        "adapter_violations": adapter_violations,
    }


def render_markdown_report(plan: Dict[str, Any]) -> str:
    lines: List[str] = [
        "# C++20 Header Layering Cycle & `<windows.h>` Remediation Report",
        "",
        f"- **Repository Root**: `{plan['repo_root']}`",
        f"- **Files Scanned**: `{plan['files_scanned']}`",
        f"- **Architecture Clean**: `{plan['ok']}`",
        f"- **Module Cycles**: `{plan['module_cycle_count']}`",
        f"- **File-Level Header Cycles**: `{plan['file_cycle_count']}`",
        f"- **`<windows.h>` Header Leaks**: `{plan['windows_h_leak_count']}`",
        "",
    ]

    if plan["module_cycle_remediations"]:
        lines.append("## Module Cycle Remediation Recommendations")
        lines.append("")
        for idx, item in enumerate(plan["module_cycle_remediations"], start=1):
            lines.append(f"{idx}. **Cycle**: `{' -> '.join(item['cycle'])}`")
            lines.append(f"   - **Minimal Cut Edge**: `{item['recommended_cut_edge']}` ({item['affected_include_count']} includes)")
            lines.append(f"   - **Strategy**: `{item['strategy']}`")
            lines.append(f"   - **Action**: {item['recommendation']}")
        lines.append("")

    if plan["file_cycle_remediations"]:
        lines.append("## File-Level Header Cycle Recommendations")
        lines.append("")
        for idx, item in enumerate(plan["file_cycle_remediations"], start=1):
            lines.append(f"{idx}. **Cycle**: `{' -> '.join(item['cycle'])}`")
            lines.append(f"   - **Strategy**: `{item['strategy']}`")
            lines.append(f"   - **Action**: {item['recommendation']}")
        lines.append("")

    if plan["windows_h_remediations"]:
        lines.append("## `<windows.h>` Header Leak Remediation Recommendations")
        lines.append("")
        for idx, item in enumerate(plan["windows_h_remediations"], start=1):
            lines.append(f"{idx}. **`{item['file']}:{item['line']}`** (`{item['module']}`)")
            lines.append(f"   - **Strategy**: `{item['strategy']}`")
            lines.append(f"   - **Action**: {item['recommendation']}")
        lines.append("")

    if plan["ok"]:
        lines.append("All scanned headers pass layering, cycle-freedom, and `<windows.h>` isolation checks.")
        lines.append("")

    return "\n".join(lines)


def main(argv: Optional[List[str]] = None) -> int:
    parser = argparse.ArgumentParser(
        description="Compute minimal header-split remediation plans for #include cycles and <windows.h> leaks."
    )
    parser.add_argument("--repo-root", type=Path, default=Path("."), help="Repository root directory")
    parser.add_argument("--json-out", type=Path, default=None, help="Optional JSON output path")
    parser.add_argument("--md-out", type=Path, default=None, help="Optional Markdown report output path")
    parser.add_argument("--strict", action="store_true", help="Exit 1 if any cycle or <windows.h> leak is detected")
    args = parser.parse_args(argv)

    plan = build_remediation_plan(args.repo_root)
    rendered_json = json.dumps(plan, ensure_ascii=False, indent=2)
    rendered_md = render_markdown_report(plan)

    if args.json_out is not None:
        args.json_out.parent.mkdir(parents=True, exist_ok=True)
        args.json_out.write_text(rendered_json + "\n", encoding="utf-8")
    else:
        print(rendered_json)

    if args.md_out is not None:
        args.md_out.parent.mkdir(parents=True, exist_ok=True)
        args.md_out.write_text(rendered_md, encoding="utf-8")

    if args.strict and not plan["ok"]:
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())

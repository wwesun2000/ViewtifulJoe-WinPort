#!/usr/bin/env python3
"""
Documentation & Manifest Consistency Auditor for Viewtiful Joe WinPort.
Validates across README.md, README.zh-CN.md, docs/*.md, and media/showcase/MANIFEST.md:
  1. Every relative Markdown link resolves to an existing file (ignoring planned
     media/showcase/raw/*.mp4 slots).
  2. Zero unfinished placeholder markers.
  3. Zero copyrighted extensions or hardcoded local Windows drive paths
     (unless annotated with 'ngc-audit: allow-drive-path').
  4. Consistent CLI flag coverage across README documentation
     (--launcher, --dump-launcher, --mcp-stdio, --headless, --aspect, --backend).
"""
from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path
from typing import Iterable

MD_LINK_RE = re.compile(r"!?\[[^\]]*\]\(([^)]+)\)")
TODO_RE = re.compile(r"\b(" + "TO" + "DO|" + "FIX" + "ME|" + "XX" + "X)" + r"\b")
DRIVE_PATH_RE = re.compile(r"(?<![A-Za-z0-9_])[A-Za-z]:(?:\\\\|[/\\])(?![\"'nrt`])")
DRIVE_PATH_ALLOW_MARKER = "ngc-audit: allow-drive-path"

FORBIDDEN_EXTS: frozenset[str] = frozenset({
    ".iso", ".gcm", ".ciso", ".gcz", ".rvz", ".wia", ".wbfs", ".wux",
    ".dol", ".rel", ".elf", ".gci", ".bnr", ".sav", ".bin", ".img", ".rom",
    ".eff", ".bkr", ".sbb", ".tpl", ".blk", ".pcm", ".h4m", ".mt2", ".dat",
})

EXPECTED_CLI_FLAGS: tuple[str, ...] = (
    "--launcher",
    "--dump-launcher",
    "--mcp-stdio",
    "--headless",
    "--aspect",
    "--backend",
)


def collect_doc_files(repo_root: Path) -> list[Path]:
    docs: list[Path] = []
    for name in ("README.md", "README.zh-CN.md"):
        p = repo_root / name
        if p.is_file():
            docs.append(p)
    docs_dir = repo_root / "docs"
    if docs_dir.is_dir():
        docs.extend(sorted(p for p in docs_dir.rglob("*.md") if p.is_file()))
    manifest = repo_root / "media" / "showcase" / "MANIFEST.md"
    if manifest.is_file():
        docs.append(manifest)
    return docs


def _is_planned_showcase_slot(rel_posix: str) -> bool:
    return rel_posix.startswith("media/showcase/raw/") and rel_posix.endswith(".mp4")


def _extract_link_target(raw_target: str) -> str:
    target = raw_target.strip()
    if target.startswith("<") and target.endswith(">"):
        target = target[1:-1].strip()
    if " " in target:
        target = target.split(" ", 1)[0].strip()
    if "#" in target:
        target = target.split("#", 1)[0].strip()
    if "?" in target:
        target = target.split("?", 1)[0].strip()
    return target


def audit_repo_docs(repo_root: Path, check_cli_flags: bool = True) -> dict:
    repo_root = repo_root.resolve()
    doc_files = collect_doc_files(repo_root)

    broken_links: list[dict] = []
    todo_hits: list[dict] = []
    drive_path_hits: list[dict] = []
    forbidden_ext_links: list[dict] = []
    readme_cli_coverage: dict[str, list[str]] = {}

    for doc_path in doc_files:
        rel_doc = doc_path.relative_to(repo_root).as_posix()
        text = doc_path.read_text(encoding="utf-8", errors="replace")

        for lineno, line in enumerate(text.splitlines(), start=1):
            for tm in TODO_RE.finditer(line):
                todo_hits.append({"file": rel_doc, "line": lineno, "marker": tm.group(1)})

            if DRIVE_PATH_ALLOW_MARKER not in line:
                dm = DRIVE_PATH_RE.search(line)
                if dm:
                    drive_path_hits.append({"file": rel_doc, "line": lineno, "match": dm.group(0)})

            for lm in MD_LINK_RE.finditer(line):
                raw_target = lm.group(1)
                target = _extract_link_target(raw_target)
                if not target or target.startswith(("http://", "https://", "mailto:", "#")):
                    continue

                resolved = (doc_path.parent / target).resolve()
                try:
                    rel_target = resolved.relative_to(repo_root).as_posix()
                except ValueError:
                    broken_links.append({
                        "file": rel_doc,
                        "line": lineno,
                        "target": target,
                        "reason": "escapes_repo_root",
                    })
                    continue

                if _is_planned_showcase_slot(rel_target):
                    continue

                if resolved.suffix.lower() in FORBIDDEN_EXTS:
                    forbidden_ext_links.append({
                        "file": rel_doc,
                        "line": lineno,
                        "target": target,
                    })

                if not resolved.exists():
                    broken_links.append({
                        "file": rel_doc,
                        "line": lineno,
                        "target": target,
                        "reason": "missing_target",
                    })

        if check_cli_flags and doc_path.name in ("README.md", "README.zh-CN.md"):
            missing_flags = [flag for flag in EXPECTED_CLI_FLAGS if flag not in text]
            readme_cli_coverage[rel_doc] = missing_flags

    cli_flag_errors: list[dict] = []
    for rel_doc, missing in readme_cli_coverage.items():
        if missing:
            cli_flag_errors.append({"file": rel_doc, "missing_cli_flags": missing})

    passed = (
        len(broken_links) == 0
        and len(todo_hits) == 0
        and len(drive_path_hits) == 0
        and len(forbidden_ext_links) == 0
        and len(cli_flag_errors) == 0
    )

    return {
        "repo": str(repo_root),
        "passed": passed,
        "docs_checked": [p.relative_to(repo_root).as_posix() for p in doc_files],
        "broken_links": broken_links,
        "todo_violations": todo_hits,
        "drive_path_violations": drive_path_hits,
        "forbidden_ext_links": forbidden_ext_links,
        "cli_flag_errors": cli_flag_errors,
    }


def main(argv: Iterable[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Audit documentation links, CLI flag consistency, and hygiene."
    )
    parser.add_argument("repo", nargs="?", default=".", help="Repository root directory")
    parser.add_argument("--no-cli-check", action="store_true", help="Skip README CLI flag check")
    parser.add_argument("--json-out", default=None, help="Optional JSON report output path")
    args = parser.parse_args(list(argv) if argv is not None else None)

    report = audit_repo_docs(Path(args.repo), check_cli_flags=not args.no_cli_check)
    serialized = json.dumps(report, ensure_ascii=False, indent=2) + "\n"
    if args.json_out:
        out_p = Path(args.json_out)
        out_p.parent.mkdir(parents=True, exist_ok=True)
        out_p.write_text(serialized, encoding="utf-8")
    else:
        print(serialized, end="")
    return 0 if report["passed"] else 1


if __name__ == "__main__":
    sys.exit(main())

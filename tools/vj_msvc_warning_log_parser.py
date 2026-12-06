#!/usr/bin/env python3
"""MSVC /W4 Build Log Warning, Link & CMake Target Analyzer for Viewtiful Joe WinPort.

Scans MSVC/MSBuild/Ninja compiler and linker logs for:
  - warning Cxxxx / warning Dxxxx / warning LNKxxxx
  - fatal error Cxxxx / error Cxxxx / error LNKxxxx
Outputs structured JSON with zero-warning gate status:
  ok, warning_count, error_count, by_code, top_files, diagnostics.
Exits 0 only when error_count == 0 and (warning_count == 0 or --allow-warnings).
"""

from __future__ import annotations

import argparse
import collections
import dataclasses
import json
import pathlib
import re
import sys
from typing import Any, Dict, List, Optional, Sequence

DIAG_RE = re.compile(
    r"^\s*(?P<file>.+?)(?:\((?P<line>\d+)(?:,(?P<col>\d+))?\))?\s*:\s*"
    r"(?P<severity>fatal error|error|warning)\s+"
    r"(?P<code>(?:C|D|LNK)\d{4})\s*:\s*(?P<message>.+?)\s*$",
    re.IGNORECASE,
)

LINK_BARE_RE = re.compile(
    r"^\s*(?P<file>[^\s:]+\.(?:obj|lib|exe|dll))?\s*:?\s*"
    r"(?P<severity>fatal error|error|warning)\s+"
    r"(?P<code>LNK\d{4})\s*:\s*(?P<message>.+?)\s*$",
    re.IGNORECASE,
)

CMAKE_TARGET_RE = re.compile(
    r"(?:Built target|Linking CXX (?:executable|static library))\s+([A-Za-z0-9_.\-/\\]+)"
)


@dataclasses.dataclass
class DiagnosticEntry:
    file: str
    line: int
    severity: str  # "warning" or "error"
    code: str
    message: str


def _normalize_file(raw: Optional[str]) -> str:
    if not raw:
        return "<linker>"
    cleaned = raw.strip().replace("\\", "/")
    return cleaned or "<linker>"


def parse_msvc_log_text(log_text: str) -> Dict[str, Any]:
    diagnostics: List[DiagnosticEntry] = []
    targets: List[str] = []
    seen_targets = set()

    for raw_line in log_text.splitlines():
        tmatch = CMAKE_TARGET_RE.search(raw_line)
        if tmatch:
            tgt = tmatch.group(1).strip()
            if tgt and tgt not in seen_targets:
                seen_targets.add(tgt)
                targets.append(tgt)

        m = DIAG_RE.match(raw_line)
        if m:
            sev_raw = m.group("severity").lower()
            sev = "warning" if sev_raw == "warning" else "error"
            code = m.group("code").upper()
            line_num = int(m.group("line")) if m.group("line") else 0
            diagnostics.append(
                DiagnosticEntry(
                    file=_normalize_file(m.group("file")),
                    line=line_num,
                    severity=sev,
                    code=code,
                    message=m.group("message").strip(),
                )
            )
            continue

        lm = LINK_BARE_RE.match(raw_line)
        if lm:
            sev_raw = lm.group("severity").lower()
            sev = "warning" if sev_raw == "warning" else "error"
            code = lm.group("code").upper()
            diagnostics.append(
                DiagnosticEntry(
                    file=_normalize_file(lm.group("file")),
                    line=0,
                    severity=sev,
                    code=code,
                    message=lm.group("message").strip(),
                )
            )

    warning_count = sum(1 for d in diagnostics if d.severity == "warning")
    error_count = sum(1 for d in diagnostics if d.severity == "error")

    by_code_counter: collections.Counter[str] = collections.Counter(d.code for d in diagnostics)
    file_counts: Dict[str, Dict[str, int]] = {}
    for d in diagnostics:
        bucket = file_counts.setdefault(d.file, {"warnings": 0, "errors": 0, "total": 0})
        if d.severity == "warning":
            bucket["warnings"] += 1
        else:
            bucket["errors"] += 1
        bucket["total"] += 1

    top_files = [
        {"file": fname, **counts}
        for fname, counts in sorted(
            file_counts.items(),
            key=lambda kv: (-kv[1]["errors"], -kv[1]["warnings"], kv[0]),
        )[:15]
    ]

    return {
        "ok": error_count == 0 and warning_count == 0,
        "warning_count": warning_count,
        "error_count": error_count,
        "by_code": dict(sorted(by_code_counter.items())),
        "top_files": top_files,
        "cmake_targets_seen": targets,
        "diagnostics": [dataclasses.asdict(d) for d in diagnostics],
    }


def parse_msvc_log_file(log_path: pathlib.Path) -> Dict[str, Any]:
    text = log_path.read_text(encoding="utf-8", errors="replace")
    report = parse_msvc_log_text(text)
    report["log_file"] = str(log_path)
    return report


def build_arg_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Parse MSVC /W4 build logs and enforce zero-warning/zero-error CI gate."
    )
    parser.add_argument("log_file", type=pathlib.Path, help="Path to MSVC/CMake build log file.")
    parser.add_argument(
        "--json-out",
        type=pathlib.Path,
        default=None,
        help="Optional path to write structured JSON summary.",
    )
    parser.add_argument(
        "--allow-warnings",
        action="store_true",
        help="Return exit code 0 if error_count == 0 even when warnings exist.",
    )
    return parser


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = build_arg_parser()
    args = parser.parse_args(argv)
    try:
        report = parse_msvc_log_file(args.log_file)
    except OSError as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 2

    if args.allow_warnings:
        report["ok"] = report["error_count"] == 0

    rendered = json.dumps(report, ensure_ascii=False, indent=2) + "\n"
    if args.json_out is not None:
        args.json_out.parent.mkdir(parents=True, exist_ok=True)
        args.json_out.write_text(rendered, encoding="utf-8")
    print(rendered, end="")

    return 0 if report["ok"] else 1


if __name__ == "__main__":
    raise SystemExit(main())

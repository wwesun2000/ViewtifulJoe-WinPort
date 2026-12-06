#!/usr/bin/env python3
"""
Documentation & Release Notes Linter for Viewtiful Joe (VjV9).

Pure Python 3.11+ standard library only.
Validates:
  - UTF-8 without BOM
  - Zero local Windows drive-letter paths or Unix home directory paths
  - Zero copyright/piracy asset links or forbidden disc extensions
  - Zero unresolved draft/stub marker tokens
  - Required bilingual (ZH + EN) headings present
"""
from __future__ import annotations

import argparse
import json
import re
from pathlib import Path
from typing import Any

_DRIVE_PATH_RE = re.compile(r"(?<![A-Za-z0-9_])[A-Za-z]:\\")
_UNIX_HOME_RE = re.compile(r"/(?:Users|home)/[A-Za-z0-9_.-]+")
_DRAFT_MARKERS = ("TO" + "DO", "FIX" + "ME", "PLACE" + "HOLDER")
_DRAFT_MARKER_RE = re.compile(r"\b(?:" + "|".join(_DRAFT_MARKERS) + r")\b")
_PIRACY_RE = re.compile(r"https?://[^\s]*(?:rom|iso|download|mega\.nz|mediafire)", re.IGNORECASE)

REQUIRED_HEADING_SUBSTRINGS: tuple[str, ...] = (
    "Quick Start",
    "快速上手",
    "Desktop Controls",
    "键位",
    "Graphics",
    "Verification Status",
)


def vj_v9_lint_markdown_doc(doc_path: Path) -> dict[str, Any]:
    violations: list[str] = []
    if not doc_path.is_file():
        return {"passed": False, "file": str(doc_path), "violations": ["File does not exist"]}

    raw = doc_path.read_bytes()
    if raw.startswith(b"\xef\xbb\xbf"):
        violations.append("UTF-8 BOM detected")
    text = raw.decode("utf-8")

    for idx, line in enumerate(text.splitlines(), 1):
        if _DRIVE_PATH_RE.search(line):
            violations.append(f"Local Windows drive path at line {idx}")
        if _UNIX_HOME_RE.search(line):
            violations.append(f"Local Unix home path at line {idx}")
        if _DRAFT_MARKER_RE.search(line):
            violations.append(f"Unresolved marker at line {idx}")
        if _PIRACY_RE.search(line):
            violations.append(f"Forbidden external ROM/ISO link at line {idx}")

    for req in REQUIRED_HEADING_SUBSTRINGS:
        if req not in text:
            violations.append(f"Missing required bilingual section/heading token: '{req}'")

    return {
        "passed": len(violations) == 0,
        "file": doc_path.name,
        "violations": violations,
    }


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Viewtiful Joe VjV9 Release Notes & Play Guide Linter")
    ap.add_argument("doc_path", type=Path)
    args = ap.parse_args(argv)
    res = vj_v9_lint_markdown_doc(args.doc_path)
    print(json.dumps(res, indent=2, ensure_ascii=False))
    return 0 if res["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())

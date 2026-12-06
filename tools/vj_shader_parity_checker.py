#!/usr/bin/env python3
"""HLSL / GLSL Shader Reserved-Keyword & 16-Byte UBO Alignment Auditor.

Scans C++ shader generator files (.hpp/.cpp/.h) and standalone shader files (.hlsl/.glsl) for:
  1. HLSL reserved identifiers (`pass`, `in`, `out`, `sample`) misused as variable or
     parameter names inside HLSL shader strings.
  2. Unbalanced `{` / `}` braces inside shader source strings.
  3. 16-byte `alignas(16)` constant/UBO struct packing verification (`sizeof % 16 == 0`).
"""

from __future__ import annotations

import argparse
import dataclasses
import json
import pathlib
import re
import sys
from typing import Any, Dict, List, Optional, Sequence, Tuple

RAW_STRING_RE = re.compile(r'R"([A-Za-z0-9_]*)\((.*?)\)\1"', re.DOTALL)
SHADER_SIGNATURE_RE = re.compile(
    r"\b(?:cbuffer|SV_Target|SV_Position|Texture2D|SamplerState|ps_main|vs_main|float4|layout\s*\()",
)
LINE_COMMENT_RE = re.compile(r"//[^\n]*")
BLOCK_COMMENT_RE = re.compile(r"/\*.*?\*/", re.DOTALL)

HLSL_DECL_RESERVED_RE = re.compile(
    r"\b(?:float[1-4](?:x[1-4])?|half[1-4]?|int[1-4]?|uint[1-4]?|bool[1-4]?|double[1-4]?|"
    r"[A-Z][A-Za-z0-9_]*(?:Input|Output|Vertex|Pixel|Data|Params))\s+"
    r"(?P<ident>pass|in|out|sample)\b(?=\s*[=,;)\[])"
)
HLSL_BARE_PASS_SAMPLE_RE = re.compile(r"(?<!\.)\b(?P<ident>pass|sample)\b(?!\s*\()")

ALIGN16_STRUCT_RE = re.compile(
    r"\bstruct\s+alignas\s*\(\s*16\s*\)\s+(?P<name>[A-Za-z_][A-Za-z0-9_]*)\s*\{(?P<body>[^}]*)\}\s*;",
    re.DOTALL,
)
FIELD_DECL_RE = re.compile(
    r"^\s*(?:const\s+)?(?P<type>float|double|uint32_t|int32_t|uint16_t|int16_t|uint8_t|int8_t|uint64_t|int64_t|int|unsigned\s+int|bool)\s+"
    r"(?P<name>[A-Za-z_][A-Za-z0-9_]*)(?P<dims>(?:\s*\[\s*\d+\s*\])*)\s*(?:=[^;]*)?;"
)
DIM_RE = re.compile(r"\[\s*(\d+)\s*\]")

TYPE_SIZES: Dict[str, int] = {
    "float": 4,
    "double": 8,
    "uint32_t": 4,
    "int32_t": 4,
    "int": 4,
    "unsigned int": 4,
    "uint16_t": 2,
    "int16_t": 2,
    "uint8_t": 1,
    "int8_t": 1,
    "bool": 1,
    "uint64_t": 8,
    "int64_t": 8,
}


@dataclasses.dataclass
class AuditIssue:
    file: str
    code: str
    severity: str
    message: str


def strip_comments(text: str) -> str:
    no_block = BLOCK_COMMENT_RE.sub("", text)
    return LINE_COMMENT_RE.sub("", no_block)


def check_shader_string(file_label: str, shader_src: str) -> List[AuditIssue]:
    issues: List[AuditIssue] = []
    cleaned = strip_comments(shader_src)

    depth = 0
    unbalanced = False
    for ch in cleaned:
        if ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth < 0:
                unbalanced = True
                break
    if unbalanced or depth != 0:
        issues.append(
            AuditIssue(
                file=file_label,
                code="UNBALANCED_BRACES",
                severity="ERROR",
                message=f"Unbalanced braces in shader source (final depth={depth}).",
            )
        )

    is_glsl = "#version" in cleaned
    if not is_glsl:
        seen_hits = set()
        for m in HLSL_DECL_RESERVED_RE.finditer(cleaned):
            ident = m.group("ident")
            if ident not in seen_hits:
                seen_hits.add(ident)
                issues.append(
                    AuditIssue(
                        file=file_label,
                        code="HLSL_RESERVED_IDENT",
                        severity="ERROR",
                        message=f"HLSL reserved keyword '{ident}' used as variable/parameter name.",
                    )
                )
        for m in HLSL_BARE_PASS_SAMPLE_RE.finditer(cleaned):
            ident = m.group("ident")
            if ident not in seen_hits:
                seen_hits.add(ident)
                issues.append(
                    AuditIssue(
                        file=file_label,
                        code="HLSL_RESERVED_IDENT",
                        severity="ERROR",
                        message=f"HLSL reserved keyword '{ident}' found inside shader body.",
                    )
                )

    return issues


def check_align16_structs(file_label: str, cpp_text: str) -> Tuple[int, List[AuditIssue]]:
    issues: List[AuditIssue] = []
    checked = 0
    cleaned = strip_comments(cpp_text)

    for m in ALIGN16_STRUCT_RE.finditer(cleaned):
        checked += 1
        struct_name = m.group("name")
        body = m.group("body")
        offset = 0
        unknown_field = False

        for line in body.splitlines():
            sline = line.strip()
            if not sline or sline.startswith("#"):
                continue
            fm = FIELD_DECL_RE.match(sline)
            if not fm:
                unknown_field = True
                continue
            tname = " ".join(fm.group("type").split())
            elem_size = TYPE_SIZES.get(tname, 0)
            if elem_size <= 0:
                unknown_field = True
                continue
            rem = offset % elem_size
            if rem:
                offset += elem_size - rem
            count = 1
            for d in DIM_RE.findall(fm.group("dims") or ""):
                count *= int(d)
            offset += elem_size * count

        if not unknown_field and offset > 0 and (offset % 16 != 0):
            issues.append(
                AuditIssue(
                    file=file_label,
                    code="UBO_ALIGNMENT_PADDING",
                    severity="ERROR",
                    message=(
                        f"alignas(16) struct '{struct_name}' packs to {offset} bytes "
                        "(not a multiple of 16 bytes; add explicit padding)."
                    ),
                )
            )

    return checked, issues


def audit_file(file_path: pathlib.Path, repo_root: Optional[pathlib.Path] = None) -> Dict[str, Any]:
    label = (
        file_path.relative_to(repo_root).as_posix()
        if repo_root and file_path.is_relative_to(repo_root)
        else str(file_path)
    )
    text = file_path.read_text(encoding="utf-8", errors="replace")
    issues: List[AuditIssue] = []
    shaders_checked = 0
    structs_checked = 0

    suffix = file_path.suffix.lower()
    if suffix in {".hlsl", ".glsl", ".fx", ".vert", ".frag"}:
        shaders_checked = 1
        issues.extend(check_shader_string(label, text))
    else:
        for m in RAW_STRING_RE.finditer(text):
            body = m.group(2)
            if SHADER_SIGNATURE_RE.search(body):
                shaders_checked += 1
                issues.extend(check_shader_string(label, body))
        structs_checked, struct_issues = check_align16_structs(label, text)
        issues.extend(struct_issues)

    return {
        "file": label,
        "shaders_checked": shaders_checked,
        "align16_structs_checked": structs_checked,
        "issues": [dataclasses.asdict(i) for i in issues],
    }


def audit_paths(paths: Sequence[pathlib.Path], repo_root: Optional[pathlib.Path] = None) -> Dict[str, Any]:
    target_files: List[pathlib.Path] = []
    exts = {".hpp", ".h", ".cpp", ".hlsl", ".glsl", ".fx"}
    for p in paths:
        if p.is_file():
            target_files.append(p)
        elif p.is_dir():
            for child in sorted(p.rglob("*")):
                if child.is_file() and child.suffix.lower() in exts:
                    target_files.append(child)

    file_reports: List[Dict[str, Any]] = []
    all_issues: List[Dict[str, Any]] = []
    total_shaders = 0
    total_structs = 0

    for fp in target_files:
        rep = audit_file(fp, repo_root=repo_root)
        file_reports.append(rep)
        total_shaders += rep["shaders_checked"]
        total_structs += rep["align16_structs_checked"]
        all_issues.extend(rep["issues"])

    return {
        "ok": len(all_issues) == 0,
        "files_scanned": len(target_files),
        "shaders_checked": total_shaders,
        "align16_structs_checked": total_structs,
        "issue_count": len(all_issues),
        "issues": all_issues,
        "files": file_reports,
    }


def build_arg_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Audit HLSL/GLSL shader generators for reserved keywords, brace balance, and 16-byte UBO alignment."
    )
    parser.add_argument(
        "paths",
        nargs="+",
        type=pathlib.Path,
        help="One or more source files or directories to scan.",
    )
    parser.add_argument("--json-out", type=pathlib.Path, default=None)
    return parser


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = build_arg_parser()
    args = parser.parse_args(argv)
    report = audit_paths(args.paths)
    rendered = json.dumps(report, ensure_ascii=False, indent=2) + "\n"
    if args.json_out is not None:
        args.json_out.parent.mkdir(parents=True, exist_ok=True)
        args.json_out.write_text(rendered, encoding="utf-8")
    print(rendered, end="")
    return 0 if report["ok"] else 1


if __name__ == "__main__":
    raise SystemExit(main())

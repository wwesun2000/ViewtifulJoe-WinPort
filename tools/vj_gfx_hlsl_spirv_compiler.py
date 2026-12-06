#!/usr/bin/env python3
"""HLSL / GLSL Shader Generator Static & Syntax Verifier for Viewtiful Joe WinPort.

Scans C++ shader generator files (.hpp/.h/.cpp) and standalone shader files (.hlsl/.glsl/.fx/.vert/.frag)
across src/gfx/ and include/ (or explicit CLI paths), validating:
  1. Balanced '{' / '}' braces after comment stripping.
  2. Recognized shader entrypoints (VSMain, PSMain, vs_main, ps_main, CSMain, main).
  3. Register / descriptor binding uniqueness:
       - HLSL: register(bN), register(tN), register(sN), register(uN)
       - GLSL: layout(set = S, binding = B) / layout(binding = B)
  4. Zero HLSL reserved keyword collisions (`pass`, `in`, `out`, `sample`).
  5. Optional external compiler probing (`fxc`, `glslc`, `dxc`) for local/CI diagnostics.
"""

from __future__ import annotations

import argparse
import dataclasses
import json
import pathlib
import re
import shutil
import subprocess
from typing import Any, Dict, List, Optional, Sequence, Set, Tuple

RAW_STRING_RE = re.compile(r'R"([A-Za-z0-9_]*)\((.*?)\)\1"', re.DOTALL)
SHADER_SIGNATURE_RE = re.compile(
    r"\b(?:cbuffer|SV_Target|SV_TARGET|SV_Position|SV_POSITION|Texture2D|SamplerState|"
    r"VSMain|PSMain|vs_main|ps_main|layout\s*\(|#version)\b",
)
LINE_COMMENT_RE = re.compile(r"//[^\n]*")
BLOCK_COMMENT_RE = re.compile(r"/\*.*?\*/", re.DOTALL)

ENTRYPOINT_RE = re.compile(
    r"\b(?:VSMain|PSMain|CSMain|vs_main|ps_main|cs_main|main)\s*\(",
)

HLSL_REGISTER_RE = re.compile(
    r"\bregister\s*\(\s*([btsu]\d+)(?:\s*,\s*(space\d+))?\s*\)",
    re.IGNORECASE,
)

GLSL_LAYOUT_RE = re.compile(
    r"\blayout\s*\(([^)]*)\)\s*(?:uniform|buffer|readonly|writeonly|coherent|volatile|restrict|std140|std430)",
    re.DOTALL,
)
GLSL_SET_RE = re.compile(r"\bset\s*=\s*(\d+)")
GLSL_BINDING_RE = re.compile(r"\bbinding\s*=\s*(\d+)")

HLSL_DECL_RESERVED_RE = re.compile(
    r"\b(?:float[1-4](?:x[1-4])?|half[1-4]?|int[1-4]?|uint[1-4]?|bool[1-4]?|double[1-4]?|"
    r"[A-Z][A-Za-z0-9_]*(?:Input|Output|Vertex|Pixel|Data|Params))\s+"
    r"(?P<ident>pass|in|out|sample)\b(?=\s*[=,;)\[])"
)
HLSL_BARE_RESERVED_RE = re.compile(r"(?<!\.)\b(?P<ident>pass|sample)\b(?!\s*\()")
HLSL_PARAM_DIR_RE = re.compile(r"[(,]\s*(?P<ident>in|out)\s+[A-Za-z_][A-Za-z0-9_]*\s+[A-Za-z_]")


@dataclasses.dataclass
class ShaderIssue:
    file: str
    shader_index: int
    language: str
    code: str
    severity: str
    message: str


def strip_comments(text: str) -> str:
    no_block = BLOCK_COMMENT_RE.sub("", text)
    return LINE_COMMENT_RE.sub("", no_block)


def detect_shader_language(cleaned_src: str, file_suffix: str = "") -> str:
    sfx = file_suffix.lower()
    if sfx in {".glsl", ".vert", ".frag", ".comp"} or "#version" in cleaned_src:
        return "glsl"
    return "hlsl"


def verify_shader_source(
    file_label: str,
    shader_src: str,
    shader_index: int = 0,
    file_suffix: str = "",
) -> Tuple[str, List[ShaderIssue]]:
    cleaned = strip_comments(shader_src)
    lang = detect_shader_language(cleaned, file_suffix)
    issues: List[ShaderIssue] = []

    # 1. Balanced braces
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
            ShaderIssue(
                file=file_label,
                shader_index=shader_index,
                language=lang,
                code="UNBALANCED_BRACES",
                severity="ERROR",
                message=f"Unbalanced braces in {lang.upper()} shader (final depth={depth}).",
            )
        )

    # 2. Entrypoint check
    if not ENTRYPOINT_RE.search(cleaned):
        issues.append(
            ShaderIssue(
                file=file_label,
                shader_index=shader_index,
                language=lang,
                code="MISSING_ENTRYPOINT",
                severity="ERROR",
                message=(
                    f"Missing recognized entrypoint (VSMain/PSMain/vs_main/ps_main/main) "
                    f"in {lang.upper()} shader."
                ),
            )
        )

    # 3. Register / descriptor binding uniqueness
    if lang == "hlsl":
        seen_regs: Set[Tuple[str, str]] = set()
        for m in HLSL_REGISTER_RE.finditer(cleaned):
            reg = m.group(1).lower()
            space = (m.group(2) or "space0").lower()
            key = (space, reg)
            if key in seen_regs:
                issues.append(
                    ShaderIssue(
                        file=file_label,
                        shader_index=shader_index,
                        language=lang,
                        code="DUPLICATE_REGISTER_BINDING",
                        severity="ERROR",
                        message=f"Duplicate HLSL register binding 'register({reg}, {space})'.",
                    )
                )
            else:
                seen_regs.add(key)

        # 4. HLSL reserved keyword checks (pass / in / out / sample)
        flagged: Set[str] = set()
        for regex in (HLSL_DECL_RESERVED_RE, HLSL_BARE_RESERVED_RE, HLSL_PARAM_DIR_RE):
            for m in regex.finditer(cleaned):
                ident = m.group("ident")
                if ident not in flagged:
                    flagged.add(ident)
                    issues.append(
                        ShaderIssue(
                            file=file_label,
                            shader_index=shader_index,
                            language=lang,
                            code="HLSL_RESERVED_KEYWORD",
                            severity="ERROR",
                            message=f"Forbidden HLSL reserved keyword '{ident}' detected in shader source.",
                        )
                    )
    else:
        seen_bindings: Set[Tuple[int, int]] = set()
        for m in GLSL_LAYOUT_RE.finditer(cleaned):
            qual = m.group(1)
            bm = GLSL_BINDING_RE.search(qual)
            if not bm:
                continue
            sm = GLSL_SET_RE.search(qual)
            set_idx = int(sm.group(1)) if sm else 0
            bind_idx = int(bm.group(1))
            key = (set_idx, bind_idx)
            if key in seen_bindings:
                issues.append(
                    ShaderIssue(
                        file=file_label,
                        shader_index=shader_index,
                        language=lang,
                        code="DUPLICATE_DESCRIPTOR_BINDING",
                        severity="ERROR",
                        message=f"Duplicate GLSL descriptor binding (set={set_idx}, binding={bind_idx}).",
                    )
                )
            else:
                seen_bindings.add(key)

    return lang, issues


def probe_external_compilers(run_version: bool = False) -> Dict[str, Dict[str, Any]]:
    result: Dict[str, Dict[str, Any]] = {}
    for tool in ("fxc", "dxc", "glslc"):
        exe = shutil.which(tool)
        info: Dict[str, Any] = {"available": exe is not None, "path": exe or ""}
        if exe and run_version:
            try:
                proc = subprocess.run(
                    [exe, "--version"] if tool != "fxc" else [exe, "/?"],
                    capture_output=True,
                    text=True,
                    timeout=5,
                    check=False,
                )
                first_line = (proc.stdout or proc.stderr).splitlines()[:1]
                info["version_banner"] = first_line[0].strip() if first_line else ""
            except OSError:
                info["version_banner"] = ""
        result[tool] = info
    return result


def verify_file(file_path: pathlib.Path, repo_root: Optional[pathlib.Path] = None) -> Dict[str, Any]:
    label = (
        file_path.relative_to(repo_root).as_posix()
        if repo_root and file_path.is_relative_to(repo_root)
        else str(file_path)
    )
    text = file_path.read_text(encoding="utf-8", errors="replace")
    suffix = file_path.suffix.lower()
    issues: List[ShaderIssue] = []
    hlsl_count = 0
    glsl_count = 0

    if suffix in {".hlsl", ".glsl", ".fx", ".vert", ".frag", ".comp"}:
        lang, sh_issues = verify_shader_source(label, text, shader_index=0, file_suffix=suffix)
        if lang == "hlsl":
            hlsl_count += 1
        else:
            glsl_count += 1
        issues.extend(sh_issues)
    else:
        idx = 0
        for m in RAW_STRING_RE.finditer(text):
            body = m.group(2)
            if SHADER_SIGNATURE_RE.search(body):
                lang, sh_issues = verify_shader_source(label, body, shader_index=idx)
                if lang == "hlsl":
                    hlsl_count += 1
                else:
                    glsl_count += 1
                issues.extend(sh_issues)
                idx += 1

    return {
        "file": label,
        "hlsl_shaders": hlsl_count,
        "glsl_shaders": glsl_count,
        "issues": [dataclasses.asdict(i) for i in issues],
    }


def verify_paths(
    paths: Sequence[pathlib.Path],
    repo_root: Optional[pathlib.Path] = None,
    probe_compilers: bool = False,
) -> Dict[str, Any]:
    exts = {".hpp", ".h", ".cpp", ".hlsl", ".glsl", ".fx", ".vert", ".frag", ".comp"}
    targets: List[pathlib.Path] = []
    for p in paths:
        if p.is_file():
            targets.append(p)
        elif p.is_dir():
            for child in sorted(p.rglob("*")):
                if child.is_file() and child.suffix.lower() in exts:
                    targets.append(child)

    file_reports: List[Dict[str, Any]] = []
    all_issues: List[Dict[str, Any]] = []
    total_hlsl = 0
    total_glsl = 0

    for fp in targets:
        rep = verify_file(fp, repo_root=repo_root)
        file_reports.append(rep)
        total_hlsl += rep["hlsl_shaders"]
        total_glsl += rep["glsl_shaders"]
        all_issues.extend(rep["issues"])

    report: Dict[str, Any] = {
        "ok": len(all_issues) == 0,
        "files_scanned": len(targets),
        "hlsl_shaders_checked": total_hlsl,
        "glsl_shaders_checked": total_glsl,
        "issue_count": len(all_issues),
        "issues": all_issues,
        "files": file_reports,
    }
    if probe_compilers:
        report["compilers"] = probe_external_compilers(run_version=True)
    return report


def build_arg_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Verify HLSL and GLSL shaders across src/gfx/ and include/."
    )
    parser.add_argument(
        "paths",
        nargs="*",
        type=pathlib.Path,
        default=[pathlib.Path("src/gfx"), pathlib.Path("include")],
        help="Files or directories to scan (default: src/gfx include).",
    )
    parser.add_argument("--probe-compilers", action="store_true", help="Probe fxc/dxc/glslc availability.")
    parser.add_argument("--json-out", type=pathlib.Path, default=None)
    return parser


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = build_arg_parser()
    args = parser.parse_args(argv)
    report = verify_paths(args.paths, probe_compilers=args.probe_compilers)
    rendered = json.dumps(report, ensure_ascii=False, indent=2) + "\n"
    if args.json_out is not None:
        args.json_out.parent.mkdir(parents=True, exist_ok=True)
        args.json_out.write_text(rendered, encoding="utf-8")
    print(rendered, end="")
    return 0 if report["ok"] else 1


if __name__ == "__main__":
    raise SystemExit(main())

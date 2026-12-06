#!/usr/bin/env python3
"""
VjV12 Phase 5 Clean-Room Template Backport Verifier.

Pure Python 3.11+ standard library only.
Scans candidate generic files for ngc-winport-template backport and enforces:
  - Zero GVFJ08/GVFE08/GVFP08 game IDs or hardcoded 0x80xxxxxx/0x81xxxxxx
    game addresses (exempting architectural constants 0x80000000, 0x80000200, 0x81800000).
  - Zero Viewtiful Joe-specific strings (Captain Blue, Sylvia, V-Watch, Movieland, st000mes).
  - Zero absolute local paths and zero copyrighted file extensions.
  - config/game_settings.template.json keeps "iso_path": "".
Emits deterministic JSON + Markdown readiness report (v12_backport_verify.{json,md}).
"""
from __future__ import annotations

import argparse
import json
import re
import tempfile
from pathlib import Path
from typing import Any

VJV12_FORBIDDEN_GAME_IDS: tuple[str, ...] = ("GVFJ" + "08", "GVFE" + "08", "GVFP" + "08")
VJV12_FORBIDDEN_VJ_TERMS: tuple[str, ...] = (
    "Captain " + "Blue",
    "Viewtiful " + "Joe",
    "Syl" + "via",
    "V-" + "Watch",
    "Movie" + "land",
    "st000" + "mes",
)
VJV12_ARCHITECTURAL_MEM1_ADDRS: frozenset[str] = frozenset({
    "0x80000000",
    "0x80000200",
    "0x81800000",
})
VJV12_FORBIDDEN_EXTENSIONS: frozenset[str] = frozenset({
    ".iso", ".gcm", ".dol", ".rel", ".wad", ".rvz", ".gcz", ".ciso", ".wbfs", ".nkit",
    ".bin", ".elf", ".rom",
})
VJV12_HEX_LITERAL_RE = re.compile(r"\b0x[0-9a-f]+(?:'[0-9a-f]+)*(?:u|l|ul|lu|ll|ull|llu)?\b", re.IGNORECASE)
VJV12_LOCAL_PATH_RE = re.compile(
    r"(?:\b[A-Za-z]:[\\/]|\\{2,}[^\\/:\s]+\\{1,}[^\\/:\s]+|/(?:Users|home|mnt|opt|tmp|var|root)/)",
    re.IGNORECASE,
)
VJV12_EXEMPT_TAG = "ngc-audit: allow-drive-path"

VJV12_DEFAULT_CANDIDATES: tuple[str, ...] = (
    "src/runtime/vj_v7_frame_pacer_sync.hpp",
    "src/runtime/vj_v8_audio_ring_resiliency.hpp",
    "src/runtime/vj_v13_cleanroom_savestate_base.hpp",
    "src/launcher/vj_v13_cleanroom_launcher_settings.hpp",
    "src/gfx/vj_v8_shader_uniform_bridge.hpp",
    "src/runtime/vj_v9_soak_telemetry_recorder.hpp",
)


def vj_v12_scan_file(file_path: Path, rel_path: str) -> dict[str, Any]:
    violations: list[str] = []
    if file_path.suffix.lower() in VJV12_FORBIDDEN_EXTENSIONS:
        return {
            "rel_path": rel_path,
            "approved": False,
            "violations": [f"Forbidden copyrighted extension: {file_path.suffix}"],
        }
    if not file_path.is_file():
        return {
            "rel_path": rel_path,
            "approved": False,
            "violations": ["Candidate file not found"],
        }

    try:
        text = file_path.read_text(encoding="utf-8-sig")
        if "\0" in text:
            raise ValueError("NUL byte in source")
    except (OSError, ValueError) as exc:
        return {"rel_path": rel_path, "approved": False, "violations": [f"Unreadable source: {exc}"]}
    for line_no, line in enumerate(text.splitlines(), start=1):
        for gid in VJV12_FORBIDDEN_GAME_IDS:
            if gid.lower() in line.lower():
                violations.append(f"L{line_no}: forbidden game ID '{gid}'")
        for term in VJV12_FORBIDDEN_VJ_TERMS:
            if term.lower() in line.lower():
                violations.append(f"L{line_no}: forbidden game-specific term '{term}'")
        for match in VJV12_HEX_LITERAL_RE.findall(line):
            address = int(match.lower().rstrip("ul").replace("'", ""), 16)
            norm = f"0x{address:08X}"
            if 0x80000000 <= address <= 0x81FFFFFF and norm not in VJV12_ARCHITECTURAL_MEM1_ADDRS:
                violations.append(f"L{line_no}: hardcoded MEM1 address '{norm}'")
        if VJV12_EXEMPT_TAG not in line and VJV12_LOCAL_PATH_RE.search(line):
            violations.append(f"L{line_no}: absolute local filesystem path detected")

    return {
        "rel_path": rel_path,
        "approved": len(violations) == 0,
        "violations": violations,
    }


def vj_v12_verify_settings_template(repo_root: Path) -> dict[str, Any]:
    tpl = repo_root / "config" / "game_settings.template.json"
    if not tpl.is_file():
        return {"present": False, "iso_path_empty": False, "passed": False, "detail": "Missing config/game_settings.template.json"}
    try:
        data = json.loads(tpl.read_text(encoding="utf-8"))
    except (OSError, ValueError) as exc:
        return {"present": True, "iso_path_empty": False, "passed": False, "detail": f"Invalid JSON: {exc}"}
    iso_val = data.get("iso_path") if isinstance(data, dict) else None
    ok = isinstance(iso_val, str) and iso_val == ""
    return {
        "present": True,
        "iso_path_empty": ok,
        "passed": ok,
        "detail": "iso_path is empty string" if ok else f"Expected empty iso_path, got {iso_val!r}",
    }


def vj_v12_verify_repository(
    repo_root: Path,
    candidate_rel_paths: list[str] | None = None,
) -> dict[str, Any]:
    repo_root = repo_root.resolve()
    paths = candidate_rel_paths if candidate_rel_paths is not None else [
        candidate
        for header in VJV12_DEFAULT_CANDIDATES
        for candidate in (header, str(Path(header).with_suffix(".cpp")))
    ]
    results = []
    for path in dict.fromkeys(p.replace("\\", "/") for p in paths):
        candidate = (repo_root / path).resolve()
        if Path(path).is_absolute() or not candidate.is_relative_to(repo_root):
            results.append({"rel_path": path, "approved": False,
                            "violations": ["Candidate path escapes the repository"]})
        else:
            results.append(vj_v12_scan_file(candidate, path))
    approved = [r for r in results if r["approved"]]
    rejected = [r for r in results if not r["approved"]]
    tpl_check = vj_v12_verify_settings_template(repo_root)

    passed = (len(rejected) == 0) and bool(tpl_check["passed"]) and (len(approved) > 0)
    return {
        "schema_version": "12.0",
        "passed": passed,
        "approved_count": len(approved),
        "rejected_count": len(rejected),
        "settings_template_check": tpl_check,
        "approved_files": approved,
        "rejected_files": rejected,
    }


def vj_v12_render_backport_markdown(report: dict[str, Any]) -> str:
    lines = [
        "# Viewtiful Joe VjV12 — Phase 5 Clean-Room Template Backport Verification",
        "",
        f"- **Verdict**: `{'PASS' if report['passed'] else 'FAIL'}`",
        f"- **Approved Generic Files**: `{report['approved_count']}`",
        f"- **Rejected Files**: `{report['rejected_count']}`",
        f"- **Rule 1 Clean Template (`iso_path == \"\"`)**: `{'PASS' if report['settings_template_check']['passed'] else 'FAIL'}`",
        "",
        "| Candidate File | Verdict | Violations |",
        "| :--- | :---: | :--- |",
    ]
    for item in report["approved_files"] + report["rejected_files"]:
        vtxt = "; ".join(item["violations"]) if item["violations"] else "None"
        lines.append(f"| `{item['rel_path']}` | {'PASS' if item['approved'] else 'FAIL'} | {vtxt} |")
    lines.append("")
    return "\n".join(lines)


def vj_v12_run_mock_self_test(out_dir: Path | None = None) -> tuple[int, dict[str, Any]]:
    with tempfile.TemporaryDirectory() as tmp:
        repo = Path(tmp) / "repo"
        (repo / "config").mkdir(parents=True)
        (repo / "src" / "runtime").mkdir(parents=True)
        (repo / "config" / "game_settings.template.json").write_text(
            json.dumps({"iso_path": "", "backend": "vulkan", "aspect": "16:9"}, indent=2) + "\n",
            encoding="utf-8",
        )
        (repo / "src" / "runtime" / "generic_mem_guard.hpp").write_text(
            "#pragma once\n"
            "#include <cstdint>\n"
            "inline constexpr uint32_t kMem1Base = 0x80000000u;\n"
            "inline constexpr uint32_t kMem1Boot = 0x80000200u;\n"
            "inline constexpr uint32_t kMem1Limit = 0x81800000u;\n",
            encoding="utf-8",
        )
        rep = vj_v12_verify_repository(repo, ["src/runtime/generic_mem_guard.hpp"])
        target = out_dir if out_dir is not None else (Path(tmp) / "build")
        target.mkdir(parents=True, exist_ok=True)
        (target / "v12_backport_verify.json").write_text(
            json.dumps(rep, indent=2, ensure_ascii=False) + "\n", encoding="utf-8"
        )
        (target / "v12_backport_verify.md").write_text(
            vj_v12_render_backport_markdown(rep), encoding="utf-8"
        )
        return (0 if rep["passed"] else 2), rep


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="VjV12 Phase 5 Clean-Room Template Backport Verifier")
    parser.add_argument("--repo", type=Path, default=Path("."))
    parser.add_argument("--out-dir", type=Path, default=Path("build"))
    parser.add_argument("--candidate", action="append", default=None)
    parser.add_argument("--mock-self-test", action="store_true")
    args = parser.parse_args(argv)

    if args.mock_self_test:
        rc, rep = vj_v12_run_mock_self_test()
        print(json.dumps(rep, indent=2, ensure_ascii=False))
        return rc

    rep = vj_v12_verify_repository(args.repo.resolve(), candidate_rel_paths=args.candidate)
    args.out_dir.mkdir(parents=True, exist_ok=True)
    (args.out_dir / "v12_backport_verify.json").write_text(
        json.dumps(rep, indent=2, ensure_ascii=False) + "\n", encoding="utf-8"
    )
    (args.out_dir / "v12_backport_verify.md").write_text(
        vj_v12_render_backport_markdown(rep), encoding="utf-8"
    )
    print(json.dumps(rep, indent=2, ensure_ascii=False))
    return 0 if rep["passed"] else 2


if __name__ == "__main__":
    raise SystemExit(main())

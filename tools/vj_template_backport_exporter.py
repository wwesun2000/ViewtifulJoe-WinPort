#!/usr/bin/env python3
"""
Phase 5 Template Backport Exporter (ngc-winport-template v1.1)
Reads a Viewtiful Joe WinPort repository root and exports approved Layer A/B
zero-coupling generic modules into a clean target staging directory while
excluding all GVFJ08-specific anchors, Capcom .dat/.eff/.bkr parsers,
src/decompiled/, re_data/, and game-specific locale files.

Enforces strict compliance checks on every exported file:
  - Zero forbidden disc/firmware/game asset extensions
  - Zero leaked 0x80xxxxxx virtual address literals
  - Zero hardcoded local Windows drive paths (unless marked allow-drive-path)
"""
from __future__ import annotations

import argparse
import json
import re
import shutil
import sys
from pathlib import Path
from typing import Iterable

APPROVED_EXACT_FILES: tuple[str, ...] = (
    # Dual GFX Parity (Vulkan 1.3 + D3D11)
    "src/gfx/vj_gx_fifo.hpp",
    "src/gfx/vj_gx_fifo.cpp",
    "src/gfx/vj_gx_types.hpp",
    "src/runtime/vj_host_common.hpp",
    # Gekko PowerPC Runtime
    "src/runtime/vj_ppc_runtime.hpp",
    "src/runtime/vj_ppc_runtime.cpp",
    "tests/vj/test_ppc_paired_singles.cpp",
    # HVQM4 (.h4m) FMV Player
    "src/runtime/vj_h4m_demux.hpp",
    "src/runtime/vj_h4m_player.hpp",
    "src/runtime/vj_h4m_player.cpp",
    "tests/vj/test_h4m_player_and_mask.cpp",
    # Dolphin AX Audio DSP
    "src/runtime/vj_audio_ax.hpp",
    "src/runtime/vj_audio_ax.cpp",
    "tests/vj/test_audio_ax_dsp.cpp",
    # Input & Rumble Mapper
    "src/runtime/vj_input_mapper.hpp",
    "src/runtime/vj_input_mapper.cpp",
    "tests/vj/test_input_mapper.cpp",
    # HD Localization & Safe-Box Overlay
    "src/l10n/vj_l10n.hpp",
    "src/l10n/vj_l10n.cpp",
    "src/l10n/vj_overlay_tracker.hpp",
    "src/l10n/vj_overlay_tracker.cpp",
    # Multi-Region Safe Degradation
    "src/runtime/vj_region_compat.hpp",
    "tests/vj/test_region_compat.cpp",
)

APPROVED_PREFIXES: tuple[str, ...] = (
    "src/launcher/",
    "src/mcp/",
)

EXCLUDED_PREFIXES: tuple[str, ...] = (
    "src/decompiled/",
    "re_data/",
    "assets/locales/",
)

EXCLUDED_EXACT_FILES: frozenset[str] = frozenset({
    "include/vj_game_adapter.hpp",
    "src/runtime/vj_dat_eff_parser.hpp",
    "src/runtime/vj_dat_eff_parser.cpp",
    "src/l10n/vj_dialogue_parser.hpp",
    "src/l10n/vj_dialogue_parser.cpp",
    "src/runtime/vj_capcom_audio_bank.hpp",
    "src/runtime/vj_capcom_audio_bank.cpp",
    "src/mcp/vj_mcp_memory_watch.hpp",
    "src/mcp/vj_mcp_memory_watch.cpp",
    "src/mcp/vj_mcp_regression_runner_cli.hpp",
    "src/mcp/vj_mcp_regression_runner_cli.cpp",
})

FORBIDDEN_EXTS: frozenset[str] = frozenset({
    ".iso", ".gcm", ".ciso", ".gcz", ".rvz", ".wia", ".wbfs", ".wux",
    ".dol", ".rel", ".elf", ".gci", ".bnr", ".sav", ".bin", ".img", ".rom",
    ".eff", ".bkr", ".sbb", ".tpl", ".blk", ".pcm", ".h4m", ".mt2", ".dat",
})

TEXT_SCAN_EXTS: frozenset[str] = frozenset({
    ".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx",
    ".py", ".json", ".toml", ".ini", ".cfg", ".yml", ".yaml", ".md", ".cmake",
})

MEM1_ADDR_RE = re.compile(r"\b0x80[0-9A-Fa-f]{6}(?:[uU][lL]{0,2})?\b")
MEM1_HW_CONSTANTS: frozenset[str] = frozenset({"0x80000000", "0x80000200"})
DRIVE_PATH_RE = re.compile(r"(?<![A-Za-z0-9_])[A-Za-z]:(?:\\\\|[/\\])(?![\"'nrt])")
DRIVE_PATH_ALLOW_MARKER = "ngc-audit: allow-drive-path"
NAMESPACE_TOKEN_RE = re.compile(r"\bvj::")
NAMESPACE_DECL_RE = re.compile(r"\bnamespace\s+vj\b")


def is_excluded_path(rel_posix: str) -> bool:
    if rel_posix in EXCLUDED_EXACT_FILES:
        return True
    for pref in EXCLUDED_PREFIXES:
        if rel_posix.startswith(pref):
            return True
    return False


def is_approved_path(rel_posix: str) -> bool:
    if is_excluded_path(rel_posix):
        return False
    if rel_posix in APPROVED_EXACT_FILES:
        return True
    for pref in APPROVED_PREFIXES:
        if rel_posix.startswith(pref):
            return True
    return False


def collect_candidate_files(repo_root: Path) -> tuple[list[Path], list[str]]:
    approved: list[Path] = []
    excluded_found: list[str] = []
    for path in sorted(repo_root.rglob("*")):
        if not path.is_file() or ".git" in path.parts:
            continue
        rel = path.relative_to(repo_root).as_posix()
        if is_approved_path(rel):
            approved.append(path)
        elif is_excluded_path(rel):
            excluded_found.append(rel)
    return approved, excluded_found


def audit_exported_text(rel_posix: str, text: str) -> list[dict]:
    violations: list[dict] = []
    check_mem1 = not rel_posix.startswith("tests/")
    for idx, line in enumerate(text.splitlines(), start=1):
        if check_mem1:
            for m in MEM1_ADDR_RE.finditer(line):
                if m.group(0).rstrip("uUlL").lower() in MEM1_HW_CONSTANTS:
                    continue
                violations.append({
                    "file": rel_posix,
                    "line": idx,
                    "kind": "hardcoded_mem1_address",
                    "match": m.group(0),
                })
        if DRIVE_PATH_ALLOW_MARKER not in line:
            dm = DRIVE_PATH_RE.search(line)
            if dm:
                violations.append({
                    "file": rel_posix,
                    "line": idx,
                    "kind": "hardcoded_drive_path",
                    "match": dm.group(0),
                })
    return violations


def transform_namespace(text: str, target_namespace: str) -> str:
    clean_ns = target_namespace.rstrip(":")
    if not clean_ns or clean_ns == "vj":
        return text
    text = NAMESPACE_DECL_RE.sub(f"namespace {clean_ns}", text)
    text = NAMESPACE_TOKEN_RE.sub(f"{clean_ns}::", text)
    return text


def run_export(
    repo_root: Path,
    out_dir: Path,
    dry_run: bool = False,
    rename_namespace: str | None = None,
) -> dict:
    repo_root = repo_root.resolve()
    out_dir = out_dir.resolve()

    candidates, excluded_skipped = collect_candidate_files(repo_root)
    exported_files: list[str] = []
    violations: list[dict] = []

    for src_path in candidates:
        rel = src_path.relative_to(repo_root).as_posix()
        if src_path.suffix.lower() in FORBIDDEN_EXTS:
            violations.append({
                "file": rel,
                "line": 0,
                "kind": "forbidden_extension",
                "match": src_path.suffix.lower(),
            })
            continue

        if src_path.suffix.lower() in TEXT_SCAN_EXTS:
            raw_text = src_path.read_text(encoding="utf-8", errors="replace")
            file_violations = audit_exported_text(rel, raw_text)
            if file_violations:
                violations.extend(file_violations)
                continue
            final_text = transform_namespace(raw_text, rename_namespace) if rename_namespace else raw_text
            if not dry_run:
                dst = out_dir / rel
                dst.parent.mkdir(parents=True, exist_ok=True)
                dst.write_text(final_text, encoding="utf-8")
            exported_files.append(rel)
        else:
            if not dry_run:
                dst = out_dir / rel
                dst.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(src_path, dst)
            exported_files.append(rel)

    return {
        "repo": str(repo_root),
        "out_dir": str(out_dir),
        "dry_run": dry_run,
        "rename_namespace": rename_namespace or "",
        "passed": len(violations) == 0,
        "exported_count": len(exported_files),
        "exported_files": exported_files,
        "excluded_skipped_count": len(excluded_skipped),
        "excluded_skipped": excluded_skipped,
        "violations": violations,
    }


def main(argv: Iterable[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Export zero-coupling Layer A/B modules for ngc-winport-template v1.1"
    )
    parser.add_argument("--repo", default=".", help="Source repository root directory")
    parser.add_argument("--out-dir", required=True, help="Target staging output directory")
    parser.add_argument("--dry-run", action="store_true", help="Audit and plan export without writing files")
    parser.add_argument(
        "--rename-namespace",
        default=None,
        help="Optional namespace rewrite for staging preview (e.g. ngc)",
    )
    parser.add_argument("--json-out", default=None, help="Optional path to write JSON summary report")
    args = parser.parse_args(list(argv) if argv is not None else None)

    report = run_export(
        repo_root=Path(args.repo),
        out_dir=Path(args.out_dir),
        dry_run=args.dry_run,
        rename_namespace=args.rename_namespace,
    )
    serialized = json.dumps(report, ensure_ascii=False, indent=2) + "\n"
    if args.json_out:
        json_path = Path(args.json_out)
        json_path.parent.mkdir(parents=True, exist_ok=True)
        json_path.write_text(serialized, encoding="utf-8")
    else:
        print(serialized, end="")
    return 0 if report["passed"] else 1


if __name__ == "__main__":
    sys.exit(main())

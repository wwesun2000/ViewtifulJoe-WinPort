#!/usr/bin/env python3
"""
Automated build-manifest synchronizer for Viewtiful Joe WinPort.

Scans `src/*/*.cpp` and `tests/vj/test_*.cpp` and keeps all three build/CI
manifests synchronized without manual edits:
  1. tests/vj/CMakeLists.txt
  2. scripts/vj_build_windows.bat
  3. .github/workflows/windows-build-and-release.yml

Supports `--check` (CI drift gate, exit 0 if aligned / 1 if drift detected)
and `--apply` (idempotent in-place synchronization).
"""
from __future__ import annotations

import argparse
import json
import re
import sys
from dataclasses import asdict, dataclass, field
from pathlib import Path

# Legacy Wave-1 test files whose executable names differ from their .cpp stem
KNOWN_TEST_FILE_TO_TARGET: dict[str, str] = {
    "test_vj_main.cpp": "vj_tests",
    "test_gfx_parity.cpp": "vj_test_gfx_parity",
    "test_l10n_kinsoku.cpp": "vj_test_l10n_kinsoku",
    "test_ppc_paired_singles.cpp": "vj_test_ppc_paired_singles",
}

NON_UNIT_BAT_TARGETS: set[str] = {
    "ngc_template_smoke",
    "vj_gfx_smoke",
    "vj_port",
}

CMAKE_ADD_EXE_RE = re.compile(r"\badd_executable\s*\(\s*([A-Za-z0-9_]+)")
BAT_LINK_OUT_RE = re.compile(r"/OUT:build\\full\\Release\\([A-Za-z0-9_]+)\.exe", re.IGNORECASE)
CI_UNIT_TARGETS_BLOCK_RE = re.compile(r"(\$unitTargets\s*=\s*@\()(?P<body>.*?)(\))", re.DOTALL)
CI_EXE_LITERAL_RE = re.compile(r'"([A-Za-z0-9_]+)\.exe"')


@dataclass
class SyncReport:
    repo: str
    mode: str
    aligned: bool
    discovered_src_files: list[str] = field(default_factory=list)
    discovered_test_targets: list[str] = field(default_factory=list)
    missing_in_cmake: list[str] = field(default_factory=list)
    missing_src_in_bat: list[str] = field(default_factory=list)
    missing_test_src_in_bat: list[str] = field(default_factory=list)
    missing_link_in_bat: list[str] = field(default_factory=list)
    missing_in_ci_yml: list[str] = field(default_factory=list)
    modified_files: list[str] = field(default_factory=list)
    errors: list[str] = field(default_factory=list)


def discover_src_cpp_files(repo: Path) -> list[str]:
    src_root = repo / "src"
    if not src_root.is_dir():
        return []
    found: list[str] = []
    for p in sorted(src_root.glob("*/*.cpp")):
        if p.is_file():
            found.append(p.relative_to(repo).as_posix())
    return found


def discover_test_cpp_targets(repo: Path) -> dict[str, str]:
    """Returns mapping of {target_name: repo_relative_posix_path} for tests/vj/test_*.cpp."""
    tests_dir = repo / "tests" / "vj"
    if not tests_dir.is_dir():
        return {}
    mapping: dict[str, str] = {}
    for p in sorted(tests_dir.glob("test_*.cpp")):
        if not p.is_file():
            continue
        target = KNOWN_TEST_FILE_TO_TARGET.get(p.name, p.stem)
        mapping[target] = p.relative_to(repo).as_posix()
    return mapping


def extract_cmake_targets(cmake_text: str) -> set[str]:
    return set(CMAKE_ADD_EXE_RE.findall(cmake_text))


def extract_bat_link_targets(bat_text: str) -> set[str]:
    return set(BAT_LINK_OUT_RE.findall(bat_text)) - NON_UNIT_BAT_TARGETS


def extract_bat_compiled_sources(bat_text: str) -> set[str]:
    normalized = bat_text.replace("\\", "/")
    return set(re.findall(r"(?:src/[A-Za-z0-9_/-]+|tests/[A-Za-z0-9_/-]+)\.cpp", normalized))


def extract_ci_yml_targets(yml_text: str) -> set[str]:
    m = CI_UNIT_TARGETS_BLOCK_RE.search(yml_text)
    if not m:
        return set()
    return set(CI_EXE_LITERAL_RE.findall(m.group("body")))


def _detect_newline(text: str) -> str:
    return "\r\n" if "\r\n" in text else "\n"


def _render_cmake_stanza(target: str, test_filename: str, nl: str) -> str:
    lines = [
        f"add_executable({target}",
        f"  {test_filename}",
        "  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp",
        ")",
        f"target_include_directories({target} PRIVATE",
        "  ${CMAKE_SOURCE_DIR}/include",
        "  ${CMAKE_SOURCE_DIR}/src/decompiled",
        "  ${CMAKE_SOURCE_DIR}/src/gfx",
        "  ${CMAKE_SOURCE_DIR}/src/l10n",
        "  ${CMAKE_SOURCE_DIR}/src/launcher",
        "  ${CMAKE_SOURCE_DIR}/src/mcp",
        "  ${CMAKE_SOURCE_DIR}/src/runtime",
        ")",
        f"foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)",
        "  if(TARGET ${_vj_dep})",
        f"    target_link_libraries({target} PRIVATE ${{_vj_dep}})",
        "  endif()",
        "endforeach()",
    ]
    return nl.join(lines) + nl


def apply_cmake_updates(cmake_path: Path, missing_targets: list[str], target_to_rel: dict[str, str]) -> bool:
    if not missing_targets:
        return False
    original = cmake_path.read_text(encoding="utf-8")
    nl = _detect_newline(original)
    stanzas = []
    for target in missing_targets:
        test_name = Path(target_to_rel[target]).name
        stanzas.append(_render_cmake_stanza(target, test_name, nl))
    sep = "" if original.endswith(nl + nl) else (nl if original.endswith(nl) else nl + nl)
    updated = original + sep + nl.join(stanzas)
    cmake_path.write_text(updated, encoding="utf-8", newline="")
    return True


def apply_bat_updates(
    bat_path: Path,
    missing_src_files: list[str],
    missing_test_src_files: list[str],
    missing_link_targets: list[str],
    target_to_rel: dict[str, str],
) -> bool:
    if not missing_src_files and not missing_test_src_files and not missing_link_targets:
        return False

    original = bat_path.read_text(encoding="utf-8")
    nl = _detect_newline(original)
    updated = original

    all_missing_cpp = missing_src_files + missing_test_src_files
    if all_missing_cpp:
        win_paths = [p.replace("/", "\\") for p in all_missing_cpp]
        # Insert right before `/Fo:build\full\obj\` if present, else append a compile line
        fo_re = re.compile(r"^([ \t]*/Fo:build\\full\\obj\\.*)$", re.MULTILINE | re.IGNORECASE)
        m_fo = fo_re.search(updated)
        if m_fo:
            insert_block = "".join(f"  {wp} ^{nl}" for wp in win_paths)
            updated = updated[: m_fo.start()] + insert_block + updated[m_fo.start() :]
        else:
            cl_append = nl + "cl /nologo /std:c++20 /O2 /EHsc /bigobj /utf-8 /W4 /Iinclude /Isrc/decompiled /Isrc/gfx /Isrc/l10n /Isrc/launcher /Isrc/mcp /Isrc/runtime /c " + " ".join(win_paths) + " /Fo:build\\full\\obj\\" + nl
            updated += cl_append

    if missing_link_targets:
        link_lines = []
        for target in missing_link_targets:
            stem = Path(target_to_rel[target]).stem
            link_lines.append(
                f"link /nologo /OUT:build\\full\\Release\\{target}.exe "
                f"build\\full\\obj\\{stem}.obj build\\full\\obj\\ngc_logger.obj user32.lib"
            )
        suffix = nl if updated.endswith(nl) else nl + nl
        updated = updated + suffix + nl.join(link_lines) + nl

    if updated != original:
        bat_path.write_text(updated, encoding="utf-8", newline="")
        return True
    return False


def apply_ci_yml_updates(yml_path: Path, missing_targets: list[str]) -> bool:
    if not missing_targets:
        return False
    original = yml_path.read_text(encoding="utf-8")
    nl = _detect_newline(original)
    m = CI_UNIT_TARGETS_BLOCK_RE.search(original)
    if not m:
        raise ValueError("Could not locate $unitTargets = @(...) block in CI workflow YAML.")

    body = m.group("body")
    existing_ordered = CI_EXE_LITERAL_RE.findall(body)
    merged = list(existing_ordered)
    existing_set = set(existing_ordered)
    for t in missing_targets:
        if t not in existing_set:
            merged.append(t)
            existing_set.add(t)

    # Detect indentation of items inside $unitTargets
    indent_match = re.search(r"^(?P<indent>[ \t]+)\"[A-Za-z0-9_]+\.exe\"", body, re.MULTILINE)
    item_indent = indent_match.group("indent") if indent_match else "          "
    close_indent = item_indent[:-2] if len(item_indent) >= 2 else ""

    rendered_items = []
    for idx, target in enumerate(merged):
        comma = "," if idx + 1 < len(merged) else ""
        rendered_items.append(f'{item_indent}"{target}.exe"{comma}')

    new_body = nl + nl.join(rendered_items) + nl + close_indent
    updated = original[: m.start("body")] + new_body + original[m.end("body") :]
    yml_path.write_text(updated, encoding="utf-8", newline="")
    return True


def run_sync(repo: Path, apply: bool = False) -> SyncReport:
    mode = "apply" if apply else "check"
    cmake_path = repo / "tests" / "vj" / "CMakeLists.txt"
    bat_path = repo / "scripts" / "vj_build_windows.bat"
    yml_path = repo / ".github" / "workflows" / "windows-build-and-release.yml"

    src_files = discover_src_cpp_files(repo)
    target_to_rel = discover_test_cpp_targets(repo)
    all_targets = sorted(target_to_rel.keys())

    report = SyncReport(
        repo=str(repo),
        mode=mode,
        aligned=False,
        discovered_src_files=src_files,
        discovered_test_targets=all_targets,
    )

    for req in (cmake_path, bat_path, yml_path):
        if not req.is_file():
            report.errors.append(f"Missing manifest file: {req.relative_to(repo).as_posix()}")
    if report.errors:
        return report

    cmake_targets = extract_cmake_targets(cmake_path.read_text(encoding="utf-8"))
    bat_text = bat_path.read_text(encoding="utf-8")
    bat_sources = extract_bat_compiled_sources(bat_text)
    bat_link_targets = extract_bat_link_targets(bat_text)
    ci_targets = extract_ci_yml_targets(yml_path.read_text(encoding="utf-8"))

    report.missing_in_cmake = sorted(t for t in all_targets if t not in cmake_targets)
    report.missing_src_in_bat = sorted(s for s in src_files if s not in bat_sources)
    report.missing_test_src_in_bat = sorted(
        rel for rel in target_to_rel.values() if rel not in bat_sources
    )
    report.missing_link_in_bat = sorted(t for t in all_targets if t not in bat_link_targets)
    report.missing_in_ci_yml = sorted(t for t in all_targets if t not in ci_targets)

    if apply:
        if apply_cmake_updates(cmake_path, report.missing_in_cmake, target_to_rel):
            report.modified_files.append(cmake_path.relative_to(repo).as_posix())
        if apply_bat_updates(
            bat_path,
            report.missing_src_in_bat,
            report.missing_test_src_in_bat,
            report.missing_link_in_bat,
            target_to_rel,
        ):
            report.modified_files.append(bat_path.relative_to(repo).as_posix())
        if apply_ci_yml_updates(yml_path, report.missing_in_ci_yml):
            report.modified_files.append(yml_path.relative_to(repo).as_posix())

        # Re-verify after apply
        post = run_sync(repo, apply=False)
        post.mode = "apply"
        post.modified_files = report.modified_files
        return post

    report.aligned = (
        not report.missing_in_cmake
        and not report.missing_src_in_bat
        and not report.missing_test_src_in_bat
        and not report.missing_link_in_bat
        and not report.missing_in_ci_yml
    )
    return report


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Synchronize CMake, vj_build_windows.bat, and GitHub CI test manifests."
    )
    parser.add_argument("--repo", type=Path, default=Path("."), help="Repository root path")
    group = parser.add_mutually_exclusive_group()
    group.add_argument("--check", action="store_true", help="Check alignment only (default)")
    group.add_argument("--apply", action="store_true", help="Apply missing targets in place")
    parser.add_argument("--json-out", type=Path, default=None, help="Optional JSON report path")
    args = parser.parse_args(argv)

    report = run_sync(args.repo.resolve(), apply=args.apply)
    payload = json.dumps(asdict(report), ensure_ascii=False, indent=2)
    print(payload)
    if args.json_out is not None:
        args.json_out.parent.mkdir(parents=True, exist_ok=True)
        args.json_out.write_text(payload + "\n", encoding="utf-8")
    return 0 if report.aligned and not report.errors else 1


if __name__ == "__main__":
    sys.exit(main())

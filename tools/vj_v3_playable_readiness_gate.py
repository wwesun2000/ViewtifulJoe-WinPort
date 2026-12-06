#!/usr/bin/env python3
"""
Playable-Readiness Scorecard and AGY_Work_Hub v3 resultXXXX Hygiene/Ownership Gate
for Viewtiful Joe (GVFJ08 Rev 0).

Pure Python 3.11+ standard library only (zero third-party packages).
Enforces:
  1. Strict v3 resultXXXX directory & ZIP hygiene (00_DONE_REPORT.json DONE status,
     manifest.json schema, zero protected-file overwrites, zero copyrighted extensions,
     zero path traversal, zero UTF-8 BOM, zero <windows.h> in headers, zero TODO/FIXME,
     zero unexempted Windows drive paths, zero .gdoc stubs).
  2. Structured 6-pillar Playable Readiness Scorecard (JSON + Markdown).
  3. Hard release lock: phase5_and_git_release_unlocked remains False until ALL 6
     playable criteria pass with verified evidence and all ingested batches pass hygiene.
"""
from __future__ import annotations

import argparse
import dataclasses
import json
import re
import zipfile
from pathlib import Path
from typing import Any

VJV3_DEFAULT_PROTECTED_SHARED_FILES: frozenset[str] = frozenset({
    "CMakeLists.txt",
    "include/ngc_game_adapter.hpp",
    "scripts/vj_build_windows.bat",
    ".github/workflows/windows-build-and-release.yml",
    "assets/locales/zh_CN.json",
    "assets/locales/en_US.json",
    "assets/locales/ja_JP.json",
    "src/runtime/vj_runtime_host.cpp",
    "src/runtime/vj_dolphin_hle.cpp",
    "src/gfx/vj_host_common.hpp",
    "src/gfx/vj_d3d11_host.cpp",
    "src/gfx/vj_vulkan_host.cpp",
})

VJV3_FORBIDDEN_COPYRIGHT_EXTENSIONS: frozenset[str] = frozenset({
    ".iso",
    ".gcm",
    ".dol",
    ".rel",
    ".wad",
    ".rvz",
    ".gcz",
    ".ciso",
})

VJV3_TEXT_EXTENSIONS: frozenset[str] = frozenset({
    ".h",
    ".hpp",
    ".c",
    ".cpp",
    ".py",
    ".json",
    ".txt",
    ".md",
    ".cmake",
    ".yml",
    ".yaml",
})

VJV3_PLAYABLE_PILLARS: tuple[tuple[str, str], ...] = (
    ("boot_and_progressive_scan_l10n", "Boot & Progressive Scan L10n"),
    ("stage1_cutscene_and_tutorials", "Stage 1 Cutscene Skip & Interactive Tutorials (VJ01/06, VJ02/06, Free Practice)"),
    ("live_forest_combat_and_x03_arena", "Live Forest Combat & x03 Arena Clear"),
    ("vwatch_transformation_and_vfx", "V-Watch Transformation & Slow/Mach/Zoom Active VFX"),
    ("dual_backend_widescreen_seam_parity", "Dual-Backend (Vulkan 1.3 vs D3D11) 16:9/21:9 Seam-Free Parity"),
    ("audio_soft_limiter_and_zero_crash_soak", "Audio Soft-Limiter & Zero-Crash Soak"),
)

_WINDOWS_H_RE = re.compile(r"#\s*include\s*<windows\.h>", re.IGNORECASE)
_TODO_MARKER_RE = re.compile(r"\b(?:TODO|FIXME|PLACEHOLDER)\b")
_DRIVE_PATH_RE = re.compile(r"(?<![A-Za-z0-9_])[A-Za-z]:\\")
_EXEMPTION_TAG = "ngc-audit: allow-drive-path"
_C4996_UNSAFE_TOKENS = ("getenv(", "fopen(", "strncpy(", "sprintf(")


def vj_v3_load_protected_files(rules_file: Path | None = None) -> set[str]:
    protected = set(VJV3_DEFAULT_PROTECTED_SHARED_FILES)
    if rules_file is None or not rules_file.is_file():
        return protected
    in_section = False
    for raw_line in rules_file.read_text(encoding="utf-8", errors="replace").splitlines():
        line = raw_line.strip()
        if line.startswith("PROTECTED_SHARED_FILES"):
            in_section = True
            continue
        if in_section:
            if line.startswith("- "):
                rel = line[2:].strip().replace("\\", "/")
                if rel:
                    protected.add(rel)
            elif ":" in line and not line.startswith("-"):
                in_section = False
    return protected


@dataclasses.dataclass
class VjV3BatchGateResult:
    result_dir: str
    passed: bool
    batch_label: str = ""
    done_status: str = ""
    zip_file_count: int = 0
    violations: list[str] = dataclasses.field(default_factory=list)
    warnings: list[str] = dataclasses.field(default_factory=list)


def _vj_v3_normalize_zip_member(name: str) -> str:
    return name.replace("\\", "/").lstrip("./")


def _vj_v3_is_unsafe_zip_path(name: str) -> bool:
    norm = name.replace("\\", "/")
    if norm.startswith("/") or re.match(r"^[A-Za-z]:/", norm):
        return True
    parts = [p for p in norm.split("/") if p]
    return ".." in parts


def vj_v3_validate_result_dir(
    result_dir: Path,
    *,
    protected_files: set[str] | None = None,
) -> VjV3BatchGateResult:
    protected = protected_files if protected_files is not None else set(VJV3_DEFAULT_PROTECTED_SHARED_FILES)
    res = VjV3BatchGateResult(result_dir=result_dir.name, passed=False)

    if not result_dir.is_dir():
        res.violations.append(f"Result directory not found: {result_dir.name}")
        return res

    # Zero .gdoc stubs anywhere in resultXXXX
    for child in sorted(result_dir.iterdir()):
        if child.suffix.lower() == ".gdoc":
            res.violations.append(f"Forbidden .gdoc stub detected: {child.name}")

    done_path = result_dir / "00_DONE_REPORT.json"
    manifest_path = result_dir / "manifest.json"
    if not done_path.is_file():
        res.violations.append("Missing 00_DONE_REPORT.json")
    if not manifest_path.is_file():
        res.violations.append("Missing manifest.json")
    if res.violations:
        return res

    # Parse 00_DONE_REPORT.json
    try:
        done_raw = done_path.read_bytes()
        if done_raw.startswith(b"\xef\xbb\xbf"):
            res.violations.append("00_DONE_REPORT.json contains UTF-8 BOM")
        done_data = json.loads(done_raw.decode("utf-8"))
        res.done_status = str(done_data.get("status", ""))
        res.batch_label = str(done_data.get("batch", result_dir.name))
        if res.done_status != "DONE":
            res.violations.append(f"00_DONE_REPORT.json status is '{res.done_status}', expected 'DONE'")
    except (OSError, UnicodeDecodeError, json.JSONDecodeError) as exc:
        res.violations.append(f"Invalid 00_DONE_REPORT.json: {exc}")
        return res

    # Parse manifest.json
    try:
        man_raw = manifest_path.read_bytes()
        if man_raw.startswith(b"\xef\xbb\xbf"):
            res.violations.append("manifest.json contains UTF-8 BOM")
        man_data = json.loads(man_raw.decode("utf-8"))
        touched = man_data.get("protected_files_touched", [])
        if touched:
            res.violations.append(f"manifest.json declares non-empty protected_files_touched: {touched}")
    except (OSError, UnicodeDecodeError, json.JSONDecodeError) as exc:
        res.violations.append(f"Invalid manifest.json: {exc}")
        return res

    # Locate OUT_resultXXXX*.zip
    zips = sorted(result_dir.glob("OUT_result*.zip"))
    if not zips:
        res.violations.append("Missing OUT_resultXXXX.zip archive")
        return res

    for zip_path in zips:
        try:
            with zipfile.ZipFile(zip_path, "r") as zf:
                for info in zf.infolist():
                    if info.is_dir():
                        continue
                    res.zip_file_count += 1
                    raw_name = info.filename
                    if _vj_v3_is_unsafe_zip_path(raw_name):
                        res.violations.append(f"{zip_path.name}: unsafe traversal path '{raw_name}'")
                        continue
                    norm_name = _vj_v3_normalize_zip_member(raw_name)
                    suffix = Path(norm_name).suffix.lower()

                    if suffix in VJV3_FORBIDDEN_COPYRIGHT_EXTENSIONS:
                        res.violations.append(f"{zip_path.name}: forbidden copyrighted binary extension '{norm_name}'")
                        continue
                    if norm_name in protected:
                        res.violations.append(f"{zip_path.name}: overwrites protected shared file '{norm_name}'")
                        continue

                    if suffix in VJV3_TEXT_EXTENSIONS:
                        payload = zf.read(info)
                        if payload.startswith(b"\xef\xbb\xbf"):
                            res.violations.append(f"{norm_name}: UTF-8 BOM detected")
                        try:
                            text = payload.decode("utf-8")
                        except UnicodeDecodeError:
                            res.violations.append(f"{norm_name}: invalid UTF-8 encoding")
                            continue

                        if suffix in (".h", ".hpp") and _WINDOWS_H_RE.search(text):
                            res.violations.append(f"{norm_name}: forbidden #include <windows.h> in header")
                        if _TODO_MARKER_RE.search(text):
                            res.violations.append(f"{norm_name}: leftover TODO/FIXME/PLACEHOLDER marker")
                        if suffix in (".h", ".hpp", ".c", ".cpp"):
                            for unsafe_call in _C4996_UNSAFE_TOKENS:
                                if unsafe_call in text:
                                    res.violations.append(f"{norm_name}: C4996 unsafe call '{unsafe_call}'")
                        for line_no, line in enumerate(text.splitlines(), start=1):
                            if _DRIVE_PATH_RE.search(line) and _EXEMPTION_TAG not in line:
                                res.violations.append(
                                    f"{norm_name}:{line_no}: unexempted Windows drive path (missing '{_EXEMPTION_TAG}')"
                                )
        except zipfile.BadZipFile as exc:
            res.violations.append(f"Corrupt ZIP archive {zip_path.name}: {exc}")

    res.passed = len(res.violations) == 0
    return res


@dataclasses.dataclass
class VjV3PillarStatus:
    pillar_id: str
    title: str
    status: str  # PASS | FAIL | NOT_RUN
    evidence: str


@dataclasses.dataclass
class VjV3PlayableReadinessScorecard:
    schema_version: str
    phase5_and_git_release_unlocked: bool
    passed_pillars: int
    total_pillars: int
    batches_checked: int
    batches_passed: int
    pillars: list[VjV3PillarStatus]
    batch_results: list[VjV3BatchGateResult]
    blocking_reasons: list[str]


def vj_v3_evaluate_playable_readiness(
    evidence_map: dict[str, dict[str, Any]],
    batch_results: list[VjV3BatchGateResult],
) -> VjV3PlayableReadinessScorecard:
    pillars: list[VjV3PillarStatus] = []
    blocking_reasons: list[str] = []
    passed_pillars = 0

    for pid, title in VJV3_PLAYABLE_PILLARS:
        entry = evidence_map.get(pid, {})
        raw_status = str(entry.get("status", "NOT_RUN")).upper()
        if raw_status not in ("PASS", "FAIL", "NOT_RUN"):
            raw_status = "FAIL"
        evidence = str(entry.get("evidence", "No verified evidence provided"))
        if raw_status == "PASS" and not evidence.strip():
            raw_status = "FAIL"
            evidence = "Marked PASS without verifiable evidence"
        if raw_status == "PASS":
            passed_pillars += 1
        else:
            blocking_reasons.append(f"Pillar '{pid}' is {raw_status}: {evidence}")
        pillars.append(VjV3PillarStatus(pillar_id=pid, title=title, status=raw_status, evidence=evidence))

    batches_passed = 0
    for br in batch_results:
        if br.passed:
            batches_passed += 1
        else:
            blocking_reasons.append(
                f"Batch '{br.result_dir}' failed hygiene gate ({len(br.violations)} violation(s))"
            )

    unlocked = (
        passed_pillars == len(VJV3_PLAYABLE_PILLARS)
        and len(batch_results) > 0
        and batches_passed == len(batch_results)
        and len(blocking_reasons) == 0
    )
    if len(batch_results) == 0:
        blocking_reasons.append("No v3 resultXXXX batches were validated")

    return VjV3PlayableReadinessScorecard(
        schema_version="3.0",
        phase5_and_git_release_unlocked=unlocked,
        passed_pillars=passed_pillars,
        total_pillars=len(VJV3_PLAYABLE_PILLARS),
        batches_checked=len(batch_results),
        batches_passed=batches_passed,
        pillars=pillars,
        batch_results=batch_results,
        blocking_reasons=blocking_reasons,
    )


def vj_v3_format_markdown_scorecard(card: VjV3PlayableReadinessScorecard) -> str:
    gate_badge = "UNLOCKED" if card.phase5_and_git_release_unlocked else "LOCKED"
    lines: list[str] = [
        "# Viewtiful Joe v3 Playable Readiness Scorecard",
        "",
        f"- **Phase 5 & Git Release Gate**: `{gate_badge}` (`phase5_and_git_release_unlocked: {str(card.phase5_and_git_release_unlocked).lower()}`)",
        f"- **Playable Pillars**: `{card.passed_pillars} / {card.total_pillars}` PASS",
        f"- **v3 Result Batches**: `{card.batches_passed} / {card.batches_checked}` PASS",
        "",
        "## Playable Pillars",
        "",
        "| Pillar | Status | Evidence |",
        "| :--- | :---: | :--- |",
    ]
    for p in card.pillars:
        lines.append(f"| {p.title} | `{p.status}` | {p.evidence} |")

    lines.extend([
        "",
        "## v3 Result Hygiene Checks",
        "",
        "| Result Dir | Status | Files | Violations |",
        "| :--- | :---: | :---: | :--- |",
    ])
    for b in card.batch_results:
        st = "PASS" if b.passed else "FAIL"
        v_str = "None" if not b.violations else "; ".join(b.violations)
        lines.append(f"| `{b.result_dir}` | `{st}` | {b.zip_file_count} | {v_str} |")

    if card.blocking_reasons:
        lines.extend(["", "## Blocking Reasons", ""])
        for reason in card.blocking_reasons:
            lines.append(f"- {reason}")
    return "\n".join(lines) + "\n"


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Viewtiful Joe v3 Playable-Readiness Scorecard & resultXXXX Hygiene Gate"
    )
    parser.add_argument("--result-dir", type=Path, action="append", default=[], help="Path to resultXXXX folder")
    parser.add_argument("--rules-file", type=Path, default=None, help="Optional 00_PROJECT_RULES.txt path")
    parser.add_argument("--evidence-json", type=Path, default=None, help="JSON map of playable pillar evidence")
    parser.add_argument("--json-out", type=Path, default=None, help="Write JSON scorecard to path")
    parser.add_argument("--md-out", type=Path, default=None, help="Write Markdown scorecard to path")
    args = parser.parse_args(argv)

    protected = vj_v3_load_protected_files(args.rules_file)
    batch_results = [vj_v3_validate_result_dir(d, protected_files=protected) for d in args.result_dir]

    evidence_map: dict[str, dict[str, Any]] = {}
    if args.evidence_json is not None and args.evidence_json.is_file():
        evidence_map = json.loads(args.evidence_json.read_text(encoding="utf-8"))

    scorecard = vj_v3_evaluate_playable_readiness(evidence_map, batch_results)
    payload = dataclasses.asdict(scorecard)

    if args.json_out is not None:
        args.json_out.parent.mkdir(parents=True, exist_ok=True)
        args.json_out.write_text(json.dumps(payload, indent=2) + "\n", encoding="utf-8")
    if args.md_out is not None:
        args.md_out.parent.mkdir(parents=True, exist_ok=True)
        args.md_out.write_text(vj_v3_format_markdown_scorecard(scorecard), encoding="utf-8")

    print(json.dumps({
        "phase5_and_git_release_unlocked": scorecard.phase5_and_git_release_unlocked,
        "passed_pillars": scorecard.passed_pillars,
        "total_pillars": scorecard.total_pillars,
        "batches_passed": scorecard.batches_passed,
        "batches_checked": scorecard.batches_checked,
    }, indent=2))
    return 0 if scorecard.phase5_and_git_release_unlocked else 1


if __name__ == "__main__":
    raise SystemExit(main())

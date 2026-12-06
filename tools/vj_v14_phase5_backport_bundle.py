#!/usr/bin/env python3
"""
VjV14 Phase 5 Clean-Room Template Backport Packager (DEC-051 / DEC-053).

Pure Python 3.11+ standard library only. Zero copyrighted assets. Zero local drive paths.

Consumes the 12 approved clean-room modules from `v12_backport_verify.json`,
re-verifies clean-room hygiene:
  - Zero hardcoded game IDs (e.g. GVFJ08)
  - Zero hardcoded GameCube MEM1 virtual addresses (0x80xxxxxx)
  - Zero local host drive or user home paths
  - Zero copyrighted extensions (.iso/.gcm/.dol/.rel/.wad/.rvz/.bin/.rom/.elf)
  - Zero <windows.h> includes in public .hpp headers

Exports a deterministic ZIP archive (`build/phase5_cleanroom_backport.zip`) with
fixed ZIP timestamps and sorted archive paths, plus a manifest JSON ready to drop
into `ngc-winport-template`. Supports `--dry-run` and `--mock-self-test`.
"""
from __future__ import annotations

import argparse
import dataclasses
import hashlib
import json
import re
import sys
import tempfile
import zipfile
from pathlib import Path, PurePosixPath, PureWindowsPath
from typing import Any

VJV14_DETERMINISTIC_ZIP_TIME: tuple[int, int, int, int, int, int] = (2026, 1, 1, 0, 0, 0)

VJV14_FORBIDDEN_EXTENSIONS: tuple[str, ...] = (
    ".iso",
    ".gcm",
    ".dol",
    ".rel",
    ".wad",
    ".rvz",
    ".bin",
    ".rom",
    ".elf",
)

VJV14_DEFAULT_APPROVED_12: tuple[str, ...] = (
    "src/runtime/vj_v7_frame_pacer_sync.hpp",
    "src/runtime/vj_v7_frame_pacer_sync.cpp",
    "src/runtime/vj_v8_audio_ring_resiliency.hpp",
    "src/runtime/vj_v8_audio_ring_resiliency.cpp",
    "src/runtime/vj_v13_cleanroom_savestate_base.hpp",
    "src/runtime/vj_v13_cleanroom_savestate_base.cpp",
    "src/launcher/vj_v13_cleanroom_launcher_settings.hpp",
    "src/launcher/vj_v13_cleanroom_launcher_settings.cpp",
    "src/gfx/vj_v8_shader_uniform_bridge.hpp",
    "src/gfx/vj_v8_shader_uniform_bridge.cpp",
    "src/runtime/vj_v9_soak_telemetry_recorder.hpp",
    "src/runtime/vj_v9_soak_telemetry_recorder.cpp",
)

# Clean-room contamination patterns
_RE_GAME_ID = re.compile(r"\bGVF[JEP]08\b", re.IGNORECASE)
_RE_MEM1_ADDR = re.compile(r"\b0x(?:80[0-9a-f]{6}|81[0-7][0-9a-f]{5})[ul]*\b", re.IGNORECASE)
_RE_WIN_DRIVE_PATH = re.compile(r"(?<![A-Za-z0-9_])[A-Za-z]:[\\/]")
_RE_UNIX_HOME_PATH = re.compile(r"(?:/Users/|/home/)[A-Za-z0-9_.-]+")
_RE_WINDOWS_H = re.compile(r"#\s*include\s*[<\"]windows\.h[>\"]", re.IGNORECASE)


@dataclasses.dataclass
class VjV14FileAuditResult:
    rel_path: str
    exists: bool
    size_bytes: int
    sha256: str
    violations: list[str]

    @property
    def passed(self) -> bool:
        return self.exists and len(self.violations) == 0


def vj_v14_extract_approved_paths(verify_json_path: Path) -> list[str]:
    """Parse approved module paths from v12_backport_verify.json."""
    return _extract_approved_paths(json.loads(verify_json_path.read_text(encoding="utf-8")))


def _extract_approved_paths(raw: Any) -> list[str]:
    if not isinstance(raw, dict):
        raise ValueError("Expected an approval report JSON object")

    paths: list[str] = []
    if isinstance(raw.get("approved_files"), list):
        for item in raw["approved_files"]:
            if isinstance(item, str) and item.strip():
                paths.append(item.strip().replace("\\", "/"))
            elif isinstance(item, dict) and item.get("approved") is not False and not item.get("violations"):
                p = item.get("file") or item.get("path") or item.get("rel_path")
                if isinstance(p, str) and p.strip():
                    paths.append(p.strip().replace("\\", "/"))

    for key in (() if "approved_files" in raw else ("candidates", "results", "files")):
        if not paths and isinstance(raw.get(key), list):
            for entry in raw[key]:
                if not isinstance(entry, dict):
                    continue
                verdict = str(entry.get("verdict", entry.get("status", ""))).upper()
                if verdict in ("PASS", "APPROVED", "OK"):
                    p = entry.get("file") or entry.get("path") or entry.get("rel_path")
                    if isinstance(p, str) and p.strip():
                        paths.append(p.strip().replace("\\", "/"))

    # Deduplicate while preserving deterministic sorted order
    return sorted(set(paths))


def vj_v14_audit_cleanroom_file(repo_root: Path, rel_path: str) -> VjV14FileAuditResult:
    return _audit_cleanroom_bytes(repo_root, rel_path)[0]


def _repo_file(repo_root: Path, rel_path: str) -> Path:
    rel = PurePosixPath(rel_path)
    if PureWindowsPath(rel_path).drive or rel.is_absolute() or any(
        part in ("", ".", "..") or any(char in part for char in '<>:"|?*')
        or part.endswith((" ", "."))
        for part in rel_path.split("/")
    ):
        raise ValueError("invalid_repo_relative_path")
    full_path = (repo_root / rel).resolve()
    if not full_path.is_relative_to(repo_root.resolve()):
        raise ValueError("path_outside_repo")
    return full_path


def _audit_cleanroom_bytes(repo_root: Path, rel_path: str) -> tuple[VjV14FileAuditResult, bytes]:
    norm_rel = rel_path.replace("\\", "/")
    lower_rel = norm_rel.lower()
    try:
        if lower_rel.endswith(VJV14_FORBIDDEN_EXTENSIONS):
            raise ValueError(f"forbidden_extension:{norm_rel}")
        if not lower_rel.endswith((".h", ".hpp", ".cpp")):
            raise ValueError("unsupported_source_extension")
        full_path = _repo_file(repo_root, norm_rel)
        if full_path.suffix.lower() != PurePosixPath(norm_rel).suffix.lower():
            raise ValueError("resolved_source_extension_mismatch")
        raw_bytes = full_path.read_bytes()
    except (OSError, RuntimeError, ValueError) as exc:
        violation = "missing_file" if isinstance(exc, FileNotFoundError) else str(exc)
        return VjV14FileAuditResult(norm_rel, False, 0, "", [violation]), b""

    violations: list[str] = []
    sha256 = hashlib.sha256(raw_bytes).hexdigest()
    try:
        text = raw_bytes.decode("utf-8")
    except UnicodeDecodeError:
        return VjV14FileAuditResult(norm_rel, True, len(raw_bytes), sha256, ["non_utf8_binary_content"]), b""
    if "\x00" in text:
        violations.append("non_utf8_binary_content")
    if match := _RE_GAME_ID.search(text):
        violations.append(f"hardcoded_game_id:{match[0].upper()}")
    if _RE_MEM1_ADDR.search(text):
        violations.append("hardcoded_mem1_address:0x80xxxxxx")
    if _RE_WIN_DRIVE_PATH.search(text) or _RE_UNIX_HOME_PATH.search(text):
        violations.append("local_host_path_detected")
    if lower_rel.endswith((".hpp", ".h")) and _RE_WINDOWS_H.search(text):
        violations.append("windows_h_in_header")

    return VjV14FileAuditResult(norm_rel, True, len(raw_bytes), sha256, violations), raw_bytes


def vj_v14_build_deterministic_zip(
    files: dict[str, bytes], out_zip: Path, manifest_bytes: bytes,
) -> str:
    """Write exactly the audited bytes, with fixed ZIP metadata and entry order."""
    entries = {**files, "phase5_cleanroom_backport_manifest.json": manifest_bytes}
    out_zip.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=out_zip.parent) as tmp:
        staged_zip = Path(tmp) / "bundle.zip"
        with zipfile.ZipFile(staged_zip, "w", compression=zipfile.ZIP_STORED) as zf:
            for rel, data in sorted(entries.items()):
                info = zipfile.ZipInfo(filename=rel, date_time=VJV14_DETERMINISTIC_ZIP_TIME)
                info.create_system = 3
                info.external_attr = 0o100644 << 16
                zf.writestr(info, data)
        sha256 = hashlib.sha256(staged_zip.read_bytes()).hexdigest()
        staged_zip.replace(out_zip)
    return sha256


def _write_markdown(manifest: dict[str, Any], path: Path) -> None:
    lines = [
        "# Phase 5 clean-room backport",
        "",
        f"- Verdict `{manifest['verdict']}`",
        f"- Approved sources `{manifest['module_count'] - manifest['rejected_count']}`",
        f"- Rejections `{manifest['rejected_count']}`",
        f"- Archive SHA-256 `{manifest['bundle_zip_sha256'] or 'unavailable'}`",
        "",
        "| Module | SHA-256 |",
        "| --- | --- |",
    ]
    lines.extend(f"| `{module['rel_path']}` | `{module['sha256']}` |" for module in manifest["modules"])
    if manifest["blockers"]:
        lines.extend(["", "## Blockers", "", *(f"- {item}" for item in manifest["blockers"])])
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def vj_v14_run_backport_bundle(
    repo_root: Path,
    verify_json: Path,
    out_zip: Path,
    out_manifest: Path,
    dry_run: bool = False,
    expected_count: int = 12,
    evidence_source: str = "live_repo_backport",
    out_markdown: Path | None = None,
) -> dict[str, Any]:
    outputs = [out_zip.resolve(), out_manifest.resolve()]
    if out_markdown is not None:
        outputs.append(out_markdown.resolve())
    if len(set(outputs)) != len(outputs) or verify_json.resolve() in outputs:
        raise ValueError("Output paths must be distinct from each other and the approval report")

    blockers: list[str] = []
    try:
        approval = json.loads(verify_json.read_text(encoding="utf-8"))
        approved_paths = _extract_approved_paths(approval)
        if approval.get("passed") is False or str(approval.get("verdict", "")).upper() == "FAIL" or approval.get("rejected_count"):
            blockers.append("Approval report contains rejections or a failed verdict")
    except (OSError, ValueError) as exc:
        approved_paths = []
        blockers.append(f"Cannot read approval report: {exc}")

    settings_clean = False
    template_path = None
    try:
        template_path = _repo_file(repo_root, "config/game_settings.template.json")
        template = json.loads(template_path.read_text(encoding="utf-8"))
        settings_clean = isinstance(template, dict) and template.get("iso_path") == ""
    except (OSError, RuntimeError, ValueError) as exc:
        blockers.append(f"Cannot read launcher settings template: {exc}")
    if not settings_clean:
        blockers.append("Expected an empty iso_path in config/game_settings.template.json")

    audits: list[VjV14FileAuditResult] = []
    files: dict[str, bytes] = {}
    seen_paths: set[str] = set()
    for rel in approved_paths:
        audit, data = _audit_cleanroom_bytes(repo_root, rel)
        key = audit.rel_path.casefold()
        if key in seen_paths:
            audit.violations.append("duplicate_archive_path")
        seen_paths.add(key)
        if audit.passed:
            source = _repo_file(repo_root, rel)
            if source in outputs or template_path in outputs:
                raise ValueError("Output paths must be distinct from repository inputs")
            files[audit.rel_path] = data
        audits.append(audit)
    failed = [audit for audit in audits if not audit.passed]

    if len(audits) != expected_count:
        blockers.append(f"Expected {expected_count} approved clean-room modules, found {len(audits)}")
    for a in failed:
        blockers.append(f"{a.rel_path}: {', '.join(a.violations)}")

    verdict = "PASS" if (not blockers and len(audits) == expected_count) else "FAIL"
    manifest: dict[str, Any] = {
        "schema_version": "vj_v14_phase5_backport_v1",
        "target_template": "ngc-winport-template",
        "policy": "DEC-051_VULKAN_PRIMARY",
        "evidence_source": evidence_source,
        "dry_run": dry_run,
        "verdict": verdict,
        "module_count": len(audits),
        "rejected_count": len(failed),
        "rule1_clean_template_iso_path_empty": settings_clean,
        "modules": [dataclasses.asdict(a) for a in audits],
        "blockers": blockers,
    }

    manifest_bytes = (json.dumps(manifest, indent=2, sort_keys=True) + "\n").encode("utf-8")
    manifest["bundle_zip_path"] = ""
    manifest["bundle_zip_sha256"] = ""
    if verdict == "PASS" and not dry_run:
        manifest["bundle_zip_sha256"] = vj_v14_build_deterministic_zip(files, out_zip, manifest_bytes)
        manifest["bundle_zip_path"] = out_zip.as_posix()
    if not dry_run:
        out_manifest.parent.mkdir(parents=True, exist_ok=True)
        out_manifest.write_text(json.dumps(manifest, indent=2, sort_keys=True) + "\n", encoding="utf-8")
        if out_markdown is not None:
            _write_markdown(manifest, out_markdown)

    return manifest


def vj_v14_run_mock_self_test(out_dir: Path | None = None) -> dict[str, Any]:
    target_dir = out_dir if out_dir is not None else Path(tempfile.mkdtemp(prefix="vj_v14_backport_mock_"))
    mock_repo = target_dir / "_mock_repo"
    for rel in VJV14_DEFAULT_APPROVED_12:
        f = mock_repo / rel
        f.parent.mkdir(parents=True, exist_ok=True)
        if rel.endswith(".hpp"):
            f.write_text("#pragma once\n#include <cstdint>\nnamespace ngc { inline constexpr uint32_t kClean = 1u; }\n", encoding="utf-8")
        else:
            f.write_text("#include <cstdint>\nnamespace ngc { uint32_t clean_marker() noexcept { return 1u; } }\n", encoding="utf-8")

    template = mock_repo / "config" / "game_settings.template.json"
    template.parent.mkdir(parents=True, exist_ok=True)
    template.write_text('{"iso_path": ""}\n', encoding="utf-8")
    verify_json = target_dir / "v12_backport_verify.json"
    verify_json.write_text(
        json.dumps(
            {
                "verdict": "PASS",
                "approved_files": list(VJV14_DEFAULT_APPROVED_12),
                "rejected_count": 0,
            },
            indent=2,
        )
        + "\n",
        encoding="utf-8",
    )

    out_zip = target_dir / "phase5_cleanroom_backport.zip"
    out_manifest = target_dir / "phase5_cleanroom_backport_manifest.json"
    return vj_v14_run_backport_bundle(
        repo_root=mock_repo,
        verify_json=verify_json,
        out_zip=out_zip,
        out_manifest=out_manifest,
        dry_run=False,
        expected_count=12,
        evidence_source="mock_self_test",
    )


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="VjV14 Phase 5 Clean-Room Template Backport Bundler (ngc-winport-template)"
    )
    parser.add_argument("--repo", "--repo-root", type=Path, default=Path("."))
    parser.add_argument(
        "--verify-json",
        type=Path,
        default=None,
    )
    parser.add_argument(
        "--out-zip",
        type=Path,
        default=Path("build/phase5_cleanroom_backport.zip"),
    )
    parser.add_argument(
        "--json-out", "--out-manifest",
        type=Path,
        default=Path("build/phase5_cleanroom_backport_manifest.json"),
    )
    parser.add_argument("--md-out", type=Path)
    parser.add_argument("--dry-run", action="store_true")
    parser.add_argument("--mock-self-test", action="store_true")
    args = parser.parse_args(argv)

    if args.mock_self_test:
        res = vj_v14_run_mock_self_test(out_dir=args.out_zip.parent / "wave10_backport_mock")
        print(json.dumps({"verdict": res["verdict"], "module_count": res["module_count"], "bundle_zip_sha256": res["bundle_zip_sha256"]}, indent=2))
        return 0 if res["verdict"] == "PASS" else 1

    res = vj_v14_run_backport_bundle(
        repo_root=args.repo,
        verify_json=args.verify_json or args.repo / "build/wave9_live/backport/v12_backport_verify.json",
        out_zip=args.out_zip,
        out_manifest=args.json_out,
        out_markdown=args.md_out,
        dry_run=args.dry_run,
    )
    print(json.dumps({"verdict": res["verdict"], "module_count": res["module_count"], "rejected_count": res["rejected_count"], "blockers": res["blockers"]}, indent=2))
    return 0 if res["verdict"] == "PASS" else 1


if __name__ == "__main__":
    sys.exit(main())

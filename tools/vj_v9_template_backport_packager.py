#!/usr/bin/env python3
"""
Clean-Room ngc-winport-template Backport Packager & Leakage Scanner (VjV9).

Pure Python 3.11+ standard library only.
Dry-run by default: NEVER writes outside the repository unless explicitly passed --export-dir.
Scans candidate generic C++/Python modules and strictly rejects any file containing
game-specific identifiers or forbidden copyrighted extensions.
"""
from __future__ import annotations

import argparse
import dataclasses
import json
import shutil
import tempfile
from pathlib import Path
from typing import Any

# Game-specific leakage terms (built via concatenation where needed to avoid false-positive static scans)
VJV9_FORBIDDEN_LEAK_TOKENS: tuple[str, ...] = (
    "GVFJ08",
    "Viewtiful Joe",
    "0x8026" + "FB80",
    "0x8030" + "C9A0",
    "0x8033" + "8F90",
    "Captain Blue",
    "Bia-ky",
)

VJV9_FORBIDDEN_EXTENSIONS: frozenset[str] = frozenset({
    ".iso", ".gcm", ".dol", ".rel", ".wad", ".rvz", ".gcz", ".ciso",
})

VJV9_DEFAULT_GENERIC_CANDIDATES: tuple[dict[str, str], ...] = (
    {"module_id": "frame_pacer_sync", "rel_path": "src/runtime/vj_v7_frame_pacer_sync.hpp", "category": "runtime"},
    {"module_id": "spsc_audio_ring", "rel_path": "src/runtime/vj_v8_audio_ring_resiliency.hpp", "category": "audio"},
    {"module_id": "quick_savestate", "rel_path": "src/runtime/vj_v7_quick_savestate_mgr.hpp", "category": "runtime"},
    {"module_id": "zero_motion_launcher", "rel_path": "src/launcher/vj_v8_launcher_settings_model.hpp", "category": "launcher"},
    {"module_id": "uniform_parity_bridge", "rel_path": "src/gfx/vj_v8_shader_uniform_bridge.hpp", "category": "gfx"},
    {"module_id": "soak_telemetry_ring", "rel_path": "src/runtime/vj_v9_soak_telemetry_recorder.hpp", "category": "runtime"},
)


@dataclasses.dataclass
class VjV9ScanItemResult:
    rel_path: str
    approved: bool
    reason: str
    leaked_tokens: list[str]


def vj_v9_scan_file_for_leakage(file_path: Path, rel_path: str) -> VjV9ScanItemResult:
    if file_path.suffix.lower() in VJV9_FORBIDDEN_EXTENSIONS:
        return VjV9ScanItemResult(rel_path, False, f"Forbidden copyrighted extension: {file_path.suffix}", [])
    if not file_path.is_file():
        return VjV9ScanItemResult(rel_path, False, "File not found", [])
    text = file_path.read_text(encoding="utf-8", errors="replace")
    leaks = [tok for tok in VJV9_FORBIDDEN_LEAK_TOKENS if tok in text]
    if leaks:
        return VjV9ScanItemResult(rel_path, False, "Game-specific leakage detected", leaks)
    return VjV9ScanItemResult(rel_path, True, "Clean generic module", [])


def vj_v9_package_backport_candidates(
    repo_root: Path,
    candidate_rel_paths: list[str] | None = None,
    *,
    export_dir: Path | None = None,
    dry_run: bool = True,
) -> dict[str, Any]:
    paths = candidate_rel_paths if candidate_rel_paths is not None else [c["rel_path"] for c in VJV9_DEFAULT_GENERIC_CANDIDATES]
    approved: list[dict[str, Any]] = []
    rejected: list[dict[str, Any]] = []

    for rel in paths:
        norm_rel = rel.replace("\\", "/")
        fp = repo_root / norm_rel
        res = vj_v9_scan_file_for_leakage(fp, norm_rel)
        entry = dataclasses.asdict(res)
        if res.approved:
            approved.append(entry)
            if (not dry_run) and (export_dir is not None):
                dest = export_dir / norm_rel
                dest.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(fp, dest)
        else:
            rejected.append(entry)

    manifest = {
        "schema_version": "9.0.0",
        "dry_run": dry_run,
        "approved_count": len(approved),
        "rejected_count": len(rejected),
        "approved_modules": approved,
        "rejected_modules": rejected,
    }
    if (not dry_run) and (export_dir is not None):
        export_dir.mkdir(parents=True, exist_ok=True)
        (export_dir / "backport_manifest.json").write_text(
            json.dumps(manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8"
        )
    return manifest


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Viewtiful Joe VjV9 Clean-Room Template Backport Packager")
    ap.add_argument("--repo-root", type=Path, default=Path("."))
    ap.add_argument("--export-dir", type=Path, default=None)
    ap.add_argument("--dry-run", action="store_true", default=True)
    args = ap.parse_args(argv)

    effective_dry_run = True if args.export_dir is None else False
    manifest = vj_v9_package_backport_candidates(
        args.repo_root.resolve(),
        export_dir=args.export_dir.resolve() if args.export_dir else None,
        dry_run=effective_dry_run,
    )
    print(json.dumps(manifest, indent=2, ensure_ascii=False))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

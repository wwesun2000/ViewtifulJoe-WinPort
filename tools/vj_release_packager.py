#!/usr/bin/env python3
"""
Zero-copyright portable Windows release packager & SHA256 compliance gate
for Viewtiful Joe: Revival (GVFJ08) WinPort.

Stages:
  - Release executables (e.g., vj_port.exe) from --build-dir
  - config/game_settings.template.json (strictly verifying iso_path == "")
  - assets/locales/ (UTF-8 JSON locale dictionaries & patches)
  - Documentation (README*.md, docs/*.md)

Hard Compliance Gate:
  - Rejects ANY forbidden copyrighted/firmware/game-archive extension
    (.iso, .gcm, .ciso, .gcz, .rvz, .wia, .wbfs, .wux, .dol, .rel, .elf,
     .gci, .bnr, .sav, .bin, .img, .rom, .eff, .bkr, .sbb, .tpl, .blk,
     .pcm, .h4m, .mt2, .dat) or forbidden filename (main.dol, ipl*.bin, *bios*).
  - Generates deterministic SHA256SUMS.txt inside the staged bundle and
    alongside the final portable .zip archive.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import shutil
import sys
import zipfile
from dataclasses import asdict, dataclass, field
from pathlib import Path

FORBIDDEN_EXTS: set[str] = {
    ".iso", ".gcm", ".ciso", ".gcz", ".rvz", ".wia", ".wbfs", ".wux",
    ".dol", ".rel", ".elf", ".gci", ".bnr", ".sav", ".bin", ".img", ".rom",
    ".eff", ".bkr", ".sbb", ".tpl", ".blk", ".pcm", ".h4m", ".mt2", ".dat",
}

FORBIDDEN_NAMES_RE = re.compile(
    r"(main\.dol|apploader\.img|opening\.bnr|ipl.*\.bin|dsp_.*\.bin|.*bios.*)",
    re.IGNORECASE,
)


class ComplianceError(RuntimeError):
    """Raised when a forbidden asset or invalid release template is detected."""


@dataclass
class PackageResult:
    ok: bool
    zip_path: str
    sha256sums_path: str
    zip_sha256: str
    staged_file_count: int
    staged_files: list[str] = field(default_factory=list)
    errors: list[str] = field(default_factory=list)


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def assert_path_compliant(path: Path, rel_label: str | None = None) -> None:
    label = rel_label or path.as_posix()
    ext = path.suffix.lower()
    if ext in FORBIDDEN_EXTS:
        raise ComplianceError(f"Forbidden asset extension '{ext}' rejected: {label}")
    if FORBIDDEN_NAMES_RE.search(path.name):
        raise ComplianceError(f"Forbidden asset filename rejected: {label}")


def verify_settings_template(template_path: Path) -> None:
    if not template_path.is_file():
        raise ComplianceError(f"Missing required template: {template_path}")
    raw = template_path.read_bytes()
    if raw.startswith(b"\xef\xbb\xbf"):
        raise ComplianceError(f"UTF-8 BOM is forbidden in {template_path}")
    try:
        data = json.loads(raw.decode("utf-8"))
    except (UnicodeDecodeError, json.JSONDecodeError) as exc:
        raise ComplianceError(f"Invalid JSON in {template_path}: {exc}") from exc

    if not isinstance(data, dict):
        raise ComplianceError("game_settings.template.json must be a JSON object")
    if "iso_path" not in data:
        raise ComplianceError("game_settings.template.json missing required 'iso_path' key")
    if data["iso_path"] != "":
        raise ComplianceError(
            f"game_settings.template.json must have empty iso_path (got {data['iso_path']!r})"
        )


def audit_directory_tree(root: Path) -> None:
    for p in sorted(root.rglob("*")):
        if p.is_file():
            assert_path_compliant(p, p.relative_to(root).as_posix())


def _copy_file_checked(src: Path, dst: Path, rel_label: str) -> None:
    assert_path_compliant(src, rel_label)
    dst.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(src, dst)


def package_release(
    repo: Path,
    build_dir: Path,
    out_dir: Path,
    version: str = "v1.0.0",
    stage_dir: Path | None = None,
) -> PackageResult:
    repo = repo.resolve()
    build_dir = build_dir.resolve()
    out_dir = out_dir.resolve()
    out_dir.mkdir(parents=True, exist_ok=True)

    bundle_name = f"ViewtifulJoe_WinPort_{version}_win64"
    staging = (stage_dir.resolve() if stage_dir else (out_dir / f"_stage_{bundle_name}"))
    if staging.exists():
        shutil.rmtree(staging)
    staging.mkdir(parents=True, exist_ok=True)

    # 1. Verify & stage config/game_settings.template.json
    template_src = repo / "config" / "game_settings.template.json"
    verify_settings_template(template_src)
    _copy_file_checked(
        template_src,
        staging / "config" / "game_settings.template.json",
        "config/game_settings.template.json",
    )

    # 2. Stage release executables (and audit entire build_dir for accidental forbidden files)
    if not build_dir.is_dir():
        raise ComplianceError(f"Missing build directory: {build_dir}")
    audit_directory_tree(build_dir)
    exes = sorted(p for p in build_dir.glob("*.exe") if p.is_file())
    if not exes:
        raise ComplianceError(f"No release .exe artifacts found in {build_dir}")
    for exe in exes:
        _copy_file_checked(exe, staging / exe.name, exe.name)

    # 3. Stage assets/locales/
    locales_src = repo / "assets" / "locales"
    if locales_src.is_dir():
        audit_directory_tree(locales_src)
        for p in sorted(locales_src.rglob("*")):
            if p.is_file():
                rel = p.relative_to(repo).as_posix()
                _copy_file_checked(p, staging / rel, rel)

    # 4. Stage top-level README* and docs/*.md
    for readme in sorted(repo.glob("README*.md")):
        if readme.is_file():
            _copy_file_checked(readme, staging / readme.name, readme.name)
    docs_src = repo / "docs"
    if docs_src.is_dir():
        audit_directory_tree(docs_src)
        for doc in sorted(docs_src.rglob("*.md")):
            if doc.is_file():
                rel = doc.relative_to(repo).as_posix()
                _copy_file_checked(doc, staging / rel, rel)

    # 5. Final full-tree compliance audit on staged directory
    audit_directory_tree(staging)

    # 6. Compute deterministic SHA256SUMS.txt
    staged_files = sorted(
        p.relative_to(staging).as_posix()
        for p in staging.rglob("*")
        if p.is_file()
    )
    sum_lines = [f"{sha256_file(staging / rel)}  {rel}" for rel in staged_files]
    sums_text = "\n".join(sum_lines) + "\n"
    staged_sums_path = staging / "SHA256SUMS.txt"
    staged_sums_path.write_text(sums_text, encoding="utf-8")

    # 7. Create portable .zip archive with deterministic entry ordering
    zip_path = out_dir / f"{bundle_name}.zip"
    all_zip_entries = staged_files + ["SHA256SUMS.txt"]
    with zipfile.ZipFile(zip_path, "w", compression=zipfile.ZIP_DEFLATED) as zf:
        for rel in all_zip_entries:
            zf.write(staging / rel, arcname=f"{bundle_name}/{rel}")

    zip_hash = sha256_file(zip_path)
    out_sums_path = out_dir / "SHA256SUMS.txt"
    out_sums_path.write_text(f"{zip_hash}  {zip_path.name}\n" + sums_text, encoding="utf-8")

    if stage_dir is None:
        shutil.rmtree(staging, ignore_errors=True)

    return PackageResult(
        ok=True,
        zip_path=str(zip_path),
        sha256sums_path=str(out_sums_path),
        zip_sha256=zip_hash,
        staged_file_count=len(all_zip_entries),
        staged_files=all_zip_entries,
    )


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Zero-copyright portable Windows release packager with SHA256 gate."
    )
    parser.add_argument("--repo", type=Path, default=Path("."), help="Repository root")
    parser.add_argument("--build-dir", type=Path, required=True, help="Release EXE directory")
    parser.add_argument("--out-dir", type=Path, required=True, help="Output directory for ZIP & SHA256SUMS")
    parser.add_argument("--version", type=str, default="v1.0.0", help="Release version tag")
    args = parser.parse_args(argv)

    try:
        res = package_release(args.repo, args.build_dir, args.out_dir, version=args.version)
        print(json.dumps(asdict(res), ensure_ascii=False, indent=2))
        return 0
    except ComplianceError as exc:
        err = PackageResult(
            ok=False,
            zip_path="",
            sha256sums_path="",
            zip_sha256="",
            staged_file_count=0,
            errors=[str(exc)],
        )
        print(json.dumps(asdict(err), ensure_ascii=False, indent=2))
        return 1


if __name__ == "__main__":
    sys.exit(main())

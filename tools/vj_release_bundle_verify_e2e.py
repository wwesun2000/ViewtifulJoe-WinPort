#!/usr/bin/env python3
"""
End-to-End Dry-Run Release Packaging + Hygiene Smoke Verifier for Viewtiful Joe WinPort.

Assembles a clean mock or real dist staging bundle (`exe`, `assets/locales/*.json`,
`config/game_settings.template.json`, `docs/`, `README.md`), generates deterministic
`SHA256SUMS.txt`, creates the portable release ZIP, and runs post-package smoke +
zero-copyright + `iso_path == ""` verification.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import shutil
import sys
import tempfile
import zipfile
from pathlib import Path
from typing import Iterable

FORBIDDEN_EXTS: frozenset[str] = frozenset({
    ".iso", ".gcm", ".ciso", ".gcz", ".rvz", ".wia", ".wbfs", ".wux",
    ".dol", ".rel", ".elf", ".gci", ".bnr", ".sav", ".bin", ".img", ".rom",
    ".eff", ".bkr", ".sbb", ".tpl", ".blk", ".pcm", ".h4m", ".mt2", ".dat",
})

FORBIDDEN_NAMES_RE = re.compile(
    r"(main\.dol|apploader\.img|opening\.bnr|ipl.*\.bin|dsp_.*\.bin|.*bios.*)",
    re.IGNORECASE,
)

DRIVE_LETTER_RE = re.compile(r"[A-Za-z]:[\\/]")


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def parse_sha256sums(sums_path: Path) -> dict[str, str]:
    mapping: dict[str, str] = {}
    for line in sums_path.read_text(encoding="utf-8").splitlines():
        line = line.strip()
        if not line:
            continue
        parts = line.split(None, 1)
        if len(parts) == 2:
            mapping[parts[1].strip().lstrip("*")] = parts[0].lower()
    return mapping


def _is_forbidden_path(rel_path: Path) -> bool:
    return (rel_path.suffix.lower() in FORBIDDEN_EXTS) or bool(FORBIDDEN_NAMES_RE.search(rel_path.name))


def _strip_top_bundle_dir(arcname: str) -> str:
    norm = arcname.replace("\\", "/").lstrip("/")
    parts = norm.split("/", 1)
    if len(parts) == 2 and parts[0].startswith("ViewtifulJoe_WinPort_"):
        return parts[1]
    return norm


def _count_locale_entries(doc: object) -> int:
    if isinstance(doc, dict):
        if isinstance(doc.get("entries"), dict):
            return len(doc["entries"])
        if isinstance(doc.get("strings"), dict):
            return len(doc["strings"])
        return len(doc)
    return 0


def build_mock_release_inputs(mock_root: Path) -> tuple[Path, Path]:
    """Creates a clean mock repo + build directory for dry-run E2E packaging."""
    repo_dir = mock_root / "repo"
    build_dir = mock_root / "build"
    (repo_dir / "config").mkdir(parents=True, exist_ok=True)
    (repo_dir / "assets" / "locales").mkdir(parents=True, exist_ok=True)
    (repo_dir / "docs").mkdir(parents=True, exist_ok=True)
    build_dir.mkdir(parents=True, exist_ok=True)

    # Minimal synthetic executable stub (no copyrighted data)
    (build_dir / "vj_port.exe").write_bytes(b"MZ" + b"\x00" * 62)

    template_obj = {
        "iso_path": "",
        "backend": "vulkan",
        "width": 1920,
        "height": 1080,
        "efb_scale": 3,
        "ui_locale": "zh_CN",
    }
    (repo_dir / "config" / "game_settings.template.json").write_text(
        json.dumps(template_obj, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
    )

    for loc, title in [("zh_CN", "开始游戏"), ("en_US", "Start Game"), ("ja_JP", "ゲーム開始")]:
        (repo_dir / "assets" / "locales" / f"{loc}.json").write_text(
            json.dumps({"entries": {"ui.launch": title}}, ensure_ascii=False, indent=2) + "\n",
            encoding="utf-8",
        )

    (repo_dir / "README.md").write_text("# Viewtiful Joe WinPort Dry-Run\n", encoding="utf-8")
    (repo_dir / "docs" / "USER_GUIDE.md").write_text("# User Guide\n", encoding="utf-8")
    return repo_dir, build_dir


def assemble_release_bundle(
    repo_dir: Path,
    build_dir: Path,
    out_dir: Path,
    version: str = "v1.0.0-dryrun",
) -> dict:
    repo_dir = repo_dir.resolve()
    build_dir = build_dir.resolve()
    out_dir = out_dir.resolve()
    out_dir.mkdir(parents=True, exist_ok=True)

    bundle_name = f"ViewtifulJoe_WinPort_{version}"
    stage_root = out_dir / "_stage" / bundle_name
    if stage_root.exists():
        shutil.rmtree(stage_root)
    stage_root.mkdir(parents=True, exist_ok=True)

    errors: list[str] = []
    staged_rel_paths: list[str] = []

    def copy_checked(src: Path, rel_dst: str) -> None:
        rel_p = Path(rel_dst)
        if _is_forbidden_path(rel_p):
            errors.append(f"forbidden_staged_asset:{rel_dst}")
            return
        dst = stage_root / rel_p
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(src, dst)
        staged_rel_paths.append(rel_p.as_posix())

    # 1. Executables
    exes = sorted(p for p in build_dir.glob("*.exe") if p.is_file())
    if not exes:
        errors.append("missing_build_exe")
    for exe in exes:
        copy_checked(exe, exe.name)

    # 2. Clean config template
    tmpl_src = repo_dir / "config" / "game_settings.template.json"
    if not tmpl_src.is_file():
        errors.append("missing_game_settings_template_json")
    else:
        copy_checked(tmpl_src, "config/game_settings.template.json")

    # 3. Locales
    locales_dir = repo_dir / "assets" / "locales"
    if locales_dir.is_dir():
        for p in sorted(locales_dir.glob("*.json")):
            if p.is_file():
                copy_checked(p, f"assets/locales/{p.name}")

    # 4. Docs & README
    for readme in sorted(repo_dir.glob("README*.md")):
        if readme.is_file():
            copy_checked(readme, readme.name)
    docs_dir = repo_dir / "docs"
    if docs_dir.is_dir():
        for doc in sorted(docs_dir.glob("*.md")):
            if doc.is_file():
                copy_checked(doc, f"docs/{doc.name}")

    # 5. Internal SHA256SUMS.txt
    inner_sums_lines: list[str] = []
    for rel in sorted(staged_rel_paths):
        digest = sha256_file(stage_root / rel)
        inner_sums_lines.append(f"{digest}  {rel}")
    inner_sums_path = stage_root / "SHA256SUMS.txt"
    inner_sums_path.write_text("\n".join(inner_sums_lines) + "\n", encoding="utf-8")

    # 6. Portable ZIP
    zip_path = out_dir / f"{bundle_name}.zip"
    with zipfile.ZipFile(zip_path, "w", zipfile.ZIP_DEFLATED) as zf:
        for file_path in sorted(stage_root.rglob("*")):
            if file_path.is_file():
                arcname = f"{bundle_name}/{file_path.relative_to(stage_root).as_posix()}"
                zf.write(file_path, arcname=arcname)

    zip_sha256 = sha256_file(zip_path)
    outer_sums_path = out_dir / "SHA256SUMS.txt"
    outer_sums_path.write_text(f"{zip_sha256}  {zip_path.name}\n", encoding="utf-8")

    return {
        "ok": len(errors) == 0,
        "zip_path": str(zip_path),
        "sha256sums_path": str(outer_sums_path),
        "zip_sha256": zip_sha256,
        "staged_count": len(staged_rel_paths),
        "errors": errors,
    }


def smoke_verify_release_zip(zip_path: Path, sha256sums_path: Path) -> dict:
    errors: list[str] = []
    zip_path = zip_path.resolve()
    sha256sums_path = sha256sums_path.resolve()

    if not zip_path.is_file():
        return {"ok": False, "errors": ["zip_not_found"]}
    if not sha256sums_path.is_file():
        return {"ok": False, "errors": ["sha256sums_not_found"]}

    actual_sha = sha256_file(zip_path)
    sums = parse_sha256sums(sha256sums_path)
    expected_sha = sums.get(zip_path.name)
    if expected_sha is None:
        errors.append("zip_not_listed_in_sha256sums")
    elif expected_sha != actual_sha:
        errors.append(f"sha256_mismatch:expected={expected_sha}:actual={actual_sha}")

    if not zipfile.is_zipfile(zip_path):
        errors.append("invalid_zip_archive")
        return {"ok": False, "zip_sha256": actual_sha, "errors": errors}

    has_exe = False
    has_readme = False
    has_template = False
    has_inner_sums = False
    locale_counts: dict[str, int] = {}

    with zipfile.ZipFile(zip_path, "r") as zf:
        bad = zf.testzip()
        if bad is not None:
            errors.append(f"corrupt_zip_member:{bad}")

        for info in zf.infolist():
            if info.is_dir():
                continue
            rel = _strip_top_bundle_dir(info.filename)
            p = Path(rel)
            if _is_forbidden_path(p):
                errors.append(f"forbidden_asset_in_zip:{rel}")

            if p.suffix.lower() == ".exe":
                has_exe = True
            if p.name.startswith("README") and p.suffix.lower() == ".md":
                has_readme = True
            if rel == "SHA256SUMS.txt":
                has_inner_sums = True

            if rel == "config/game_settings.template.json":
                has_template = True
                raw = zf.read(info)
                if raw.startswith(b"\xef\xbb\xbf"):
                    errors.append("template_has_utf8_bom")
                else:
                    try:
                        text = raw.decode("utf-8")
                        if DRIVE_LETTER_RE.search(text):
                            errors.append("template_contains_drive_path")
                        cfg = json.loads(text)
                        if not isinstance(cfg, dict) or cfg.get("iso_path") != "":
                            errors.append("template_iso_path_not_empty")
                    except Exception as exc:
                        errors.append(f"template_invalid_json:{exc}")

            if rel.startswith("assets/locales/") and p.suffix.lower() == ".json":
                try:
                    doc = json.loads(zf.read(info).decode("utf-8"))
                    locale_counts[rel] = _count_locale_entries(doc)
                except Exception as exc:
                    errors.append(f"invalid_locale_json:{rel}:{exc}")

    if not has_exe:
        errors.append("missing_exe")
    if not has_readme:
        errors.append("missing_readme")
    if not has_template:
        errors.append("missing_template")
    if not has_inner_sums:
        errors.append("missing_inner_sha256sums")
    if len(locale_counts) >= 2 and len(set(locale_counts.values())) != 1:
        errors.append(f"asymmetric_locale_counts:{locale_counts}")

    return {
        "ok": len(errors) == 0,
        "zip_path": str(zip_path),
        "zip_sha256": actual_sha,
        "locale_counts": locale_counts,
        "errors": errors,
    }


def verify_release_bundle_e2e(
    repo_dir: Path,
    build_dir: Path,
    out_dir: Path,
    version: str = "v1.0.0-e2e",
) -> dict:
    pkg = assemble_release_bundle(repo_dir, build_dir, out_dir, version=version)
    if not pkg["ok"]:
        return {"ok": False, "stage": "package", "package": pkg, "smoke": None}
    smoke = smoke_verify_release_zip(Path(pkg["zip_path"]), Path(pkg["sha256sums_path"]))
    return {"ok": smoke["ok"], "stage": "smoke", "package": pkg, "smoke": smoke}


def main(argv: Iterable[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="End-to-End Dry-Run Release Packaging + Hygiene Smoke Verifier"
    )
    parser.add_argument("--dry-run", action="store_true", help="Assemble and verify a mock staging bundle")
    parser.add_argument("--repo", type=Path, default=None, help="Repository root")
    parser.add_argument("--build-dir", type=Path, default=None, help="Build output directory with .exe")
    parser.add_argument("--out-dir", type=Path, default=None, help="Output directory for ZIP + SHA256SUMS.txt")
    parser.add_argument("--version", default="v1.0.0", help="Release version tag")
    args = parser.parse_args(list(argv) if argv is not None else None)

    if args.dry_run:
        with tempfile.TemporaryDirectory() as tmp:
            tmp_p = Path(tmp)
            repo_dir, build_dir = build_mock_release_inputs(tmp_p)
            out_dir = args.out_dir if args.out_dir is not None else (tmp_p / "dist")
            report = verify_release_bundle_e2e(repo_dir, build_dir, out_dir, version=args.version)
            print(json.dumps(report, ensure_ascii=False, indent=2))
            return 0 if report["ok"] else 1

    if args.repo is None or args.build_dir is None or args.out_dir is None:
        parser.error("Provide --dry-run or all of --repo, --build-dir, --out-dir")

    report = verify_release_bundle_e2e(args.repo, args.build_dir, args.out_dir, version=args.version)
    print(json.dumps(report, ensure_ascii=False, indent=2))
    return 0 if report["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())

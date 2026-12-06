#!/usr/bin/env python3
"""
CI Release Artifact Post-Package Smoke & Zero-Copyright Gate Verifier.
Verifies a packaged portable Windows release ZIP (or --dist-dir) against
SHA256SUMS.txt, enforcing:
  1. Valid ZIP archive & exact SHA-256 checksum match.
  2. ZERO forbidden disc/firmware/game-asset extensions (.iso, .dol, .rel, etc.).
  3. config/game_settings.template.json exists, valid UTF-8 JSON (no BOM), iso_path == "".
  4. Valid UTF-8 JSONs under assets/locales/*.json with symmetric entry counts.
  5. Required executables (.exe) and documentation (README*.md) are present.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import sys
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
            digest, name = parts[0].lower(), parts[1].strip().lstrip("*")
            mapping[name] = digest
    return mapping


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


def verify_artifact(
    zip_path: Path,
    sha256sums_path: Path | None = None,
) -> dict:
    errors: list[str] = []
    zip_path = zip_path.resolve()

    if not zip_path.is_file():
        return {"ok": False, "zip_path": str(zip_path), "errors": ["zip_file_not_found"]}

    actual_zip_sha256 = sha256_file(zip_path)
    if sha256sums_path is not None:
        sums_p = sha256sums_path.resolve()
        if not sums_p.is_file():
            errors.append(f"sha256sums_not_found: {sums_p}")
        else:
            sums = parse_sha256sums(sums_p)
            expected = sums.get(zip_path.name)
            if expected is None:
                errors.append(f"zip_not_listed_in_sha256sums: {zip_path.name}")
            elif expected != actual_zip_sha256:
                errors.append(
                    f"sha256_mismatch: expected={expected} actual={actual_zip_sha256}"
                )

    if not zipfile.is_zipfile(zip_path):
        errors.append("invalid_zip_archive")
        return {"ok": False, "zip_path": str(zip_path), "zip_sha256": actual_zip_sha256, "errors": errors}

    has_exe = False
    has_readme = False
    has_template = False
    locale_counts: dict[str, int] = {}
    entry_count = 0

    with zipfile.ZipFile(zip_path, "r") as zf:
        bad_member = zf.testzip()
        if bad_member is not None:
            errors.append(f"corrupt_zip_member: {bad_member}")

        for info in zf.infolist():
            if info.is_dir():
                continue
            entry_count += 1
            rel = _strip_top_bundle_dir(info.filename)
            p = Path(rel)
            ext = p.suffix.lower()

            if ext in FORBIDDEN_EXTS or FORBIDDEN_NAMES_RE.search(p.name):
                errors.append(f"forbidden_asset_in_zip: {rel}")

            if ext == ".exe":
                has_exe = True
            if p.name.startswith("README") and ext == ".md":
                has_readme = True

            if rel == "config/game_settings.template.json":
                has_template = True
                raw = zf.read(info)
                if raw.startswith(b"\xef\xbb\xbf"):
                    errors.append("template_has_utf8_bom")
                else:
                    try:
                        cfg = json.loads(raw.decode("utf-8"))
                        if not isinstance(cfg, dict) or cfg.get("iso_path") != "":
                            errors.append(
                                f"template_iso_path_not_empty: {cfg.get('iso_path')!r}"
                                if isinstance(cfg, dict)
                                else "template_not_json_object"
                            )
                    except Exception as exc:
                        errors.append(f"template_invalid_json: {exc}")

            if rel.startswith("assets/locales/") and ext == ".json":
                raw = zf.read(info)
                try:
                    loc_doc = json.loads(raw.decode("utf-8"))
                    locale_counts[rel] = _count_locale_entries(loc_doc)
                except Exception as exc:
                    errors.append(f"invalid_locale_json:{rel}:{exc}")

    if not has_exe:
        errors.append("missing_release_executable")
    if not has_readme:
        errors.append("missing_readme_documentation")
    if not has_template:
        errors.append("missing_config_game_settings_template_json")

    if len(locale_counts) >= 2:
        unique_counts = set(locale_counts.values())
        if len(unique_counts) != 1:
            errors.append(f"asymmetric_locale_entry_counts: {locale_counts}")

    return {
        "ok": len(errors) == 0,
        "zip_path": str(zip_path),
        "zip_sha256": actual_zip_sha256,
        "entry_count": entry_count,
        "locale_counts": locale_counts,
        "errors": errors,
    }


def main(argv: Iterable[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Post-package CI smoke & zero-copyright gate verifier."
    )
    parser.add_argument("--zip", type=Path, default=None, help="Path to portable release ZIP")
    parser.add_argument("--dist-dir", type=Path, default=None, help="Directory containing ZIP + SHA256SUMS.txt")
    parser.add_argument("--sha256sums", type=Path, default=None, help="Optional path to SHA256SUMS.txt")
    args = parser.parse_args(list(argv) if argv is not None else None)

    zip_path = args.zip
    sums_path = args.sha256sums
    if zip_path is None and args.dist_dir is not None:
        zips = sorted(args.dist_dir.glob("*.zip"))
        if not zips:
            print(json.dumps({"ok": False, "errors": ["no_zip_in_dist_dir"]}, indent=2))
            return 1
        zip_path = zips[0]
        if sums_path is None and (args.dist_dir / "SHA256SUMS.txt").is_file():
            sums_path = args.dist_dir / "SHA256SUMS.txt"

    if zip_path is None:
        parser.error("Either --zip or --dist-dir is required")

    report = verify_artifact(zip_path, sums_path)
    print(json.dumps(report, ensure_ascii=False, indent=2))
    return 0 if report["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())

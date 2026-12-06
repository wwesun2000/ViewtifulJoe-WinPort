#!/usr/bin/env python3
"""Community HD Texture Pack Validator & Zero-Copyright Hash Audit CLI for Viewtiful Joe."""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import sys
from pathlib import Path
from typing import Any, Dict, List, Set

SUPPORTED_GAME_IDS: Set[str] = {"GVFJ08", "GVFE08", "GVFP08", "GVJJ08", "GVJE08", "GVJP08"}
ALLOWED_EXTENSIONS: Set[str] = {".png", ".dds", ".json"}
FORBIDDEN_EXTENSIONS: Set[str] = {
    ".iso", ".gcm", ".ciso", ".gcz", ".rvz", ".wia", ".wbfs", ".wux",
    ".dol", ".rel", ".elf", ".gci", ".bnr", ".sav", ".bin", ".img", ".rom",
    ".eff", ".bkr", ".sbb", ".tpl", ".blk", ".pcm", ".h4m", ".mt2", ".dat",
}

# Dolphin HD texture filename format:
# tex1_<W>x<H>_<tex_hash>[_<tlut_hash>]_<fmt>[_mip<N>].(png|dds)
DOLPHIN_TEX_RE = re.compile(
    r"^tex1_(?P<w>[1-9]\d{0,3})x(?P<h>[1-9]\d{0,3})_"
    r"(?P<tex>[0-9a-fA-F]{16})(?:_(?P<tlut>[0-9a-fA-F]{16}))?_"
    r"(?P<fmt>[0-9a-fA-F]{1,2})(?:_mip(?P<mip>\d{1,2}))?\.(?P<ext>png|dds)$"
)


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def is_safe_relative_path(rel: str) -> bool:
    if not rel or "\x00" in rel:
        return False
    norm = rel.replace("\\", "/")
    if norm.startswith("/") or re.match(r"^[A-Za-z]:", norm):
        return False
    parts = [p for p in norm.split("/") if p]
    return ".." not in parts


def validate_hd_pack(pack_dir: Path, verify_sha256: bool = True) -> Dict[str, Any]:
    pack_root = pack_dir.resolve()
    errors: List[str] = []
    warnings: List[str] = []
    valid_textures: List[Dict[str, Any]] = []

    if not pack_root.is_dir():
        return {
            "ok": False,
            "pack_dir": str(pack_dir),
            "errors": [f"Pack directory does not exist: {pack_dir}"],
            "warnings": [],
            "texture_count": 0,
            "textures": [],
        }

    manifest_path = pack_root / "pack.json"
    manifest: Dict[str, Any] = {}
    sha256_map: Dict[str, str] = {}

    if not manifest_path.is_file():
        errors.append("Missing required manifest: pack.json")
    else:
        raw = manifest_path.read_bytes()
        if raw.startswith(b"\xef\xbb\xbf"):
            errors.append("pack.json must be UTF-8 without BOM")
            raw = raw[3:]
        try:
            parsed = json.loads(raw.decode("utf-8"))
            if not isinstance(parsed, dict):
                errors.append("pack.json root must be a JSON object")
            else:
                manifest = parsed
        except (UnicodeDecodeError, json.JSONDecodeError) as exc:
            errors.append(f"Malformed pack.json: {exc}")

    if manifest:
        for req_key in ("schema_version", "pack_id", "name", "target_game_ids"):
            if req_key not in manifest:
                errors.append(f"pack.json missing required field '{req_key}'")
        if manifest.get("schema_version") != 1:
            errors.append("pack.json schema_version must be 1")
        gids = manifest.get("target_game_ids")
        if not isinstance(gids, list) or not gids:
            errors.append("pack.json target_game_ids must be a non-empty list")
        else:
            for gid in gids:
                if gid not in SUPPORTED_GAME_IDS:
                    errors.append(f"Unsupported target GameID in pack.json: {gid!r}")

        if "sha256" in manifest:
            if not isinstance(manifest["sha256"], dict):
                errors.append("pack.json 'sha256' field must be an object mapping relative paths to hex digests")
            else:
                for rel_key, digest in manifest["sha256"].items():
                    if not is_safe_relative_path(str(rel_key)):
                        errors.append(f"Unsafe path traversal or absolute path in pack.json sha256 map: {rel_key!r}")
                    elif not isinstance(digest, str) or not re.fullmatch(r"[0-9a-fA-F]{64}", digest):
                        errors.append(f"Invalid SHA-256 hex digest for {rel_key!r}")
                    else:
                        sha256_map[str(rel_key).replace("\\", "/")] = digest.lower()

        if "extra_paths" in manifest and isinstance(manifest["extra_paths"], list):
            for ep in manifest["extra_paths"]:
                if not is_safe_relative_path(str(ep)):
                    errors.append(f"Unsafe path traversal in pack.json extra_paths: {ep!r}")

    # Scan all files under pack_root
    seen_files: Dict[str, Path] = {}
    for p in sorted(pack_root.rglob("*")):
        if not p.is_file():
            continue
        rel_posix = p.relative_to(pack_root).as_posix()
        seen_files[rel_posix] = p
        ext = p.suffix.lower()

        if ext in FORBIDDEN_EXTENSIONS:
            errors.append(f"Forbidden copyrighted/binary asset rejected: {rel_posix}")
            continue

        if ext not in ALLOWED_EXTENSIONS:
            errors.append(f"Disallowed file extension '{ext}' in HD pack: {rel_posix}")
            continue

        if p.name == "pack.json" and p.parent == pack_root:
            continue

        if ext in (".png", ".dds"):
            m = DOLPHIN_TEX_RE.match(p.name)
            if not m:
                errors.append(f"Invalid Dolphin HD texture filename: {rel_posix}")
                continue
            valid_textures.append(
                {
                    "path": rel_posix,
                    "width": int(m.group("w")),
                    "height": int(m.group("h")),
                    "tex_hash": m.group("tex").lower(),
                    "tlut_hash": m.group("tlut").lower() if m.group("tlut") else None,
                    "gx_format": int(m.group("fmt"), 16),
                    "mip_level": int(m.group("mip")) if m.group("mip") else 0,
                    "extension": m.group("ext").lower(),
                    "size_bytes": p.stat().st_size,
                }
            )

    if verify_sha256 and sha256_map:
        for rel_posix, expected_hex in sha256_map.items():
            target = seen_files.get(rel_posix)
            if target is None:
                errors.append(f"SHA-256 listed file missing from pack: {rel_posix}")
            else:
                actual_hex = sha256_file(target)
                if actual_hex != expected_hex:
                    errors.append(f"SHA-256 mismatch for {rel_posix}: expected {expected_hex}, got {actual_hex}")

    if not valid_textures and not errors:
        warnings.append("Pack contains zero valid .png/.dds Dolphin HD textures")

    return {
        "ok": len(errors) == 0,
        "pack_dir": str(pack_dir),
        "pack_id": manifest.get("pack_id", ""),
        "target_game_ids": manifest.get("target_game_ids", []),
        "texture_count": len(valid_textures),
        "errors": errors,
        "warnings": warnings,
        "textures": valid_textures,
    }


def main(argv: List[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Validate Viewtiful Joe community HD texture pack.")
    parser.add_argument("pack_dir", type=Path, help="Path to HD texture pack directory containing pack.json")
    parser.add_argument("--no-sha256", action="store_true", help="Skip SHA-256 verification")
    parser.add_argument("--json-out", type=Path, default=None, help="Optional path to write JSON summary")
    args = parser.parse_args(argv)

    result = validate_hd_pack(args.pack_dir, verify_sha256=not args.no_sha256)
    rendered = json.dumps(result, ensure_ascii=False, indent=2)
    if args.json_out is not None:
        args.json_out.parent.mkdir(parents=True, exist_ok=True)
        args.json_out.write_text(rendered + "\n", encoding="utf-8")
    else:
        print(rendered)
    return 0 if result["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())

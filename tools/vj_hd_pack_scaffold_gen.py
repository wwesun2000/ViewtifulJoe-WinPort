#!/usr/bin/env python3
"""Zero-Copyright Community HD Texture Pack Scaffold Generator for Viewtiful Joe WinPort.

Creates a clean starter community HD texture pack layout with:
  - <out_dir>/pack/pack.json (UTF-8 no-BOM, schema_version=1, SHA-256 manifest)
  - <out_dir>/pack/textures/tex1_4x4_0123456789abcdef_6.png (synthetic 4x4 RGBA8 PNG)
  - <out_dir>/README.md (authoring instructions & zero-copyright policy)
  - <out_dir>/sha256_manifest.json (standalone SHA-256 digest ledger)
And validates the generated pack directory using vj_hd_pack_validator parity rules.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import pathlib
import re
import struct
import zlib
from typing import Any, Dict, List, Optional, Sequence, Set

SUPPORTED_GAME_IDS: Set[str] = {"GVFJ08", "GVFE08", "GVFP08", "GVJJ08", "GVJE08", "GVJP08"}
ALLOWED_EXTENSIONS: Set[str] = {".png", ".dds", ".json"}
FORBIDDEN_EXTENSIONS: Set[str] = {
    ".iso", ".gcm", ".ciso", ".gcz", ".rvz", ".wia", ".wbfs", ".wux",
    ".dol", ".rel", ".elf", ".gci", ".bnr", ".sav", ".bin", ".img", ".rom",
    ".eff", ".bkr", ".sbb", ".tpl", ".blk", ".pcm", ".h4m", ".mt2", ".dat",
}
DOLPHIN_TEX_RE = re.compile(
    r"^tex1_(?P<w>[1-9]\d{0,3})x(?P<h>[1-9]\d{0,3})_"
    r"(?P<tex>[0-9a-fA-F]{16})(?:_(?P<tlut>[0-9a-fA-F]{16}))?_"
    r"(?P<fmt>[0-9a-fA-F]{1,2})(?:_mip(?P<mip>\d{1,2}))?\.(?P<ext>png|dds)$"
)


def _png_chunk(chunk_type: bytes, data: bytes) -> bytes:
    crc = zlib.crc32(chunk_type + data) & 0xFFFFFFFF
    return struct.pack(">I", len(data)) + chunk_type + data + struct.pack(">I", crc)


def make_synthetic_rgba_png(width: int = 4, height: int = 4) -> bytes:
    """Builds a minimal valid zlib-compressed RGBA8 checkerboard PNG with zero copyrighted content."""
    ihdr = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    raw_rows = bytearray()
    for y in range(height):
        raw_rows.append(0)  # filter type 0 (None)
        for x in range(width):
            if (x + y) % 2 == 0:
                raw_rows.extend((0xE8, 0x24, 0x24, 0xFF))  # synthetic HeroRed marker
            else:
                raw_rows.extend((0xFF, 0xD2, 0x32, 0xFF))  # synthetic VfxGold marker
    idat = zlib.compress(bytes(raw_rows), level=6)
    return (
        b"\x89PNG\r\n\x1a\n"
        + _png_chunk(b"IHDR", ihdr)
        + _png_chunk(b"IDAT", idat)
        + _png_chunk(b"IEND", b"")
    )


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def is_safe_relative_path(rel: str) -> bool:
    if not rel or "\x00" in rel:
        return False
    norm = rel.replace("\\", "/")
    if norm.startswith("/") or re.match(r"^[A-Za-z]:", norm):
        return False
    return ".." not in [p for p in norm.split("/") if p]


def validate_pack_directory(pack_dir: pathlib.Path) -> Dict[str, Any]:
    """Parity validator matching tools/vj_hd_pack_validator.py rules."""
    errors: List[str] = []
    valid_textures: List[str] = []
    manifest_path = pack_dir / "pack.json"
    if not manifest_path.is_file():
        return {"ok": False, "errors": ["Missing pack.json"], "texture_count": 0}

    raw = manifest_path.read_bytes()
    if raw.startswith(b"\xef\xbb\xbf"):
        errors.append("pack.json must be UTF-8 without BOM")
        raw = raw[3:]
    manifest = json.loads(raw.decode("utf-8"))

    for req in ("schema_version", "pack_id", "name", "target_game_ids"):
        if req not in manifest:
            errors.append(f"pack.json missing '{req}'")
    if manifest.get("schema_version") != 1:
        errors.append("pack.json schema_version must be 1")
    for gid in manifest.get("target_game_ids", []):
        if gid not in SUPPORTED_GAME_IDS:
            errors.append(f"Unsupported GameID: {gid}")

    sha_map = manifest.get("sha256", {})
    seen: Dict[str, pathlib.Path] = {}
    for p in sorted(pack_dir.rglob("*")):
        if not p.is_file():
            continue
        rel = p.relative_to(pack_dir).as_posix()
        seen[rel] = p
        ext = p.suffix.lower()
        if ext in FORBIDDEN_EXTENSIONS:
            errors.append(f"Forbidden asset: {rel}")
            continue
        if ext not in ALLOWED_EXTENSIONS:
            errors.append(f"Disallowed extension '{ext}': {rel}")
            continue
        if rel == "pack.json":
            continue
        if ext in (".png", ".dds"):
            if not DOLPHIN_TEX_RE.match(p.name):
                errors.append(f"Invalid Dolphin texture name: {rel}")
            else:
                valid_textures.append(rel)

    for rel, expected_hex in sha_map.items():
        if not is_safe_relative_path(rel):
            errors.append(f"Unsafe path in sha256 map: {rel}")
        elif rel not in seen:
            errors.append(f"Missing sha256 target: {rel}")
        else:
            actual_hex = sha256_bytes(seen[rel].read_bytes())
            if actual_hex != expected_hex.lower():
                errors.append(f"SHA-256 mismatch for {rel}")

    return {
        "ok": len(errors) == 0 and len(valid_textures) > 0,
        "pack_dir": str(pack_dir),
        "texture_count": len(valid_textures),
        "textures": valid_textures,
        "errors": errors,
    }


def generate_hd_pack_scaffold(
    output_dir: pathlib.Path,
    pack_id: str = "vj_community_hd_starter",
    pack_name: str = "Viewtiful Joe Community HD Starter Pack",
    target_game_ids: Optional[Sequence[str]] = None,
) -> Dict[str, Any]:
    gids = list(target_game_ids) if target_game_ids else ["GVFJ08", "GVFE08", "GVFP08"]
    for gid in gids:
        if gid not in SUPPORTED_GAME_IDS:
            raise ValueError(f"Unsupported GameID: {gid}")

    pack_dir = output_dir / "pack"
    tex_dir = pack_dir / "textures"
    tex_dir.mkdir(parents=True, exist_ok=True)

    sample_rel = "textures/tex1_4x4_0123456789abcdef_6.png"
    png_bytes = make_synthetic_rgba_png(4, 4)
    sample_path = pack_dir / sample_rel
    sample_path.write_bytes(png_bytes)
    sample_sha = sha256_bytes(png_bytes)

    manifest = {
        "schema_version": 1,
        "pack_id": pack_id,
        "name": pack_name,
        "version": "1.0.0",
        "author": "Community Contributor",
        "license": "CC0-1.0",
        "target_game_ids": gids,
        "sha256": {
            sample_rel: sample_sha,
        },
    }
    manifest_text = json.dumps(manifest, ensure_ascii=False, indent=2) + "\n"
    (pack_dir / "pack.json").write_text(manifest_text, encoding="utf-8")

    sha_ledger = {
        "pack_id": pack_id,
        "algorithm": "sha256",
        "files": {sample_rel: sample_sha},
    }
    (output_dir / "sha256_manifest.json").write_text(
        json.dumps(sha_ledger, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
    )

    readme_text = (
        f"# {pack_name}\n\n"
        "Zero-copyright community HD texture pack starter template for Viewtiful Joe WinPort.\n\n"
        "## Structure\n"
        "- `pack/pack.json`: Pack manifest (`schema_version: 1`) and SHA-256 verification ledger.\n"
        f"- `pack/{sample_rel}`: Synthetic 4x4 RGBA8 placeholder marker demonstrating Dolphin hash naming.\n"
        "- `sha256_manifest.json`: Standalone SHA-256 digest summary.\n\n"
        "## Rules\n"
        "- Only `.png`, `.dds`, and `.json` files are permitted inside `pack/`.\n"
        "- Never include copyrighted game dumps (`.iso`, `.gcm`, `.dol`, `.rel`, `.tpl`, `.eff`, `.bkr`).\n"
    )
    (output_dir / "README.md").write_text(readme_text, encoding="utf-8")

    validation = validate_pack_directory(pack_dir)
    return {
        "ok": validation["ok"],
        "output_dir": str(output_dir),
        "pack_dir": str(pack_dir),
        "sample_texture": sample_rel,
        "sample_sha256": sample_sha,
        "validation": validation,
    }


def build_arg_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Generate a zero-copyright Viewtiful Joe HD texture pack starter scaffold."
    )
    parser.add_argument("output_dir", type=pathlib.Path, help="Destination directory for scaffold.")
    parser.add_argument("--pack-id", default="vj_community_hd_starter")
    parser.add_argument("--name", default="Viewtiful Joe Community HD Starter Pack")
    parser.add_argument("--game-ids", nargs="+", default=["GVFJ08", "GVFE08", "GVFP08"])
    return parser


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = build_arg_parser()
    args = parser.parse_args(argv)
    result = generate_hd_pack_scaffold(
        output_dir=args.output_dir,
        pack_id=args.pack_id,
        pack_name=args.name,
        target_game_ids=args.game_ids,
    )
    print(json.dumps(result, ensure_ascii=False, indent=2))
    return 0 if result["ok"] else 1


if __name__ == "__main__":
    raise SystemExit(main())

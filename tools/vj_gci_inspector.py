#!/usr/bin/env python3
"""Virtual GameCube CARD .gci/.raw Save Container & JSON Save Diagnostic Inspector."""

from __future__ import annotations

import argparse
import json
import struct
import sys
import zlib
from pathlib import Path
from typing import Any, Dict, List

GCI_HEADER_BYTES = 64
GC_CARD_BLOCK_BYTES = 8192
RAW_59_BYTES = 64 * GC_CARD_BLOCK_BYTES    # 512 KiB
RAW_251_BYTES = 256 * GC_CARD_BLOCK_BYTES  # 2 MiB
RAW_1019_BYTES = 1024 * GC_CARD_BLOCK_BYTES  # 8 MiB

REGION_BY_GAMECODE: Dict[str, str] = {
    "GVFJ": "NTSC-J (Revival / Sweet Mode)",
    "GVFE": "NTSC-U (North America)",
    "GVFP": "PAL (Europe 50/60Hz)",
    "GVJJ": "NTSC-J (Original)",
    "GVJE": "NTSC-U (Alt)",
    "GVJP": "PAL (Alt)",
}


def compute_crc32_hex(data: bytes) -> str:
    return f"0x{(zlib.crc32(data) & 0xFFFFFFFF):08X}"


def inspect_gci_bytes(raw: bytes, source_label: str = "<memory>") -> Dict[str, Any]:
    errors: List[str] = []
    warnings: List[str] = []

    if len(raw) < GCI_HEADER_BYTES:
        return {
            "ok": False,
            "kind": "gci",
            "source": source_label,
            "file_size_bytes": len(raw),
            "errors": [f"Truncated .gci file: expected at least {GCI_HEADER_BYTES} header bytes, got {len(raw)}"],
            "warnings": [],
        }

    gamecode = raw[0x00:0x04].decode("ascii", errors="replace")
    maker = raw[0x04:0x06].decode("ascii", errors="replace")
    game_id = gamecode + maker
    banner_flags = raw[0x07]
    filename_raw = raw[0x08:0x28]
    nul_pos = filename_raw.find(b"\x00")
    filename = (filename_raw[:nul_pos] if nul_pos != -1 else filename_raw).decode("ascii", errors="replace")
    mod_time = struct.unpack(">I", raw[0x28:0x2C])[0]
    image_offset = struct.unpack(">I", raw[0x2C:0x30])[0]
    icon_fmt = struct.unpack(">H", raw[0x30:0x32])[0]
    anim_speed = struct.unpack(">H", raw[0x32:0x34])[0]
    permissions = raw[0x34]
    copy_counter = raw[0x35]
    first_block = struct.unpack(">H", raw[0x36:0x38])[0]
    block_count = struct.unpack(">H", raw[0x38:0x3A])[0]
    comment_addr = struct.unpack(">I", raw[0x3C:0x40])[0]

    region = REGION_BY_GAMECODE.get(gamecode, "Unknown")
    is_vj = gamecode in REGION_BY_GAMECODE and maker == "08"
    if not is_vj:
        warnings.append(f"GameID '{game_id}' is not a known Capcom Viewtiful Joe (maker 08) save")

    if block_count == 0:
        errors.append("Invalid GCI header: block_count is 0")

    payload = raw[GCI_HEADER_BYTES:]
    expected_payload_bytes = block_count * GC_CARD_BLOCK_BYTES
    payload_complete = (len(payload) == expected_payload_bytes)
    if len(payload) > 0 and len(payload) < expected_payload_bytes:
        errors.append(
            f"Truncated GCI payload: expected {expected_payload_bytes} bytes ({block_count} blocks), got {len(payload)}"
        )
    elif len(payload) == 0 and block_count > 0:
        warnings.append("Header-only GCI inspection (0 payload bytes present)")

    return {
        "ok": len(errors) == 0,
        "kind": "gci",
        "source": source_label,
        "file_size_bytes": len(raw),
        "gamecode": gamecode,
        "maker_code": maker,
        "game_id": game_id,
        "is_viewtiful_joe": is_vj,
        "region": region,
        "filename": filename,
        "banner_flags": banner_flags,
        "mod_time": mod_time,
        "image_offset": image_offset,
        "icon_fmt": icon_fmt,
        "anim_speed": anim_speed,
        "permissions": permissions,
        "copy_counter": copy_counter,
        "first_block": first_block,
        "block_count": block_count,
        "expected_payload_bytes": expected_payload_bytes,
        "actual_payload_bytes": len(payload),
        "payload_complete": payload_complete,
        "comment_addr": comment_addr,
        "header_crc32": compute_crc32_hex(raw[:GCI_HEADER_BYTES]),
        "payload_crc32": compute_crc32_hex(payload),
        "errors": errors,
        "warnings": warnings,
    }


def inspect_raw_card_bytes(raw: bytes, source_label: str = "<memory>") -> Dict[str, Any]:
    errors: List[str] = []
    size_map = {
        RAW_59_BYTES: (59, 4),
        RAW_251_BYTES: (251, 16),
        RAW_1019_BYTES: (1019, 64),
    }
    if len(raw) not in size_map:
        errors.append(
            f"Unexpected .raw Memory Card size: {len(raw)} bytes "
            f"(expected 512 KiB, 2 MiB, or 8 MiB)"
        )
        return {
            "ok": False,
            "kind": "raw_card",
            "source": source_label,
            "file_size_bytes": len(raw),
            "errors": errors,
            "warnings": [],
        }

    user_blocks, mbits = size_map[len(raw)]
    return {
        "ok": True,
        "kind": "raw_card",
        "source": source_label,
        "file_size_bytes": len(raw),
        "capacity_mbits": mbits,
        "user_blocks": user_blocks,
        "total_sectors": len(raw) // GC_CARD_BLOCK_BYTES,
        "image_crc32": compute_crc32_hex(raw),
        "errors": [],
        "warnings": [],
    }


def inspect_json_save_file(path: Path) -> Dict[str, Any]:
    errors: List[str] = []
    if not path.is_file():
        return {"ok": False, "kind": "json_save", "source": str(path), "errors": [f"File not found: {path}"], "warnings": []}
    raw = path.read_bytes()
    if raw.startswith(b"\xef\xbb\xbf"):
        errors.append("JSON save file contains forbidden UTF-8 BOM")
        raw = raw[3:]
    try:
        data = json.loads(raw.decode("utf-8"))
    except (UnicodeDecodeError, json.JSONDecodeError) as exc:
        return {"ok": False, "kind": "json_save", "source": str(path), "errors": [f"Invalid JSON: {exc}"], "warnings": []}

    if not isinstance(data, dict):
        errors.append("JSON save root must be an object")
    else:
        for req in ("game_id", "slots"):
            if req not in data:
                errors.append(f"JSON save missing required key '{req}'")
        if "slots" in data and not isinstance(data["slots"], list):
            errors.append("JSON save 'slots' must be a list")

    return {
        "ok": len(errors) == 0,
        "kind": "json_save",
        "source": str(path),
        "game_id": data.get("game_id", "") if isinstance(data, dict) else "",
        "slot_count": len(data.get("slots", [])) if isinstance(data, dict) and isinstance(data.get("slots"), list) else 0,
        "errors": errors,
        "warnings": [],
    }


def inspect_path(path: Path) -> Dict[str, Any]:
    if not path.is_file():
        return {"ok": False, "source": str(path), "errors": [f"File does not exist: {path}"], "warnings": []}
    ext = path.suffix.lower()
    if ext == ".json":
        return inspect_json_save_file(path)
    raw = path.read_bytes()
    if ext == ".raw":
        return inspect_raw_card_bytes(raw, str(path))
    return inspect_gci_bytes(raw, str(path))


def main(argv: List[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Inspect GameCube .gci/.raw or JSON Viewtiful Joe save containers.")
    parser.add_argument("input_path", type=Path, help="Path to .gci, .raw, or .json save file")
    parser.add_argument("--json-out", type=Path, default=None, help="Optional output path for JSON report")
    args = parser.parse_args(argv)

    rep = inspect_path(args.input_path)
    text = json.dumps(rep, ensure_ascii=False, indent=2)
    if args.json_out is not None:
        args.json_out.parent.mkdir(parents=True, exist_ok=True)
        args.json_out.write_text(text + "\n", encoding="utf-8")
    else:
        print(text)
    return 0 if rep["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())

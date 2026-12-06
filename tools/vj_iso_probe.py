#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
vj_iso_probe.py - Viewtiful Joe (GVFx08) user-ISO fingerprint, DOL layout & FST manifest extractor.

Reads a user-supplied, legally owned GameCube disc image (.iso/.gcm) and writes metadata-only
JSON manifests into re_data/ (never copies game binaries or assets):
  re_data/vj_iso_fingerprint.json  GameID / revision / region / apploader date / maker / title
  re_data/vj_dol_layout.json       main.dol text/data section table, entry point, BSS range
  re_data/fst_manifest.json        full FST tree (path, disc offset, size) + per-extension stats
  re_data/vj_language_probe.json   built-in multi-language asset heuristics + REL/MAP/SYM inventory

Usage:
  python tools/vj_iso_probe.py                 # auto-detect *.iso / *.gcm in project root
  python tools/vj_iso_probe.py --iso path.iso  # explicit image
"""
from __future__ import annotations

import argparse
import collections
import json
import re
import struct
import sys
from pathlib import Path

GC_MAGIC = 0xC2339F3D
REGION_NAMES = {0: "NTSC-J", 1: "NTSC-U", 2: "PAL", 4: "NTSC-K"}
KNOWN_GVF_IDS = {
    "GVFJ08": "Viewtiful Joe Revival (Japan)",
    "GVJJ08": "Viewtiful Joe (Japan, original)",
    "GVJE08": "Viewtiful Joe (USA)",
    "GVJP08": "Viewtiful Joe (Europe)",
}
LANG_TOKENS = {
    "jpn": "ja", "jp": "ja", "japanese": "ja",
    "eng": "en", "en": "en", "english": "en", "usa": "en", "us": "en",
    "fra": "fr", "fre": "fr", "fr": "fr", "french": "fr",
    "ger": "de", "deu": "de", "de": "de", "german": "de",
    "ita": "it", "it": "it", "italian": "it",
    "spa": "es", "esp": "es", "es": "es", "spanish": "es",
}
TOKEN_SPLIT = re.compile(r"[^a-z0-9]+")


def find_iso(root: Path) -> Path:
    cands = sorted([p for p in root.iterdir() if p.suffix.lower() in (".iso", ".gcm")], key=lambda p: p.stat().st_size, reverse=True)
    if not cands:
        raise SystemExit("No .iso/.gcm image found in project root. Place your legally owned disc image there.")
    return cands[0]


def read_at(f, off: int, size: int) -> bytes:
    f.seek(off)
    data = f.read(size)
    if len(data) != size:
        raise ValueError(f"Short read at 0x{off:X} (+0x{size:X})")
    return data


def parse_header(f) -> dict:
    boot = read_at(f, 0, 0x440)
    magic = struct.unpack(">I", boot[0x1C:0x20])[0]
    if magic != GC_MAGIC:
        raise ValueError(f"Not a GameCube disc image (magic 0x{magic:08X})")
    game_id = boot[0:6].decode("ascii", "replace")
    title_raw = boot[0x20:0x400].split(b"\0")[0]
    dol_off, fst_off, fst_size, fst_max = struct.unpack(">IIII", boot[0x420:0x430])
    bi2 = read_at(f, 0x440, 0x2000)
    region_code = struct.unpack(">I", bi2[0x18:0x1C])[0]
    app_hdr = read_at(f, 0x2440, 0x20)
    app_date = app_hdr[0:10].decode("ascii", "replace")
    app_entry, app_size, app_trailer = struct.unpack(">III", app_hdr[0x10:0x1C])
    return {
        "game_id": game_id,
        "console_id": game_id[0],
        "game_code": game_id[1:3],
        "region_letter": game_id[3],
        "maker_code": game_id[4:6],
        "disc_number": boot[6],
        "revision": boot[7],
        "audio_streaming": boot[8],
        "stream_buffer_size": boot[9],
        "internal_title": title_raw.decode("shift_jis", "replace"),
        "known_title": KNOWN_GVF_IDS.get(game_id, "unknown (not in Viewtiful Joe table)"),
        "is_preferred_revival_jp": game_id == "GVFJ08",
        "bi2_region_code": region_code,
        "region": REGION_NAMES.get(region_code, f"unknown({region_code})"),
        "apploader_date": app_date,
        "apploader_entry": f"0x{app_entry:08X}",
        "apploader_size": app_size,
        "apploader_trailer_size": app_trailer,
        "dol_offset": dol_off,
        "fst_offset": fst_off,
        "fst_size": fst_size,
        "fst_max_size": fst_max,
    }


def parse_dol(f, dol_off: int) -> dict:
    hdr = read_at(f, dol_off, 0x100)
    offs = struct.unpack(">18I", hdr[0x00:0x48])
    addrs = struct.unpack(">18I", hdr[0x48:0x90])
    sizes = struct.unpack(">18I", hdr[0x90:0xD8])
    bss_addr, bss_size, entry = struct.unpack(">III", hdr[0xD8:0xE4])
    sections = []
    total = 0x100
    for i in range(18):
        if sizes[i] == 0:
            continue
        kind = "text" if i < 7 else "data"
        idx = i if i < 7 else i - 7
        sections.append({
            "name": f"{kind}{idx}",
            "kind": kind,
            "file_offset": f"0x{offs[i]:X}",
            "address": f"0x{addrs[i]:08X}",
            "end": f"0x{addrs[i] + sizes[i]:08X}",
            "size": sizes[i],
        })
        total = max(total, offs[i] + sizes[i])
    text_secs = [s for s in sections if s["kind"] == "text"]
    text_lo = min(int(s["address"], 16) for s in text_secs)
    text_hi = max(int(s["end"], 16) for s in text_secs)
    return {
        "entry_point": f"0x{entry:08X}",
        "bss_address": f"0x{bss_addr:08X}",
        "bss_end": f"0x{bss_addr + bss_size:08X}",
        "bss_size": bss_size,
        "dol_file_size": total,
        "text_range": [f"0x{text_lo:08X}", f"0x{text_hi:08X}"],
        "sections": sections,
    }


def parse_fst(f, fst_off: int, fst_size: int) -> list[dict]:
    raw = read_at(f, fst_off, fst_size)
    root_count = struct.unpack(">I", raw[8:12])[0]
    str_base = root_count * 12

    def name_at(off: int) -> str:
        end = raw.index(b"\0", str_base + off)
        return raw[str_base + off:end].decode("shift_jis", "replace")

    entries: list[dict] = []
    dir_stack: list[tuple[int, str]] = [(root_count, "")]
    for i in range(1, root_count):
        while dir_stack and i >= dir_stack[-1][0]:
            dir_stack.pop()
        word0, a, b = struct.unpack(">III", raw[i * 12:i * 12 + 12])
        is_dir = (word0 >> 24) & 1
        name = name_at(word0 & 0xFFFFFF)
        parent = dir_stack[-1][1] if dir_stack else ""
        path = f"{parent}/{name}"
        if is_dir:
            entries.append({"index": i, "path": path + "/", "type": "dir", "next_index": b})
            dir_stack.append((b, path))
        else:
            entries.append({"index": i, "path": path, "type": "file", "offset": a, "size": b})
    return entries


def probe_languages(files: list[dict]) -> dict:
    lang_hits: dict[str, list[str]] = collections.defaultdict(list)
    for e in files:
        p = e["path"].lower()
        tokens = set(TOKEN_SPLIT.split(p))
        stem = p.rsplit("/", 1)[-1].rsplit(".", 1)[0]
        for suf, code in (("_e", "en"), ("_j", "ja"), ("_f", "fr"), ("_g", "de"), ("_i", "it"), ("_s", "es")):
            if stem.endswith(suf):
                tokens.add({"en": "eng", "ja": "jpn", "fr": "fra", "de": "ger", "it": "ita", "es": "spa"}[code])
        for t in tokens:
            if t in LANG_TOKENS:
                lang_hits[LANG_TOKENS[t]].append(e["path"])
    summary = {k: {"count": len(v), "examples": v[:12]} for k, v in sorted(lang_hits.items())}
    return {
        "method": "FST path token heuristics (dir/file names and _e/_j/_f/_g/_i/_s suffixes); confirm by tracing text loader",
        "languages_detected": sorted(lang_hits.keys()),
        "per_language": summary,
    }


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--iso", type=Path)
    ap.add_argument("--out", type=Path)
    args = ap.parse_args()
    root = Path(__file__).resolve().parent.parent
    iso = args.iso or find_iso(root)
    out = args.out or (root / "re_data")
    out.mkdir(parents=True, exist_ok=True)

    with open(iso, "rb") as f:
        hdr = parse_header(f)
        dol = parse_dol(f, hdr["dol_offset"])
        fst = parse_fst(f, hdr["fst_offset"], hdr["fst_size"])

    files = [e for e in fst if e["type"] == "file"]
    ext_stats = collections.Counter(e["path"].rsplit(".", 1)[-1].lower() if "." in e["path"].rsplit("/", 1)[-1] else "<none>" for e in files)
    rels = [e["path"] for e in files if e["path"].lower().endswith(".rel")]
    maps = [e["path"] for e in files if e["path"].lower().endswith((".map", ".sym", ".elf"))]
    top_dirs = sorted({e["path"].split("/")[1] for e in fst if e["path"].count("/") >= 2 or e["type"] == "dir"})

    fingerprint = dict(hdr)
    fingerprint["image_file_name"] = iso.name
    fingerprint["image_size"] = iso.stat().st_size
    fingerprint["fst_file_count"] = len(files)
    fingerprint["fst_dir_count"] = len(fst) - len(files)

    (out / "vj_iso_fingerprint.json").write_text(json.dumps(fingerprint, ensure_ascii=False, indent=2), encoding="utf-8")
    (out / "vj_dol_layout.json").write_text(json.dumps(dol, ensure_ascii=False, indent=2), encoding="utf-8")
    (out / "fst_manifest.json").write_text(json.dumps({
        "game_id": hdr["game_id"], "revision": hdr["revision"],
        "extension_stats": dict(ext_stats.most_common()), "top_level": top_dirs, "entries": fst,
    }, ensure_ascii=False, indent=1), encoding="utf-8")
    lang = probe_languages(files)
    lang["rel_modules"] = rels
    lang["symbol_or_map_files"] = maps
    (out / "vj_language_probe.json").write_text(json.dumps(lang, ensure_ascii=False, indent=2), encoding="utf-8")

    print(json.dumps({
        "game_id": hdr["game_id"], "revision": hdr["revision"], "region": hdr["region"],
        "title": hdr["internal_title"], "apploader_date": hdr["apploader_date"],
        "dol_entry": dol["entry_point"], "text_range": dol["text_range"],
        "files": len(files), "rel_modules": len(rels), "map_sym_files": maps,
        "languages_detected": lang["languages_detected"],
        "top_extensions": dict(ext_stats.most_common(15)), "top_level": top_dirs[:40],
    }, ensure_ascii=False, indent=2))
    return 0


if __name__ == "__main__":
    sys.exit(main())

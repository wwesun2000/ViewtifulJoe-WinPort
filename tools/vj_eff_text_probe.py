#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
vj_eff_text_probe.py - Read-only offline *mes.eff / .dat Shift-JIS text stream
extractor and localization dictionary coverage analyzer for Viewtiful Joe (GVFJ08).

Reads ONLY from a user-supplied, legally owned GameCube disc image (.iso/.gcm)
and writes local coverage reports into re_data/ (gitignored — never writes game
text or assets into Git-tracked files).

Usage:
  python3 tools/vj_eff_text_probe.py --iso path/to/game.iso
  python3 tools/vj_eff_text_probe.py --iso path/to/game.iso --locale assets/locales/zh_CN.json
"""
from __future__ import annotations

import argparse
import fnmatch
import json
import re
import struct
import sys
from dataclasses import dataclass
from pathlib import Path

GC_MAGIC = 0xC2339F3D
TPL_MAGIC = 0x0020AF30

TAG_RE = re.compile(r"<([0-9A-Fa-f]{2})>")
RAW_CTRL_BYTES = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x0B, 0x0C, 0x0E, 0x0F}


@dataclass(frozen=True)
class ExtractedSegment:
    source_path: str
    offset: int
    raw_text: str
    clean_text: str
    control_tags: tuple[str, ...]
    page_count: int


def is_sjis_lead(b: int) -> bool:
    return (0x81 <= b <= 0x9F) or (0xE0 <= b <= 0xEF)


def is_sjis_trail(b: int) -> bool:
    return (0x40 <= b <= 0x7E) or (0x80 <= b <= 0xFC)


def is_halfwidth_kana(b: int) -> bool:
    return 0xA1 <= b <= 0xDF


def is_printable_ascii(b: int) -> bool:
    return 0x20 <= b <= 0x7E


def strip_control_codes(text: str) -> tuple[str, list[str], int]:
    """
    Strips embedded GameCube dialogue control tags (e.g. <04> page break,
    <01>/<02> formatting tags, and raw 0x01..0x0F control bytes).
    Returns (clean_text, control_tags, page_count).
    """
    tags: list[str] = []
    out_chars: list[str] = []

    def _collect_tag(match: re.Match[str]) -> str:
        code = match.group(1).upper()
        tags.append(f"<{code}>")
        return "\n" if code == "04" else ""

    normalized = TAG_RE.sub(_collect_tag, text)
    for ch in normalized:
        cp = ord(ch)
        if cp in RAW_CTRL_BYTES:
            tag = f"<{cp:02X}>"
            tags.append(tag)
            if cp == 0x04:
                out_chars.append("\n")
        else:
            out_chars.append(ch)

    clean = "".join(out_chars)
    clean = re.sub(r"\n{3,}", "\n\n", clean).strip()
    page_breaks = sum(1 for t in tags if t == "<04>")
    return clean, tags, 1 + page_breaks


def _is_plausible_text(clean_text: str, sjis_multibyte_count: int) -> bool:
    if not clean_text:
        return False
    if sjis_multibyte_count >= 2:
        return True
    ascii_alnum = sum(1 for ch in clean_text if ch.isascii() and (ch.isalnum() or ch in "?!.,:-' "))
    return len(clean_text) >= 4 and ascii_alnum >= 4 and any(ch.isalpha() for ch in clean_text)


def scan_shift_jis_segments(
    data: bytes,
    source_path: str = "<buffer>",
    min_multibyte: int = 2,
) -> list[ExtractedSegment]:
    """
    Scans a binary .eff or .dat buffer for Shift-JIS / ASCII dialogue text streams,
    preserving embedded <04> / raw 0x04 pagination control codes.
    """
    segments: list[ExtractedSegment] = []
    n = len(data)
    i = 0

    while i < n:
        start = i
        buf = bytearray()
        mb_count = 0

        while i < n:
            b = data[i]
            if b == 0x00:
                break
            if is_sjis_lead(b) and (i + 1) < n and is_sjis_trail(data[i + 1]):
                pair = data[i:i + 2]
                try:
                    pair.decode("cp932")
                except UnicodeDecodeError:
                    break
                buf.extend(pair)
                mb_count += 1
                i += 2
                continue
            if is_printable_ascii(b) or b in (0x09, 0x0A, 0x0D) or is_halfwidth_kana(b):
                buf.append(b)
                i += 1
                continue
            if b in RAW_CTRL_BYTES and len(buf) > 0:
                buf.append(b)
                i += 1
                continue
            break

        if len(buf) >= 2:
            raw_text = buf.decode("cp932", errors="ignore")
            clean_text, tags, pages = strip_control_codes(raw_text)
            if (mb_count >= min_multibyte or _is_plausible_text(clean_text, mb_count)) and clean_text:
                segments.append(
                    ExtractedSegment(
                        source_path=source_path,
                        offset=start,
                        raw_text=raw_text,
                        clean_text=clean_text,
                        control_tags=tuple(tags),
                        page_count=pages,
                    )
                )
        i = max(i + 1, start + 1)

    return segments


def count_embedded_tpl_headers(data: bytes) -> int:
    """Counts 4-byte aligned GameCube TPL magic headers (0x0020AF30) inside an .eff/.dat buffer."""
    magic_bytes = struct.pack(">I", TPL_MAGIC)
    count = 0
    pos = 0
    while True:
        idx = data.find(magic_bytes, pos)
        if idx < 0:
            break
        if (idx & 3) == 0:
            count += 1
        pos = idx + 4
    return count


def normalize_lookup_key(text: str) -> str:
    return re.sub(r"\s+", " ", text.replace("\u3000", " ")).strip().upper()


def load_locale_keys(locale_path: Path) -> set[str]:
    doc = json.loads(locale_path.read_text(encoding="utf-8"))
    entries = doc.get("entries") if isinstance(doc.get("entries"), dict) else doc
    keys: set[str] = set()
    for k, v in entries.items():
        if not isinstance(k, str) or k.startswith("_"):
            continue
        keys.add(k)
        keys.add(normalize_lookup_key(k))
        if isinstance(v, dict) and isinstance(v.get("text"), str):
            keys.add(v["text"])
            keys.add(normalize_lookup_key(v["text"]))
    return keys


def compare_with_locale_dict(
    segments: list[ExtractedSegment],
    locale_keys: set[str],
) -> dict:
    seen_clean: dict[str, ExtractedSegment] = {}
    for seg in segments:
        if seg.clean_text not in seen_clean:
            seen_clean[seg.clean_text] = seg

    matched: list[dict] = []
    missing: list[dict] = []
    for clean_text, seg in seen_clean.items():
        hit = (clean_text in locale_keys) or (normalize_lookup_key(clean_text) in locale_keys)
        item = {
            "source_path": seg.source_path,
            "offset": f"0x{seg.offset:X}",
            "clean_text": seg.clean_text,
            "control_tags": list(seg.control_tags),
            "page_count": seg.page_count,
        }
        if hit:
            matched.append(item)
        else:
            missing.append(item)

    total = len(seen_clean)
    coverage = (100.0 * len(matched) / total) if total > 0 else 100.0
    return {
        "total_unique_segments": total,
        "matched_count": len(matched),
        "missing_count": len(missing),
        "coverage_percent": round(coverage, 2),
        "matched": matched,
        "missing": missing,
    }


def parse_fst_entries(f) -> tuple[str, list[dict]]:
    f.seek(0)
    boot = f.read(0x440)
    if len(boot) < 0x440:
        raise ValueError("Disc image shorter than 0x440-byte boot header")
    magic = struct.unpack(">I", boot[0x1C:0x20])[0]
    if magic != GC_MAGIC:
        raise ValueError(f"Not a GameCube disc image (magic=0x{magic:08X})")
    game_id = boot[0:6].decode("ascii", "replace")
    _, fst_off, fst_size, _ = struct.unpack(">IIII", boot[0x420:0x430])

    f.seek(fst_off)
    raw = f.read(fst_size)
    if len(raw) < 12:
        raise ValueError("Invalid FST table")
    root_count = struct.unpack(">I", raw[8:12])[0]
    str_base = root_count * 12

    def name_at(off: int) -> str:
        end = raw.index(b"\0", str_base + off)
        return raw[str_base + off:end].decode("cp932", "replace")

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
            dir_stack.append((b, path))
        else:
            entries.append({"path": path, "offset": a, "size": b})
    return game_id, entries


def is_target_text_asset(fst_path: str) -> bool:
    low = fst_path.lower()
    return (
        fnmatch.fnmatch(low, "/core/*mes.eff")
        or fnmatch.fnmatch(low, "/data/*.dat")
        or low.endswith("mes.eff")
    )


def probe_iso_text_coverage(
    iso_path: Path,
    locale_path: Path,
    out_dir: Path,
) -> dict:
    locale_keys = load_locale_keys(locale_path)
    all_segments: list[ExtractedSegment] = []
    scanned_files: list[dict] = []

    with open(iso_path, "rb") as f:
        game_id, entries = parse_fst_entries(f)
        for ent in entries:
            if not is_target_text_asset(ent["path"]):
                continue
            f.seek(ent["offset"])
            blob = f.read(ent["size"])
            segs = scan_shift_jis_segments(blob, source_path=ent["path"])
            tpl_cnt = count_embedded_tpl_headers(blob)
            all_segments.extend(segs)
            scanned_files.append({
                "path": ent["path"],
                "size": ent["size"],
                "embedded_tpl_count": tpl_cnt,
                "extracted_segments": len(segs),
            })

    cov = compare_with_locale_dict(all_segments, locale_keys)
    report = {
        "game_id": game_id,
        "iso_name": iso_path.name,
        "locale_file": str(locale_path),
        "scanned_file_count": len(scanned_files),
        "scanned_files": scanned_files,
        "coverage": cov,
    }
    out_dir.mkdir(parents=True, exist_ok=True)
    out_file = out_dir / "vj_eff_text_coverage.json"
    out_file.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    return report


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Read-only offline *mes.eff / .dat Shift-JIS text extractor & locale coverage probe"
    )
    parser.add_argument("--iso", type=Path, required=True, help="Path to user's legally owned .iso/.gcm image")
    parser.add_argument(
        "--locale",
        type=Path,
        default=Path("assets/locales/zh_CN.json"),
        help="Path to localization JSON dictionary (default: assets/locales/zh_CN.json)",
    )
    parser.add_argument(
        "--out",
        type=Path,
        default=Path("re_data"),
        help="Local gitignored output directory for coverage report (default: re_data)",
    )
    args = parser.parse_args(argv)

    report = probe_iso_text_coverage(args.iso, args.locale, args.out)
    summary = {
        "game_id": report["game_id"],
        "scanned_file_count": report["scanned_file_count"],
        "total_unique_segments": report["coverage"]["total_unique_segments"],
        "matched_count": report["coverage"]["matched_count"],
        "missing_count": report["coverage"]["missing_count"],
        "coverage_percent": report["coverage"]["coverage_percent"],
        "report_path": str((args.out / "vj_eff_text_coverage.json").as_posix()),
    }
    print(json.dumps(summary, ensure_ascii=False, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

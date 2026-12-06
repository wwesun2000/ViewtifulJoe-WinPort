#!/usr/bin/env python3
"""Offline GameCube FST JSON manifest diff tool for Viewtiful Joe (GVFJ08 / GVFE08 / GVFP08).

Strictly operates on JSON FST manifests (never touches raw .iso/.gcm disc images).
Reports added/removed/resized archive paths (.dat/.eff/.h4m/.sbb/.rel/etc.),
PAL localization archive deltas, and total payload byte deltas.
"""

from __future__ import annotations

import argparse
import json
import pathlib
import re
import sys
from dataclasses import asdict, dataclass, field
from typing import Any, Dict, Iterable, List, Optional, Sequence, Set, Tuple

TRACKED_EXTENSIONS: Tuple[str, ...] = (
    "dat",
    "eff",
    "h4m",
    "sbb",
    "rel",
    "bkr",
    "tpl",
    "pcm",
    "blk",
    "bin",
    "mt2",
    "bnr",
)

REGION_INFO: Dict[str, Dict[str, Any]] = {
    "GVFJ08": {
        "region": "NTSC-J",
        "edition": "Viewtiful Joe: Revival (JP)",
        "sweet_mode_expected": True,
        "pal_multilang_expected": False,
    },
    "GVFE08": {
        "region": "NTSC-U",
        "edition": "Viewtiful Joe (US)",
        "sweet_mode_expected": False,
        "pal_multilang_expected": False,
    },
    "GVFP08": {
        "region": "PAL",
        "edition": "Viewtiful Joe (EU PAL50/PAL60)",
        "sweet_mode_expected": False,
        "pal_multilang_expected": True,
    },
}

PAL_LOCALE_PATTERN = re.compile(
    r"(?:^|/)(?:pal|euro|eu|multi|lang|fr|de|es|it|uk)(?:/|_|\.)|"
    r"(?:_|-)((?:fr|de|es|it|en|eu|pal|uk|ger|fre|spa|ita))(?:\.|/|$)|"
    r"mes_[efgsi](?:\.|/|$)",
    re.IGNORECASE,
)


@dataclass
class FstFileEntry:
    path: str
    size: int
    offset: int = 0
    extension: str = ""


@dataclass
class FileResizeDelta:
    path: str
    extension: str
    base_size: int
    target_size: int
    size_delta: int
    base_offset: int
    target_offset: int
    is_pal_locale_candidate: bool = False


@dataclass
class FilePresenceDelta:
    path: str
    extension: str
    size: int
    offset: int
    is_pal_locale_candidate: bool = False


@dataclass
class ExtensionDeltaSummary:
    extension: str
    added_count: int = 0
    removed_count: int = 0
    resized_count: int = 0
    byte_delta: int = 0


@dataclass
class PairwiseFstDiffReport:
    base_game_id: str
    base_revision: int
    base_region: str
    target_game_id: str
    target_revision: int
    target_region: str
    base_file_count: int
    target_file_count: int
    file_count_delta: int
    base_total_bytes: int
    target_total_bytes: int
    total_byte_delta: int
    added_files: List[FilePresenceDelta] = field(default_factory=list)
    removed_files: List[FilePresenceDelta] = field(default_factory=list)
    resized_files: List[FileResizeDelta] = field(default_factory=list)
    pal_localization_deltas: Dict[str, List[str]] = field(default_factory=dict)
    extension_deltas: Dict[str, ExtensionDeltaSummary] = field(default_factory=dict)


def normalize_fst_path(raw_path: str) -> str:
    cleaned = raw_path.replace("\\", "/").strip()
    if not cleaned.startswith("/"):
        cleaned = "/" + cleaned
    return cleaned


def extract_extension(path: str) -> str:
    name = path.rsplit("/", 1)[-1]
    if "." not in name:
        return ""
    return name.rsplit(".", 1)[-1].lower()


def is_pal_localization_path(path: str) -> bool:
    return bool(PAL_LOCALE_PATTERN.search(path))


def load_fst_manifest(manifest_path: pathlib.Path) -> Dict[str, Any]:
    suffix = manifest_path.suffix.lower()
    if suffix in {".iso", ".gcm", ".rvz", ".ciso", ".dol"}:
        raise ValueError(
            f"Refusing to read raw disc/binary file '{manifest_path.name}'; "
            "pass a JSON FST manifest instead."
        )
    data = json.loads(manifest_path.read_text(encoding="utf-8"))
    if not isinstance(data, dict) or "entries" not in data:
        raise ValueError(f"Invalid FST manifest structure in {manifest_path}")
    return data


def index_manifest_files(
    manifest: Dict[str, Any],
    ext_filter: Optional[Set[str]] = None,
) -> Dict[str, FstFileEntry]:
    indexed: Dict[str, FstFileEntry] = {}
    for item in manifest.get("entries", []):
        if not isinstance(item, dict):
            continue
        if item.get("type", "file") != "file":
            continue
        path = normalize_fst_path(str(item.get("path", "")))
        if not path or path == "/":
            continue
        ext = extract_extension(path)
        if ext_filter is not None and ext not in ext_filter:
            continue
        size = int(item.get("size", 0))
        offset = int(item.get("offset", 0))
        indexed[path] = FstFileEntry(path=path, size=size, offset=offset, extension=ext)
    return indexed


def compare_fst_manifests(
    base_manifest: Dict[str, Any],
    target_manifest: Dict[str, Any],
    ext_filter: Optional[Iterable[str]] = None,
) -> PairwiseFstDiffReport:
    norm_filter: Optional[Set[str]] = None
    if ext_filter is not None:
        norm_filter = {e.lstrip(".").lower() for e in ext_filter if e.strip()}

    base_id = str(base_manifest.get("game_id", "UNKNOWN"))
    base_rev = int(base_manifest.get("revision", 0))
    target_id = str(target_manifest.get("game_id", "UNKNOWN"))
    target_rev = int(target_manifest.get("revision", 0))

    base_files = index_manifest_files(base_manifest, norm_filter)
    target_files = index_manifest_files(target_manifest, norm_filter)

    base_paths = set(base_files.keys())
    target_paths = set(target_files.keys())

    added_paths = sorted(target_paths - base_paths)
    removed_paths = sorted(base_paths - target_paths)
    common_paths = sorted(base_paths & target_paths)

    ext_summary: Dict[str, ExtensionDeltaSummary] = {}

    def get_ext_bucket(ext: str) -> ExtensionDeltaSummary:
        key = ext if ext else "(none)"
        if key not in ext_summary:
            ext_summary[key] = ExtensionDeltaSummary(extension=key)
        return ext_summary[key]

    added_list: List[FilePresenceDelta] = []
    removed_list: List[FilePresenceDelta] = []
    resized_list: List[FileResizeDelta] = []

    pal_added: List[str] = []
    pal_removed: List[str] = []
    pal_resized: List[str] = []

    for p in added_paths:
        f = target_files[p]
        is_pal = is_pal_localization_path(p)
        added_list.append(
            FilePresenceDelta(
                path=p,
                extension=f.extension,
                size=f.size,
                offset=f.offset,
                is_pal_locale_candidate=is_pal,
            )
        )
        bucket = get_ext_bucket(f.extension)
        bucket.added_count += 1
        bucket.byte_delta += f.size
        if is_pal:
            pal_added.append(p)

    for p in removed_paths:
        f = base_files[p]
        is_pal = is_pal_localization_path(p)
        removed_list.append(
            FilePresenceDelta(
                path=p,
                extension=f.extension,
                size=f.size,
                offset=f.offset,
                is_pal_locale_candidate=is_pal,
            )
        )
        bucket = get_ext_bucket(f.extension)
        bucket.removed_count += 1
        bucket.byte_delta -= f.size
        if is_pal:
            pal_removed.append(p)

    for p in common_paths:
        fb = base_files[p]
        ft = target_files[p]
        if fb.size != ft.size:
            delta = ft.size - fb.size
            is_pal = is_pal_localization_path(p)
            resized_list.append(
                FileResizeDelta(
                    path=p,
                    extension=fb.extension,
                    base_size=fb.size,
                    target_size=ft.size,
                    size_delta=delta,
                    base_offset=fb.offset,
                    target_offset=ft.offset,
                    is_pal_locale_candidate=is_pal,
                )
            )
            bucket = get_ext_bucket(fb.extension)
            bucket.resized_count += 1
            bucket.byte_delta += delta
            if is_pal:
                pal_resized.append(p)

    base_total = sum(f.size for f in base_files.values())
    target_total = sum(f.size for f in target_files.values())

    return PairwiseFstDiffReport(
        base_game_id=base_id,
        base_revision=base_rev,
        base_region=REGION_INFO.get(base_id, {}).get("region", "UNKNOWN"),
        target_game_id=target_id,
        target_revision=target_rev,
        target_region=REGION_INFO.get(target_id, {}).get("region", "UNKNOWN"),
        base_file_count=len(base_files),
        target_file_count=len(target_files),
        file_count_delta=len(target_files) - len(base_files),
        base_total_bytes=base_total,
        target_total_bytes=target_total,
        total_byte_delta=target_total - base_total,
        added_files=added_list,
        removed_files=removed_list,
        resized_files=resized_list,
        pal_localization_deltas={
            "added": pal_added,
            "removed": pal_removed,
            "resized": pal_resized,
        },
        extension_deltas=dict(sorted(ext_summary.items())),
    )


def compare_tri_region(
    jp_manifest: Dict[str, Any],
    us_manifest: Dict[str, Any],
    eu_manifest: Dict[str, Any],
    ext_filter: Optional[Iterable[str]] = None,
) -> Dict[str, Any]:
    jp_vs_us = compare_fst_manifests(jp_manifest, us_manifest, ext_filter)
    jp_vs_eu = compare_fst_manifests(jp_manifest, eu_manifest, ext_filter)
    us_vs_eu = compare_fst_manifests(us_manifest, eu_manifest, ext_filter)
    return {
        "mode": "tri_region",
        "pairs": {
            "jp_vs_us": report_to_dict(jp_vs_us),
            "jp_vs_eu": report_to_dict(jp_vs_eu),
            "us_vs_eu": report_to_dict(us_vs_eu),
        },
    }


def report_to_dict(report: PairwiseFstDiffReport) -> Dict[str, Any]:
    d = asdict(report)
    return d


def format_markdown_report(report: PairwiseFstDiffReport) -> str:
    lines: List[str] = [
        f"# FST Manifest Diff: {report.base_game_id} (Rev {report.base_revision}, {report.base_region}) "
        f"-> {report.target_game_id} (Rev {report.target_revision}, {report.target_region})",
        "",
        f"- **File Count**: {report.base_file_count} -> {report.target_file_count} ({report.file_count_delta:+d})",
        f"- **Total Payload Bytes**: {report.base_total_bytes:,} -> {report.target_total_bytes:,} "
        f"({report.total_byte_delta:+,} bytes)",
        f"- **Added / Removed / Resized**: {len(report.added_files)} / {len(report.removed_files)} / {len(report.resized_files)}",
        "",
        "## Extension Summary",
        "| Extension | Added | Removed | Resized | Byte Delta |",
        "| :--- | ---: | ---: | ---: | ---: |",
    ]
    for ext, summary in report.extension_deltas.items():
        lines.append(
            f"| `.{ext}` | {summary.added_count} | {summary.removed_count} | "
            f"{summary.resized_count} | {summary.byte_delta:+,} |"
        )
    if not report.extension_deltas:
        lines.append("| *(no differences)* | 0 | 0 | 0 | 0 |")

    pal = report.pal_localization_deltas
    pal_total = len(pal.get("added", [])) + len(pal.get("removed", [])) + len(pal.get("resized", []))
    lines.extend(["", f"## PAL Localization Archive Deltas ({pal_total} paths)"])
    for bucket in ("added", "removed", "resized"):
        for p in pal.get(bucket, []):
            lines.append(f"- [{bucket.upper()}] `{p}`")
    if pal_total == 0:
        lines.append("- None")

    return "\n".join(lines) + "\n"


def parse_args(argv: Optional[Sequence[str]] = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Offline GameCube FST JSON manifest diff tool (GVFJ08 / GVFE08 / GVFP08)."
    )
    parser.add_argument("--base", required=True, type=pathlib.Path, help="Base FST JSON manifest (e.g. GVFJ08).")
    parser.add_argument("--target", required=True, type=pathlib.Path, help="Target FST JSON manifest (e.g. GVFE08 or GVFP08).")
    parser.add_argument("--third", type=pathlib.Path, default=None, help="Optional third FST JSON manifest for tri-region diff.")
    parser.add_argument(
        "--extensions",
        default="",
        help="Optional comma-separated extension filter (e.g. dat,eff,h4m,sbb,rel).",
    )
    parser.add_argument("--format", choices=("json", "markdown"), default="json", help="Output format.")
    parser.add_argument("--output", type=pathlib.Path, default=None, help="Optional output file path.")
    return parser.parse_args(argv)


def main(argv: Optional[Sequence[str]] = None) -> int:
    args = parse_args(argv)
    ext_filter = [e.strip() for e in args.extensions.split(",") if e.strip()] or None

    base_manifest = load_fst_manifest(args.base)
    target_manifest = load_fst_manifest(args.target)

    if args.third is not None:
        third_manifest = load_fst_manifest(args.third)
        payload = compare_tri_region(base_manifest, target_manifest, third_manifest, ext_filter)
        rendered = json.dumps(payload, indent=2, ensure_ascii=False) + "\n"
    else:
        report = compare_fst_manifests(base_manifest, target_manifest, ext_filter)
        if args.format == "markdown":
            rendered = format_markdown_report(report)
        else:
            rendered = json.dumps(report_to_dict(report), indent=2, ensure_ascii=False) + "\n"

    if args.output is not None:
        args.output.write_text(rendered, encoding="utf-8")
    else:
        sys.stdout.write(rendered)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

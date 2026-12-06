#!/usr/bin/env python3
"""Offline GameCube FST Manifest Explorer & Stage/Asset Tree Query CLI.

Strictly operates on JSON FST manifests (e.g. re_data/fst_manifest.json)
and refuses raw disc/binary images (.iso/.gcm/.rvz/.ciso/.dol).
"""

from __future__ import annotations

import argparse
import fnmatch
import json
import pathlib
import sys
from collections import defaultdict
from typing import Any, Dict, Iterable, List, Optional, Sequence, Set, Tuple

FORBIDDEN_BINARY_EXTENSIONS: Set[str] = {".iso", ".gcm", ".rvz", ".ciso", ".dol"}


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


def extract_top_dir(path: str) -> str:
    stripped = normalize_fst_path(path).lstrip("/")
    if "/" not in stripped:
        return ""
    return stripped.split("/", 1)[0]


def load_fst_manifest(manifest_path: pathlib.Path) -> Dict[str, Any]:
    suffix = manifest_path.suffix.lower()
    if suffix in FORBIDDEN_BINARY_EXTENSIONS:
        raise ValueError(
            f"Refusing to read raw disc/binary file '{manifest_path.name}'; "
            "pass a JSON FST manifest instead."
        )
    data = json.loads(manifest_path.read_text(encoding="utf-8"))
    if not isinstance(data, dict) or "entries" not in data or not isinstance(data["entries"], list):
        raise ValueError(f"Invalid FST manifest structure in {manifest_path}")
    return data


def query_fst_entries(
    manifest: Dict[str, Any],
    *,
    extensions: Optional[Iterable[str]] = None,
    glob_pattern: Optional[str] = None,
    top_dir: Optional[str] = None,
    include_dirs: bool = False,
) -> List[Dict[str, Any]]:
    ext_set: Optional[Set[str]] = None
    if extensions is not None:
        cleaned_exts = {e.strip().lstrip(".").lower() for e in extensions if e.strip()}
        if cleaned_exts:
            ext_set = cleaned_exts

    norm_top_dir = top_dir.strip().strip("/").lower() if top_dir else None
    results: List[Dict[str, Any]] = []

    for entry in manifest.get("entries", []):
        if not isinstance(entry, dict):
            continue
        entry_type = str(entry.get("type", "file")).lower()
        if entry_type == "dir" and not include_dirs:
            continue
        if entry_type not in {"file", "dir"}:
            continue

        path = normalize_fst_path(str(entry.get("path", "")))
        if not path or path == "/":
            continue

        tdir = extract_top_dir(path)
        if norm_top_dir is not None and tdir.lower() != norm_top_dir:
            continue

        ext = extract_extension(path) if entry_type == "file" else ""
        if ext_set is not None:
            if entry_type != "file" or ext not in ext_set:
                continue

        if glob_pattern is not None:
            pat = glob_pattern.strip()
            if pat and not (
                fnmatch.fnmatchcase(path.lower(), pat.lower())
                or fnmatch.fnmatchcase(path.lstrip("/").lower(), pat.lower())
            ):
                continue

        results.append(
            {
                "index": int(entry.get("index", 0)),
                "path": path,
                "type": entry_type,
                "top_dir": tdir,
                "extension": ext,
                "offset": int(entry.get("offset", 0)),
                "size": int(entry.get("size", 0)),
            }
        )

    results.sort(key=lambda item: item["path"])
    return results


def build_summary(manifest: Dict[str, Any], matched_entries: Sequence[Dict[str, Any]]) -> Dict[str, Any]:
    by_ext: Dict[str, Dict[str, int]] = defaultdict(lambda: {"count": 0, "total_bytes": 0})
    by_top_dir: Dict[str, Dict[str, int]] = defaultdict(lambda: {"count": 0, "total_bytes": 0})
    total_bytes = 0

    for item in matched_entries:
        size = int(item.get("size", 0))
        total_bytes += size
        ext_key = item["extension"] or "(none)"
        dir_key = item["top_dir"] or "(root)"
        by_ext[ext_key]["count"] += 1
        by_ext[ext_key]["total_bytes"] += size
        by_top_dir[dir_key]["count"] += 1
        by_top_dir[dir_key]["total_bytes"] += size

    return {
        "game_id": str(manifest.get("game_id", "UNKNOWN")),
        "revision": int(manifest.get("revision", 0)),
        "matched_count": len(matched_entries),
        "total_bytes": total_bytes,
        "by_extension": dict(sorted(by_ext.items())),
        "by_top_dir": dict(sorted(by_top_dir.items())),
    }


def _default_manifest_path() -> pathlib.Path:
    return pathlib.Path(__file__).resolve().parents[1] / "re_data" / "fst_manifest.json"


def build_arg_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Search and summarize GameCube FST JSON manifest entries without touching .iso binaries."
    )
    parser.add_argument(
        "--manifest",
        type=pathlib.Path,
        default=_default_manifest_path(),
        help="Path to fst_manifest.json (defaults to repo re_data/fst_manifest.json).",
    )
    parser.add_argument(
        "--ext",
        action="append",
        default=None,
        help="Filter by file extension (repeatable or comma-separated, e.g. --ext eff --ext bkr,sbb).",
    )
    parser.add_argument(
        "--glob",
        dest="glob_pattern",
        default=None,
        help="Case-insensitive glob filter against FST path (e.g. '/core/st00*.eff').",
    )
    parser.add_argument(
        "--top-dir",
        dest="top_dir",
        default=None,
        help="Filter by top-level directory (e.g. bgm, core, data, movie, pld, se, voice).",
    )
    parser.add_argument(
        "--summary",
        action="store_true",
        help="Print aggregate summary counts and byte totals by extension and top-level directory.",
    )
    parser.add_argument(
        "--json-out",
        type=pathlib.Path,
        default=None,
        help="Optional output path to write JSON report containing summary and matched entries.",
    )
    return parser


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = build_arg_parser()
    args = parser.parse_args(argv)

    ext_list: Optional[List[str]] = None
    if args.ext:
        ext_list = []
        for raw in args.ext:
            ext_list.extend(part.strip() for part in raw.split(",") if part.strip())

    try:
        manifest = load_fst_manifest(args.manifest)
    except (OSError, ValueError, json.JSONDecodeError) as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 2

    matched = query_fst_entries(
        manifest,
        extensions=ext_list,
        glob_pattern=args.glob_pattern,
        top_dir=args.top_dir,
    )
    summary = build_summary(manifest, matched)

    if args.json_out is not None:
        args.json_out.parent.mkdir(parents=True, exist_ok=True)
        payload = {
            "summary": summary,
            "entries": matched,
        }
        args.json_out.write_text(json.dumps(payload, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")

    if args.summary:
        print(
            f"Game={summary['game_id']} rev={summary['revision']} "
            f"matched={summary['matched_count']} total_bytes={summary['total_bytes']}"
        )
        for ext_name, stats in summary["by_extension"].items():
            print(f"  ext=.{ext_name}: count={stats['count']} bytes={stats['total_bytes']}")
        for dir_name, stats in summary["by_top_dir"].items():
            print(f"  dir=/{dir_name}/: count={stats['count']} bytes={stats['total_bytes']}")
    else:
        for item in matched:
            print(f"{item['path']}\t{item['size']}\t0x{item['offset']:08X}")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())

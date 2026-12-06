#!/usr/bin/env python3
"""Showcase Script, SRT Subtitles & MANIFEST Cross-Auditor for Viewtiful Joe WinPort.

Validates:
  1. `docs/SHOWCASE_SUBTITLES_PREVIEW.srt`:
     - Strictly sequential 1-based cue numbering
     - Valid `HH:MM:SS,mmm --> HH:MM:SS,mmm` timecodes
     - Non-inverted cue durations (`end_ms > start_ms`) and monotonic non-overlapping order
     - Non-empty subtitle payload per cue
  2. `media/showcase/MANIFEST.md`:
     - Parses all `SC-M1..M5` shot ID rows (`ID | Category | Status | Capture Method | Asset Path | Resolution / Backend | Description`)
     - Tallies `Verified`, `Captured`, and `Planned` capture counts
     - Rejects duplicate shot IDs or unknown status labels
  3. Optional `docs/SHOWCASE_SCRIPT.md`:
     - Cross-references every `media/showcase/...` asset path mentioned in the script
       against the registered asset paths in `media/showcase/MANIFEST.md`.
"""

from __future__ import annotations

import argparse
import collections
import dataclasses
import json
import pathlib
import re
import sys
from typing import Any, Dict, List, Optional, Sequence, Set, Tuple

SRT_TIMECODE_RE = re.compile(
    r"^(?P<sh>\d{2}):(?P<sm>\d{2}):(?P<ss>\d{2}),(?P<sms>\d{3})\s*-->\s*"
    r"(?P<eh>\d{2}):(?P<em>\d{2}):(?P<es>\d{2}),(?P<ems>\d{3})\s*$"
)

MANIFEST_ROW_RE = re.compile(
    r"^\|\s*`(?P<id>SC-M[1-5]-[0-9A-Za-z]+)`\s*\|\s*`(?P<cat>[^`]+)`\s*\|\s*`(?P<status>[^`]+)`\s*\|"
    r"\s*(?P<method>[^|]+)\|\s*`(?P<path>[^`]+)`\s*\|\s*`(?P<res>[^`]+)`\s*\|\s*(?P<desc>[^|]+)\|$"
)

SCRIPT_ASSET_RE = re.compile(r"`(media/showcase/[^`]+)`")
VALID_MANIFEST_STATUSES: Set[str] = {"Planned", "Captured", "Verified"}


@dataclasses.dataclass
class SrtCue:
    index: int
    start_ms: int
    end_ms: int
    text_lines: List[str]


@dataclasses.dataclass
class ManifestShot:
    shot_id: str
    category: str
    status: str
    capture_method: str
    asset_path: str
    resolution_backend: str
    description: str


def _to_ms(h: str, m: str, s: str, ms: str) -> int:
    return ((int(h) * 3600) + (int(m) * 60) + int(s)) * 1000 + int(ms)


def parse_and_validate_srt(srt_text: str) -> Tuple[List[SrtCue], List[str]]:
    errors: List[str] = []
    cues: List[SrtCue] = []
    normalized = srt_text.replace("\r\n", "\n").replace("\r", "\n").strip()
    if not normalized:
        return [], ["SRT file is empty."]

    blocks = re.split(r"\n{2,}", normalized)
    prev_end_ms = -1

    for expected_idx, block in enumerate(blocks, start=1):
        lines = [ln.rstrip() for ln in block.split("\n") if ln.strip() != ""]
        if len(lines) < 3:
            errors.append(f"SRT block {expected_idx} has fewer than 3 lines.")
            continue

        try:
            cue_idx = int(lines[0].strip())
        except ValueError:
            errors.append(f"SRT block {expected_idx} has non-integer cue index '{lines[0]}'.")
            continue

        if cue_idx != expected_idx:
            errors.append(f"SRT cue index mismatch: expected {expected_idx}, got {cue_idx}.")

        tm = SRT_TIMECODE_RE.match(lines[1].strip())
        if not tm:
            errors.append(f"SRT cue {cue_idx} has invalid timecode line: '{lines[1]}'.")
            continue

        start_ms = _to_ms(tm.group("sh"), tm.group("sm"), tm.group("ss"), tm.group("sms"))
        end_ms = _to_ms(tm.group("eh"), tm.group("em"), tm.group("es"), tm.group("ems"))

        if end_ms <= start_ms:
            errors.append(
                f"SRT cue {cue_idx} has inverted or zero-length timestamp ({start_ms}ms -> {end_ms}ms)."
            )
        if prev_end_ms >= 0 and start_ms < prev_end_ms:
            errors.append(
                f"SRT cue {cue_idx} overlaps previous cue (start {start_ms}ms < prev end {prev_end_ms}ms)."
            )

        payload_lines = [ln.strip() for ln in lines[2:] if ln.strip()]
        if not payload_lines:
            errors.append(f"SRT cue {cue_idx} has empty subtitle text.")

        cues.append(SrtCue(index=cue_idx, start_ms=start_ms, end_ms=end_ms, text_lines=payload_lines))
        prev_end_ms = max(prev_end_ms, end_ms)

    return cues, errors


def parse_and_validate_manifest(manifest_text: str) -> Tuple[List[ManifestShot], List[str]]:
    shots: List[ManifestShot] = []
    errors: List[str] = []
    seen_ids: Set[str] = set()

    for line in manifest_text.splitlines():
        stripped = line.strip()
        if not stripped.startswith("| `SC-M"):
            continue
        m = MANIFEST_ROW_RE.match(stripped)
        if not m:
            errors.append(f"Malformed manifest row: {stripped}")
            continue
        shot_id = m.group("id").strip()
        status = m.group("status").strip()
        if shot_id in seen_ids:
            errors.append(f"Duplicate shot ID in MANIFEST.md: {shot_id}")
        seen_ids.add(shot_id)
        if status not in VALID_MANIFEST_STATUSES:
            errors.append(f"Shot {shot_id} has invalid status '{status}'")

        shots.append(
            ManifestShot(
                shot_id=shot_id,
                category=m.group("cat").strip(),
                status=status,
                capture_method=m.group("method").strip(),
                asset_path=m.group("path").strip(),
                resolution_backend=m.group("res").strip(),
                description=m.group("desc").strip(),
            )
        )

    if not shots:
        errors.append("No SC-M1..M5 shot rows found in MANIFEST.md.")
    return shots, errors


def audit_showcase(
    srt_path: pathlib.Path,
    manifest_path: pathlib.Path,
    script_path: Optional[pathlib.Path] = None,
) -> Dict[str, Any]:
    errors: List[str] = []

    cues: List[SrtCue] = []
    if srt_path.is_file():
        cues, srt_errs = parse_and_validate_srt(srt_path.read_text(encoding="utf-8"))
        errors.extend(srt_errs)
    else:
        errors.append(f"Missing SRT file: {srt_path}")

    shots: List[ManifestShot] = []
    if manifest_path.is_file():
        shots, man_errs = parse_and_validate_manifest(manifest_path.read_text(encoding="utf-8"))
        errors.extend(man_errs)
    else:
        errors.append(f"Missing MANIFEST.md file: {manifest_path}")

    status_counts = collections.Counter(s.status for s in shots)
    milestone_counts = collections.Counter(s.shot_id.split("-")[1] for s in shots)

    unregistered_script_assets: List[str] = []
    if script_path is not None and script_path.is_file():
        known_assets = {s.asset_path for s in shots}
        script_assets = sorted(set(SCRIPT_ASSET_RE.findall(script_path.read_text(encoding="utf-8"))))
        for asset in script_assets:
            if asset == "media/showcase/MANIFEST.md":
                continue
            if asset not in known_assets:
                unregistered_script_assets.append(asset)
                errors.append(f"Script references unregistered manifest asset: {asset}")

    total_duration_ms = cues[-1].end_ms if cues else 0

    return {
        "ok": len(errors) == 0,
        "srt_cue_count": len(cues),
        "srt_total_duration_ms": total_duration_ms,
        "manifest_total_shots": len(shots),
        "status_tallies": {
            "Verified": status_counts.get("Verified", 0),
            "Captured": status_counts.get("Captured", 0),
            "Planned": status_counts.get("Planned", 0),
        },
        "captured_or_verified_count": status_counts.get("Verified", 0) + status_counts.get("Captured", 0),
        "planned_count": status_counts.get("Planned", 0),
        "milestones": dict(sorted(milestone_counts.items())),
        "unregistered_script_assets": unregistered_script_assets,
        "errors": errors,
    }


def build_arg_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Cross-audit Viewtiful Joe showcase SRT subtitles, MANIFEST.md, and SHOWCASE_SCRIPT.md."
    )
    parser.add_argument(
        "--repo",
        type=pathlib.Path,
        default=pathlib.Path(__file__).resolve().parents[1],
        help="Repository root directory.",
    )
    parser.add_argument("--srt", type=pathlib.Path, default=None)
    parser.add_argument("--manifest", type=pathlib.Path, default=None)
    parser.add_argument("--script", type=pathlib.Path, default=None)
    parser.add_argument("--json-out", type=pathlib.Path, default=None)
    return parser


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = build_arg_parser()
    args = parser.parse_args(argv)
    srt_path = args.srt or (args.repo / "docs" / "SHOWCASE_SUBTITLES_PREVIEW.srt")
    manifest_path = args.manifest or (args.repo / "media" / "showcase" / "MANIFEST.md")
    script_path = args.script or (args.repo / "docs" / "SHOWCASE_SCRIPT.md")
    if not script_path.is_file():
        script_path = None

    report = audit_showcase(srt_path, manifest_path, script_path=script_path)
    rendered = json.dumps(report, ensure_ascii=False, indent=2) + "\n"
    if args.json_out is not None:
        args.json_out.parent.mkdir(parents=True, exist_ok=True)
        args.json_out.write_text(rendered, encoding="utf-8")
    print(rendered, end="")
    return 0 if report["ok"] else 1


if __name__ == "__main__":
    raise SystemExit(main())

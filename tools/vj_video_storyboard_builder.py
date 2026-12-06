#!/usr/bin/env python3
"""Showcase video storyboard builder for Viewtiful Joe: Revival (GVFJ08).

Reads docs/SHOWCASE_SCRIPT.md and media/showcase/MANIFEST.md and emits:
  1. FFmpeg chapter metadata (.ffmetadata)
  2. Bilingual SRT subtitles (zh-CN and en-US)
  3. JSON readiness & asset-gap report (Verified / Captured / Planned)
"""

from __future__ import annotations

import argparse
import json
import pathlib
import re
import sys
from dataclasses import asdict, dataclass, field
from typing import Any, Dict, List, Optional, Sequence, Tuple

TIMECODE_RANGE_RE = re.compile(r"(\d{2}):(\d{2})\s*[–\-—]\s*(\d{2}):(\d{2})")
BACKTICK_ASSET_RE = re.compile(r"`(media/[^`]+)`")
SEGMENT_HEADER_RE = re.compile(
    r"^###\s+Segment\s+(\d+)\s*\(`?(\d{2}:\d{2}\s*[–\-—]\s*\d{2}:\d{2})`?\)\s*[—\-–]\s*(.+?)\s*$"
)
VOICEOVER_LINE_RE = re.compile(r"^-\s+\*\*(ZH|EN)\*\*:\s*(.+?)\s*$")
MANIFEST_ROW_RE = re.compile(
    r"^\|\s*`([^`]+)`\s*\|\s*`([^`]+)`\s*\|\s*`([^`]+)`\s*\|\s*([^|]+?)\s*\|\s*`([^`]+)`\s*\|\s*`?([^|`]+?)`?\s*\|\s*([^|]+?)\s*\|$"
)


@dataclass
class StoryboardSegment:
    index: int
    title: str
    start_ms: int
    end_ms: int
    referenced_assets: List[str] = field(default_factory=list)
    visual_direction: str = ""
    voiceover_zh: str = ""
    voiceover_en: str = ""


@dataclass
class ManifestAsset:
    asset_id: str
    category: str
    status: str
    capture_method: str
    asset_path: str
    resolution_backend: str
    description: str


def parse_mmss_range_ms(text: str) -> Optional[Tuple[int, int]]:
    m = TIMECODE_RANGE_RE.search(text)
    if not m:
        return None
    s_min, s_sec, e_min, e_sec = int(m.group(1)), int(m.group(2)), int(m.group(3)), int(m.group(4))
    start_ms = (s_min * 60 + s_sec) * 1000
    end_ms = (e_min * 60 + e_sec) * 1000
    if end_ms < start_ms:
        raise ValueError(f"Negative segment duration in range: {text}")
    return start_ms, end_ms


def clean_quote_wrapping(text: str) -> str:
    s = text.strip()
    pairs = [("“", "”"), ('"', '"'), ("‘", "’")]
    for left, right in pairs:
        if s.startswith(left) and s.endswith(right) and len(s) >= 2:
            s = s[1:-1].strip()
    return s


def parse_showcase_script(script_text: str) -> List[StoryboardSegment]:
    segments_by_index: Dict[int, StoryboardSegment] = {}

    # 1) Parse timeline markdown table
    row_idx = 0
    for line in script_text.splitlines():
        stripped = line.strip()
        if not stripped.startswith("|") or stripped.startswith("| :---") or stripped.startswith("| Timecode"):
            continue
        cells = [c.strip() for c in stripped.strip("|").split("|")]
        if len(cells) < 4:
            continue
        tc = parse_mmss_range_ms(cells[0])
        if tc is None:
            continue
        row_idx += 1
        raw_title = re.sub(r"^\*\*|\*\*$", "", cells[1]).strip()
        raw_title = re.sub(r"^\d+\.\s*", "", raw_title).strip()
        assets = BACKTICK_ASSET_RE.findall(cells[2])
        segments_by_index[row_idx] = StoryboardSegment(
            index=row_idx,
            title=raw_title,
            start_ms=tc[0],
            end_ms=tc[1],
            referenced_assets=assets,
            visual_direction=cells[3],
        )

    # 2) Parse bilingual voiceover blocks
    active_seg: Optional[StoryboardSegment] = None
    for line in script_text.splitlines():
        stripped = line.strip()
        hdr = SEGMENT_HEADER_RE.match(stripped)
        if hdr:
            seg_num = int(hdr.group(1))
            tc = parse_mmss_range_ms(hdr.group(2))
            if seg_num not in segments_by_index and tc is not None:
                segments_by_index[seg_num] = StoryboardSegment(
                    index=seg_num,
                    title=hdr.group(3).strip(),
                    start_ms=tc[0],
                    end_ms=tc[1],
                )
            active_seg = segments_by_index.get(seg_num)
            continue

        if active_seg is not None:
            vo = VOICEOVER_LINE_RE.match(stripped)
            if vo:
                lang, text = vo.group(1), clean_quote_wrapping(vo.group(2))
                if lang == "ZH":
                    active_seg.voiceover_zh = text
                else:
                    active_seg.voiceover_en = text

    return [segments_by_index[k] for k in sorted(segments_by_index.keys())]


def parse_showcase_manifest(manifest_text: str) -> List[ManifestAsset]:
    assets: List[ManifestAsset] = []
    for line in manifest_text.splitlines():
        m = MANIFEST_ROW_RE.match(line.strip())
        if not m:
            continue
        assets.append(
            ManifestAsset(
                asset_id=m.group(1).strip(),
                category=m.group(2).strip(),
                status=m.group(3).strip(),
                capture_method=m.group(4).strip(),
                asset_path=m.group(5).strip(),
                resolution_backend=m.group(6).strip(),
                description=m.group(7).strip(),
            )
        )
    return assets


def escape_ffmetadata_value(value: str) -> str:
    return (
        value.replace("\\", "\\\\")
        .replace("=", "\\=")
        .replace(";", "\\;")
        .replace("#", "\\#")
        .replace("\n", " ")
    )


def build_ffmetadata(segments: Sequence[StoryboardSegment], title: str = "Viewtiful Joe: Revival (GVFJ08) Showcase") -> str:
    lines: List[str] = [
        ";FFMETADATA1",
        f"title={escape_ffmetadata_value(title)}",
        "",
    ]
    for seg in segments:
        lines.extend(
            [
                "[CHAPTER]",
                "TIMEBASE=1/1000",
                f"START={seg.start_ms}",
                f"END={seg.end_ms}",
                f"title={escape_ffmetadata_value(f'{seg.index}. {seg.title}')}",
                "",
            ]
        )
    return "\n".join(lines)


def format_srt_timestamp(ms: int) -> str:
    total_sec, millis = divmod(max(0, ms), 1000)
    hours, rem = divmod(total_sec, 3600)
    minutes, seconds = divmod(rem, 60)
    return f"{hours:02d}:{minutes:02d}:{seconds:02d},{millis:03d}"


def build_srt(segments: Sequence[StoryboardSegment], lang: str = "zh-CN") -> str:
    blocks: List[str] = []
    cue_idx = 0
    for seg in segments:
        if lang == "zh-CN":
            text = seg.voiceover_zh or seg.title
        elif lang == "en-US":
            text = seg.voiceover_en or seg.title
        else:
            zh = seg.voiceover_zh or seg.title
            en = seg.voiceover_en or seg.title
            text = f"{zh}\n{en}"
        cue_idx += 1
        blocks.append(
            f"{cue_idx}\n"
            f"{format_srt_timestamp(seg.start_ms)} --> {format_srt_timestamp(seg.end_ms)}\n"
            f"{text}\n"
        )
    return "\n".join(blocks)


def build_readiness_report(
    segments: Sequence[StoryboardSegment],
    manifest_assets: Sequence[ManifestAsset],
) -> Dict[str, Any]:
    by_path: Dict[str, ManifestAsset] = {a.asset_path: a for a in manifest_assets}
    status_counts: Dict[str, int] = {"Verified": 0, "Captured": 0, "Planned": 0, "Other": 0}
    gaps: List[Dict[str, str]] = []

    for asset in manifest_assets:
        if asset.status in status_counts:
            status_counts[asset.status] += 1
        else:
            status_counts["Other"] += 1
        if asset.status != "Verified":
            gaps.append(
                {
                    "asset_id": asset.asset_id,
                    "status": asset.status,
                    "asset_path": asset.asset_path,
                    "capture_method": asset.capture_method,
                    "description": asset.description,
                }
            )

    script_unverified: List[Dict[str, Any]] = []
    missing_from_manifest: List[str] = []
    seen_missing = set()

    for seg in segments:
        for ref_path in seg.referenced_assets:
            m_asset = by_path.get(ref_path)
            if m_asset is None:
                if ref_path not in seen_missing:
                    seen_missing.add(ref_path)
                    missing_from_manifest.append(ref_path)
            elif m_asset.status != "Verified":
                script_unverified.append(
                    {
                        "segment": seg.index,
                        "segment_title": seg.title,
                        "asset_id": m_asset.asset_id,
                        "asset_path": ref_path,
                        "status": m_asset.status,
                    }
                )

    total_assets = len(manifest_assets)
    verified_pct = round((status_counts["Verified"] / total_assets) * 100.0, 1) if total_assets else 0.0
    total_duration_ms = max((seg.end_ms for seg in segments), default=0)

    return {
        "segment_count": len(segments),
        "total_duration_sec": total_duration_ms / 1000.0,
        "manifest_asset_count": total_assets,
        "status_counts": status_counts,
        "verified_ratio_pct": verified_pct,
        "ready_for_final_render": (len(gaps) == 0 and len(missing_from_manifest) == 0),
        "asset_gaps": gaps,
        "script_unverified_references": script_unverified,
        "missing_from_manifest": missing_from_manifest,
        "segments": [asdict(s) for s in segments],
    }


def parse_args(argv: Optional[Sequence[str]] = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Build FFmpeg chapter metadata, bilingual SRT subtitles, and readiness report for showcase video."
    )
    parser.add_argument("--script", required=True, type=pathlib.Path, help="Path to docs/SHOWCASE_SCRIPT.md")
    parser.add_argument("--manifest", required=True, type=pathlib.Path, help="Path to media/showcase/MANIFEST.md")
    parser.add_argument("--out-dir", required=True, type=pathlib.Path, help="Directory to write generated files")
    return parser.parse_args(argv)


def main(argv: Optional[Sequence[str]] = None) -> int:
    args = parse_args(argv)
    script_text = args.script.read_text(encoding="utf-8")
    manifest_text = args.manifest.read_text(encoding="utf-8")

    segments = parse_showcase_script(script_text)
    assets = parse_showcase_manifest(manifest_text)
    report = build_readiness_report(segments, assets)

    args.out_dir.mkdir(parents=True, exist_ok=True)
    (args.out_dir / "showcase_chapters.ffmetadata").write_text(build_ffmetadata(segments), encoding="utf-8")
    (args.out_dir / "showcase.zh-CN.srt").write_text(build_srt(segments, "zh-CN"), encoding="utf-8")
    (args.out_dir / "showcase.en-US.srt").write_text(build_srt(segments, "en-US"), encoding="utf-8")
    (args.out_dir / "showcase_readiness.json").write_text(
        json.dumps(report, indent=2, ensure_ascii=False) + "\n", encoding="utf-8"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

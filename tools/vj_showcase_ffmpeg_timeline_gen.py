#!/usr/bin/env python3
"""
Full Bilingual Video Narration & Subtitle Timeline Assembler for Viewtiful Joe WinPort.

Validates captured & planned shots in `media/showcase/MANIFEST.md`, aligns
`docs/SHOWCASE_NARRATION_ZH_EN.md` to strictly monotonic, non-overlapping `.srt`
subtitles (`zh_CN` & `en_US`), and generates deterministic FFmpeg concat/filter
command manifests.
"""

from __future__ import annotations

import argparse
import dataclasses
import json
import re
import sys
from pathlib import Path
from typing import Any, Dict, List, Optional, Sequence, Tuple

MANIFEST_ROW_RE = re.compile(
    r"^\|\s*`(?P<id>SC-[A-Za-z0-9-]+)`\s*\|\s*`(?P<category>[^`]+)`\s*\|\s*`(?P<status>[^`]+)`\s*\|\s*"
    r"(?P<method>[^|]+?)\s*\|\s*`(?P<path>[^`]+)`\s*\|\s*`(?P<res>[^`]+)`\s*\|\s*(?P<desc>[^|]+?)\s*\|$"
)
SEGMENT_HEADER_RE = re.compile(
    r"^##\s+Segment\s+(?P<num>\d+)\s*\(\s*`?(?P<start>\d{2}:\d{2})\s*[–\-~]\s*(?P<end>\d{2}:\d{2})`?\s*\)\s*[—\-]+\s*(?P<title>.+?)\s*$"
)
SHOT_ID_RE = re.compile(r"\bSC-M\d+-\d+[a-z]?\b")


@dataclasses.dataclass(frozen=True)
class ManifestShot:
    shot_id: str
    category: str
    status: str
    capture_method: str
    asset_path: str
    resolution_backend: str
    description: str


@dataclasses.dataclass(frozen=True)
class NarrationSegment:
    segment_index: int
    title: str
    start_ms: int
    end_ms: int
    shot_ids: Tuple[str, ...]
    zh_text: str
    en_text: str


@dataclasses.dataclass(frozen=True)
class SrtCue:
    index: int
    start_ms: int
    end_ms: int
    text: str


def parse_mmss_to_ms(mmss: str) -> int:
    m_str, s_str = mmss.strip().split(":")
    return (int(m_str) * 60 + int(s_str)) * 1000


def format_srt_ms(ms: int) -> str:
    if ms < 0:
        ms = 0
    hours = ms // 3_600_000
    rem = ms % 3_600_000
    minutes = rem // 60_000
    rem %= 60_000
    seconds = rem // 1000
    millis = rem % 1000
    return f"{hours:02d}:{minutes:02d}:{seconds:02d},{millis:03d}"


def _clean_narration_quotes(text: str) -> str:
    t = text.strip()
    if (t.startswith("“") and t.endswith("”")) or (t.startswith('"') and t.endswith('"')):
        t = t[1:-1].strip()
    return t


def parse_manifest_shots(manifest_text: str) -> Dict[str, ManifestShot]:
    shots: Dict[str, ManifestShot] = {}
    for line in manifest_text.splitlines():
        m = MANIFEST_ROW_RE.match(line.strip())
        if not m:
            continue
        shot = ManifestShot(
            shot_id=m.group("id").strip(),
            category=m.group("category").strip(),
            status=m.group("status").strip(),
            capture_method=m.group("method").strip(),
            asset_path=m.group("path").strip(),
            resolution_backend=m.group("res").strip(),
            description=m.group("desc").strip(),
        )
        shots[shot.shot_id] = shot
    return shots


def parse_narration_segments(narration_text: str) -> List[NarrationSegment]:
    lines = narration_text.splitlines()
    blocks: List[Tuple[re.Match[str], List[str]]] = []
    cur_match: Optional[re.Match[str]] = None
    cur_lines: List[str] = []

    for line in lines:
        hm = SEGMENT_HEADER_RE.match(line.strip())
        if hm:
            if cur_match is not None:
                blocks.append((cur_match, cur_lines))
            cur_match = hm
            cur_lines = []
        elif cur_match is not None:
            cur_lines.append(line)
    if cur_match is not None:
        blocks.append((cur_match, cur_lines))

    segments: List[NarrationSegment] = []
    for hm, body in blocks:
        seg_num = int(hm.group("num"))
        start_ms = parse_mmss_to_ms(hm.group("start"))
        end_ms = parse_mmss_to_ms(hm.group("end"))
        title = hm.group("title").strip()

        shot_ids: List[str] = []
        zh_parts: List[str] = []
        en_parts: List[str] = []
        mode: Optional[str] = None

        for raw in body:
            stripped = raw.strip()
            if stripped.startswith("**对应镜头**"):
                for sid in SHOT_ID_RE.findall(stripped):
                    if sid not in shot_ids:
                        shot_ids.append(sid)
                mode = None
            elif "中文口播" in stripped:
                mode = "zh"
            elif "英文口播" in stripped:
                mode = "en"
            elif stripped.startswith("---"):
                mode = None
            elif stripped and mode == "zh":
                zh_parts.append(_clean_narration_quotes(stripped))
            elif stripped and mode == "en":
                en_parts.append(_clean_narration_quotes(stripped))

        segments.append(
            NarrationSegment(
                segment_index=seg_num,
                title=title,
                start_ms=start_ms,
                end_ms=end_ms,
                shot_ids=tuple(shot_ids),
                zh_text=" ".join(zh_parts).strip(),
                en_text=" ".join(en_parts).strip(),
            )
        )
    return segments


def _split_sentences(text: str, lang: str) -> List[str]:
    if not text:
        return []
    if lang == "zh_CN":
        parts = [p.strip() for p in re.split(r"(?<=[。！？])", text) if p.strip()]
    else:
        parts = [p.strip() for p in re.split(r"(?<=[.!?])\s+", text) if p.strip()]
    return parts if parts else [text]


def build_monotonic_srt_cues(segments: Sequence[NarrationSegment], lang: str) -> List[SrtCue]:
    cues: List[SrtCue] = []
    idx = 1
    prev_end = 0
    for seg in segments:
        seg_start = max(seg.start_ms, prev_end)
        seg_end = seg.end_ms
        if seg_end <= seg_start:
            continue
        raw_text = seg.zh_text if lang == "zh_CN" else seg.en_text
        sentences = _split_sentences(raw_text, lang)
        if not sentences:
            continue

        total_weight = sum(max(len(s), 1) for s in sentences)
        dur = seg_end - seg_start
        cursor = seg_start
        for i, sent in enumerate(sentences):
            if i == len(sentences) - 1:
                cue_end = seg_end
            else:
                share = max(500, int(round(dur * (max(len(sent), 1) / total_weight))))
                cue_end = min(seg_end - 200 * (len(sentences) - 1 - i), cursor + share)
                if cue_end <= cursor:
                    cue_end = cursor + 200
            cues.append(SrtCue(index=idx, start_ms=cursor, end_ms=cue_end, text=sent))
            idx += 1
            cursor = cue_end
        prev_end = seg_end
    return cues


def render_srt(cues: Sequence[SrtCue]) -> str:
    blocks: List[str] = []
    for c in cues:
        blocks.append(f"{c.index}\n{format_srt_ms(c.start_ms)} --> {format_srt_ms(c.end_ms)}\n{c.text}\n")
    return "\n".join(blocks)


def validate_monotonic_cues(cues: Sequence[SrtCue]) -> List[str]:
    errors: List[str] = []
    prev_end = -1
    for i, c in enumerate(cues, start=1):
        if c.index != i:
            errors.append(f"Cue index mismatch at {i}: got {c.index}")
        if c.start_ms >= c.end_ms:
            errors.append(f"Cue {c.index} has non-positive duration ({c.start_ms} >= {c.end_ms})")
        if c.start_ms < prev_end:
            errors.append(f"Cue {c.index} overlaps previous cue ({c.start_ms} < {prev_end})")
        prev_end = c.end_ms
    return errors


def assemble_showcase_timeline(
    manifest_path: Path,
    narration_path: Path,
    out_dir: Optional[Path] = None,
    dry_run: bool = False,
) -> Dict[str, Any]:
    manifest_text = manifest_path.read_text(encoding="utf-8")
    narration_text = narration_path.read_text(encoding="utf-8")

    shots = parse_manifest_shots(manifest_text)
    segments = parse_narration_segments(narration_text)

    errors: List[str] = []
    missing_shots: List[str] = []
    planned_shots_used: List[str] = []
    captured_or_verified_used: List[str] = []

    if not segments:
        errors.append("No narration segments parsed from narration markdown.")

    timeline_entries: List[Dict[str, Any]] = []
    concat_lines: List[str] = []

    prev_end_ms = 0
    for seg in segments:
        if seg.start_ms < prev_end_ms or seg.end_ms <= seg.start_ms:
            errors.append(f"Segment {seg.segment_index} has invalid/overlapping range {seg.start_ms}..{seg.end_ms}")
        prev_end_ms = seg.end_ms

        seg_duration_sec = (seg.end_ms - seg.start_ms) / 1000.0
        resolved_assets: List[Dict[str, Any]] = []
        per_shot_dur = seg_duration_sec / max(len(seg.shot_ids), 1)

        for sid in seg.shot_ids:
            if sid not in shots:
                if sid not in missing_shots:
                    missing_shots.append(sid)
                errors.append(f"Segment {seg.segment_index} references unknown shot ID '{sid}'")
                continue
            sh = shots[sid]
            if sh.status.lower() == "planned":
                if sid not in planned_shots_used:
                    planned_shots_used.append(sid)
            else:
                if sid not in captured_or_verified_used:
                    captured_or_verified_used.append(sid)

            resolved_assets.append({
                "shot_id": sh.shot_id,
                "status": sh.status,
                "asset_path": sh.asset_path,
                "duration_sec": round(per_shot_dur, 3),
            })
            concat_lines.append(f"file '{sh.asset_path}'")
            if not sh.asset_path.lower().endswith((".mp4", ".mkv", ".mov")):
                concat_lines.append(f"duration {per_shot_dur:.3f}")

        timeline_entries.append({
            "segment_index": seg.segment_index,
            "title": seg.title,
            "start_ms": seg.start_ms,
            "end_ms": seg.end_ms,
            "duration_sec": round(seg_duration_sec, 3),
            "shots": resolved_assets,
        })

    zh_cues = build_monotonic_srt_cues(segments, "zh_CN")
    en_cues = build_monotonic_srt_cues(segments, "en_US")
    errors.extend(validate_monotonic_cues(zh_cues))
    errors.extend(validate_monotonic_cues(en_cues))

    zh_srt_text = render_srt(zh_cues)
    en_srt_text = render_srt(en_cues)

    ffmpeg_cmd = [
        "ffmpeg",
        "-y",
        "-f", "concat",
        "-safe", "0",
        "-i", "concat_list.txt",
        "-vf", "scale=1920:1080:force_original_aspect_ratio=decrease,pad=1920:1080:(ow-iw)/2:(oh-ih)/2,fps=60",
        "-c:v", "libx264",
        "-pix_fmt", "yuv420p",
        "-movflags", "+faststart",
        "viewtiful_joe_showcase_1080p60.mp4",
    ]

    result: Dict[str, Any] = {
        "ok": len(errors) == 0,
        "dry_run": dry_run,
        "manifest_shot_count": len(shots),
        "segment_count": len(segments),
        "zh_cue_count": len(zh_cues),
        "en_cue_count": len(en_cues),
        "captured_or_verified_shots": sorted(captured_or_verified_used),
        "planned_shots_referenced": sorted(planned_shots_used),
        "missing_shots": sorted(missing_shots),
        "timeline": timeline_entries,
        "ffmpeg_command": ffmpeg_cmd,
        "ffmpeg_command_str": " ".join(ffmpeg_cmd),
        "errors": errors,
    }

    if out_dir is not None and not dry_run:
        out_dir.mkdir(parents=True, exist_ok=True)
        (out_dir / "showcase_zh_CN.srt").write_text(zh_srt_text, encoding="utf-8")
        (out_dir / "showcase_en_US.srt").write_text(en_srt_text, encoding="utf-8")
        (out_dir / "concat_list.txt").write_text("\n".join(concat_lines) + "\n", encoding="utf-8")
        (out_dir / "ffmpeg_timeline_manifest.json").write_text(
            json.dumps(result, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
        )
        (out_dir / "assemble_showcase_dryrun.txt").write_text(
            result["ffmpeg_command_str"] + "\n", encoding="utf-8"
        )

    return result


def main(argv: Optional[List[str]] = None) -> int:
    parser = argparse.ArgumentParser(
        description="Assemble bilingual showcase SRT subtitles and deterministic FFmpeg timeline manifests."
    )
    parser.add_argument("--repo-root", type=Path, default=Path("."))
    parser.add_argument("--manifest", type=Path, default=None)
    parser.add_argument("--narration", type=Path, default=None)
    parser.add_argument("--out-dir", type=Path, default=None)
    parser.add_argument("--json-out", type=Path, default=None)
    parser.add_argument("--dry-run", action="store_true")
    args = parser.parse_args(argv)

    manifest_path = args.manifest or (args.repo_root / "media" / "showcase" / "MANIFEST.md")
    narration_path = args.narration or (args.repo_root / "docs" / "SHOWCASE_NARRATION_ZH_EN.md")

    rep = assemble_showcase_timeline(manifest_path, narration_path, args.out_dir, dry_run=args.dry_run)
    rendered = json.dumps(rep, ensure_ascii=False, indent=2)
    if args.json_out is not None:
        args.json_out.parent.mkdir(parents=True, exist_ok=True)
        args.json_out.write_text(rendered + "\n", encoding="utf-8")
    else:
        print(rendered)
    return 0 if rep["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())

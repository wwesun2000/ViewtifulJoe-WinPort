#!/usr/bin/env python3
"""Unit tests for tools/vj_video_storyboard_builder.py."""

from __future__ import annotations

import json
import pathlib
import sys
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools"))

import vj_video_storyboard_builder as builder  # noqa: E402

SAMPLE_SCRIPT = """# Showcase Script

## Storyboard Timeline

| Timecode | Segment | Primary Visual Asset(s) | Visual Direction |
| :--- | :--- | :--- | :--- |
| `00:00 – 00:20` | **1. Opening Hook** | `media/showcase/m2_title_screen.png` | Title intro |
| `00:20 – 00:55` | **2. Gameplay VFX** | `media/showcase/raw/m3_vfx_film_mask.mp4` | Live combat |

## Bilingual Voiceover Script

### Segment 1 (`00:00 – 00:20`) — Opening Hook
- **ZH**: “原生高清重制开场。”
- **EN**: "Native HD opening hook."

### Segment 2 (`00:20 – 00:55`) — Gameplay VFX
- **ZH**: “慢动作与胶片遮罩实机展示。”
- **EN**: "Slow motion and film mask showcase."
"""

SAMPLE_MANIFEST = """# Manifest

| ID | Category | Status | Capture Method | Asset Path | Resolution / Backend | Description |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `SC-M2-01` | `Boot-Title` | `Verified` | `--mcp-stdio` | `media/showcase/m2_title_screen.png` | `1708x960 / Vulkan 1.3` | Title frame |
| `SC-M1-01` | `Launcher` | `Captured` | Mockup | `media/showcase/m1_launcher_mockup.jpg` | `960x600 / Static UI` | Launcher draft |
| `SC-M3-03` | `VFX-Gameplay` | `Planned` | Local OBS | `media/showcase/raw/m3_vfx_film_mask.mp4` | `1920x1080 / 60fps` | VFX clip |
"""


class TestVideoStoryboardBuilder(unittest.TestCase):
    def test_parse_script_and_emit_ffmetadata_and_srt(self) -> None:
        segments = builder.parse_showcase_script(SAMPLE_SCRIPT)
        self.assertEqual(len(segments), 2)
        self.assertEqual(segments[0].start_ms, 0)
        self.assertEqual(segments[0].end_ms, 20000)
        self.assertEqual(segments[0].voiceover_zh, "原生高清重制开场。")
        self.assertEqual(segments[1].end_ms, 55000)
        self.assertEqual(segments[1].voiceover_en, "Slow motion and film mask showcase.")

        ffmeta = builder.build_ffmetadata(segments)
        self.assertIn(";FFMETADATA1", ffmeta)
        self.assertIn("START=20000", ffmeta)
        self.assertIn("END=55000", ffmeta)
        self.assertIn("title=2. Gameplay VFX", ffmeta)

        srt_zh = builder.build_srt(segments, "zh-CN")
        srt_en = builder.build_srt(segments, "en-US")
        self.assertIn("00:00:00,000 --> 00:00:20,000", srt_zh)
        self.assertIn("原生高清重制开场。", srt_zh)
        self.assertIn("00:00:20,000 --> 00:00:55,000", srt_en)
        self.assertIn("Slow motion and film mask showcase.", srt_en)

    def test_readiness_report_and_cli_generation(self) -> None:
        segments = builder.parse_showcase_script(SAMPLE_SCRIPT)
        assets = builder.parse_showcase_manifest(SAMPLE_MANIFEST)
        report = builder.build_readiness_report(segments, assets)

        self.assertEqual(report["manifest_asset_count"], 3)
        self.assertEqual(report["status_counts"]["Verified"], 1)
        self.assertEqual(report["status_counts"]["Captured"], 1)
        self.assertEqual(report["status_counts"]["Planned"], 1)
        self.assertFalse(report["ready_for_final_render"])
        self.assertEqual(len(report["asset_gaps"]), 2)
        self.assertEqual(len(report["script_unverified_references"]), 1)
        self.assertEqual(report["script_unverified_references"][0]["asset_id"], "SC-M3-03")

        with tempfile.TemporaryDirectory() as tmpdir:
            tmp = pathlib.Path(tmpdir)
            s_path = tmp / "SHOWCASE_SCRIPT.md"
            m_path = tmp / "MANIFEST.md"
            out_dir = tmp / "out"
            s_path.write_text(SAMPLE_SCRIPT, encoding="utf-8")
            m_path.write_text(SAMPLE_MANIFEST, encoding="utf-8")

            rc = builder.main(["--script", str(s_path), "--manifest", str(m_path), "--out-dir", str(out_dir)])
            self.assertEqual(rc, 0)
            self.assertTrue((out_dir / "showcase_chapters.ffmetadata").exists())
            self.assertTrue((out_dir / "showcase.zh-CN.srt").exists())
            self.assertTrue((out_dir / "showcase.en-US.srt").exists())
            loaded = json.loads((out_dir / "showcase_readiness.json").read_text(encoding="utf-8"))
            self.assertEqual(loaded["segment_count"], 2)


if __name__ == "__main__":
    unittest.main()

#!/usr/bin/env python3
"""Unit tests for tools/vj_showcase_ffmpeg_timeline_gen.py."""

from __future__ import annotations

import json
import sys
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools"))

import vj_showcase_ffmpeg_timeline_gen as gen  # noqa: E402

SAMPLE_MANIFEST = """\
# Showcase Manifest
| ID | Category | Status | Capture Method | Asset Path | Resolution / Backend | Description |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `SC-M1-01` | `Launcher` | `Captured` | `--dump-launcher` | `media/showcase/m1_launcher.png` | `960x600 / Static` | Static launcher |
| `SC-M2-01` | `Boot-Title` | `Verified` | `--mcp-stdio` | `media/showcase/m2_title.png` | `1708x960 / Vulkan` | Title screen |
| `SC-M5-01` | `VFX-Gameplay` | `Planned` | `OBS` | `media/showcase/raw/m5_demo.mp4` | `1920x1080 / 60fps` | Gameplay demo |
"""

SAMPLE_NARRATION = """\
# Bilingual Narration

## Segment 1 (`00:00 – 00:20`) — Opening

**对应镜头**：`SC-M2-01`（`media/showcase/m2_title.png`）→ `SC-M1-01`（`media/showcase/m1_launcher.png`）

- **中文口播（ZH）**
  “二十年前的漫画动作神作重返高清银幕。零版权资产内置，原生开镜！”
- **英文口播（EN）**
  "Twenty years later, the comic action classic returns in HD. Zero copyrighted assets bundled!"

## Segment 2 (`00:20 – 00:45`) — Gameplay

**对应镜头**：`SC-M5-01`（`media/showcase/raw/m5_demo.mp4`）

- **中文口播（ZH）**
  “慢动作反弹飞弹，马赫极速点燃烈焰。”
- **英文口播（EN）**
  "Deflect missiles in Slow and ignite Mach Speed flurries."
"""


class TestShowcaseFfmpegTimelineGen(unittest.TestCase):
    def test_monotonic_srt_and_deterministic_ffmpeg_output(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            m_path = root / "MANIFEST.md"
            n_path = root / "NARRATION.md"
            out1 = root / "out1"
            out2 = root / "out2"
            m_path.write_text(SAMPLE_MANIFEST, encoding="utf-8")
            n_path.write_text(SAMPLE_NARRATION, encoding="utf-8")

            r1 = gen.assemble_showcase_timeline(m_path, n_path, out1, dry_run=False)
            r2 = gen.assemble_showcase_timeline(m_path, n_path, out2, dry_run=False)

            self.assertTrue(r1["ok"], f"Unexpected errors: {r1['errors']}")
            self.assertEqual(r1["missing_shots"], [])
            self.assertEqual(r1["segment_count"], 2)
            self.assertGreaterEqual(r1["zh_cue_count"], 3)
            self.assertGreaterEqual(r1["en_cue_count"], 3)
            self.assertEqual(r1["planned_shots_referenced"], ["SC-M5-01"])
            self.assertEqual(r1["captured_or_verified_shots"], ["SC-M1-01", "SC-M2-01"])

            # Deterministic outputs across repeated runs
            self.assertEqual(
                (out1 / "showcase_zh_CN.srt").read_text(encoding="utf-8"),
                (out2 / "showcase_zh_CN.srt").read_text(encoding="utf-8"),
            )
            self.assertEqual(
                (out1 / "showcase_en_US.srt").read_text(encoding="utf-8"),
                (out2 / "showcase_en_US.srt").read_text(encoding="utf-8"),
            )
            self.assertEqual(
                (out1 / "concat_list.txt").read_text(encoding="utf-8"),
                (out2 / "concat_list.txt").read_text(encoding="utf-8"),
            )
            self.assertIn("ffmpeg -y -f concat", r1["ffmpeg_command_str"])

            # Dry-run CLI check
            dry_json = root / "dry.json"
            rc = gen.main([
                "--manifest", str(m_path),
                "--narration", str(n_path),
                "--out-dir", str(root / "should_not_create"),
                "--json-out", str(dry_json),
                "--dry-run",
            ])
            self.assertEqual(rc, 0)
            self.assertFalse((root / "should_not_create").exists())
            parsed = json.loads(dry_json.read_text(encoding="utf-8"))
            self.assertTrue(parsed["ok"])
            self.assertTrue(parsed["dry_run"])

    def test_missing_shot_reference_detected(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            m_path = root / "MANIFEST.md"
            n_path = root / "NARRATION.md"
            m_path.write_text(SAMPLE_MANIFEST, encoding="utf-8")
            n_path.write_text(
                SAMPLE_NARRATION.replace("SC-M2-01", "SC-M9-99"),
                encoding="utf-8",
            )
            rep = gen.assemble_showcase_timeline(m_path, n_path, dry_run=True)
            self.assertFalse(rep["ok"])
            self.assertIn("SC-M9-99", rep["missing_shots"])

    def test_real_repo_manifest_and_narration_if_present(self) -> None:
        m_path = REPO_ROOT / "media" / "showcase" / "MANIFEST.md"
        n_path = REPO_ROOT / "docs" / "SHOWCASE_NARRATION_ZH_EN.md"
        if not (m_path.is_file() and n_path.is_file()):
            return
        rep = gen.assemble_showcase_timeline(m_path, n_path, dry_run=True)
        self.assertTrue(rep["ok"], f"Real showcase timeline errors: {rep['errors']}")
        self.assertEqual(rep["missing_shots"], [])
        self.assertEqual(rep["segment_count"], 6)


if __name__ == "__main__":
    unittest.main()

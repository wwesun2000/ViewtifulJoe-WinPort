import json
import pathlib
import sys
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from tools import vj_showcase_storyboard_audit as auditor


VALID_SRT = """1
00:00:00,000 --> 00:00:09,500
红侠乔重返高清银幕。
Viewtiful Joe returns in native HD.

2
00:00:09,800 --> 00:00:20,000
零动效静态启动器与 16:9 真宽屏。
Zero-motion launcher and 16:9 true widescreen.
"""

SAMPLE_MANIFEST = """# Showcase Manifest

| ID | Category | Status | Capture Method | Asset Path | Resolution / Backend | Description |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `SC-M1-01` | `Launcher` | `Captured` | static mockup | `media/showcase/m1_launcher_mockup.jpg` | `960x600 / Static UI` | Static launcher mockup |
| `SC-M2-01` | `Boot-Title` | `Verified` | `--mcp-stdio screenshot` | `media/showcase/m2_title_screen.png` | `1708x960 / Vulkan 1.3` | Title screen |
| `SC-M3-03` | `VFX-Gameplay` | `Planned` | OBS | `media/showcase/raw/m3_vfx_film_mask.mp4` | `1920x1080 / 60fps` | VFX gameplay |
| `SC-M5-01` | `VFX-Gameplay` | `Planned` | OBS | `media/showcase/raw/m5_full_showcase.mp4` | `1920x1080 / 60fps` | Full showcase |
"""


class TestShowcaseStoryboardAudit(unittest.TestCase):
    def test_valid_srt_and_manifest_tallies(self):
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            srt = root / "preview.srt"
            man = root / "MANIFEST.md"
            scr = root / "SHOWCASE_SCRIPT.md"
            out_json = root / "audit.json"

            srt.write_text(VALID_SRT, encoding="utf-8")
            man.write_text(SAMPLE_MANIFEST, encoding="utf-8")
            scr.write_text(
                "Uses `media/showcase/m1_launcher_mockup.jpg` and `media/showcase/m2_title_screen.png`.\n",
                encoding="utf-8",
            )

            rc = auditor.main(
                [
                    "--srt",
                    str(srt),
                    "--manifest",
                    str(man),
                    "--script",
                    str(scr),
                    "--json-out",
                    str(out_json),
                ]
            )
            self.assertEqual(rc, 0)
            rep = json.loads(out_json.read_text(encoding="utf-8"))
            self.assertTrue(rep["ok"])
            self.assertEqual(rep["srt_cue_count"], 2)
            self.assertEqual(rep["srt_total_duration_ms"], 20000)
            self.assertEqual(rep["manifest_total_shots"], 4)
            self.assertEqual(rep["status_tallies"]["Verified"], 1)
            self.assertEqual(rep["status_tallies"]["Captured"], 1)
            self.assertEqual(rep["status_tallies"]["Planned"], 2)
            self.assertEqual(rep["captured_or_verified_count"], 2)
            self.assertEqual(rep["planned_count"], 2)

    def test_inverted_timestamp_fails_audit(self):
        bad_srt = """1
00:00:12,000 --> 00:00:08,000
Inverted cue should fail.
"""
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            srt = root / "bad.srt"
            man = root / "MANIFEST.md"
            srt.write_text(bad_srt, encoding="utf-8")
            man.write_text(SAMPLE_MANIFEST, encoding="utf-8")

            rc = auditor.main(["--srt", str(srt), "--manifest", str(man)])
            self.assertNotEqual(rc, 0)
            rep = auditor.audit_showcase(srt, man)
            self.assertFalse(rep["ok"])
            self.assertTrue(any("inverted" in e.lower() for e in rep["errors"]))

    def test_overlapping_cues_fail_audit(self):
        overlap_srt = """1
00:00:00,000 --> 00:00:10,000
First cue.

2
00:00:09,500 --> 00:00:15,000
Overlapping second cue.
"""
        _, errors = auditor.parse_and_validate_srt(overlap_srt)
        self.assertTrue(any("overlaps" in e.lower() for e in errors))


if __name__ == "__main__":
    unittest.main()

#!/usr/bin/env python3
"""Unit tests for tools/vj_siyuan_kb_exporter.py."""
from __future__ import annotations

import json
import sys
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
TOOLS_DIR = REPO_ROOT / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import vj_siyuan_kb_exporter as exporter  # noqa: E402


class TestSiYuanKbExporter(unittest.TestCase):
    def test_deterministic_export_from_repo_docs(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            out_a = Path(tmp) / "run_a"
            out_b = Path(tmp) / "run_b"

            rep_a = exporter.export_siyuan_archive(REPO_ROOT, out_a)
            rep_b = exporter.export_siyuan_archive(REPO_ROOT, out_b)

            self.assertTrue(rep_a["ok"])
            self.assertTrue(rep_b["ok"])
            self.assertEqual(rep_a["markdown_sha256"], rep_b["markdown_sha256"])
            self.assertEqual(
                Path(rep_a["json_path"]).read_bytes(),
                Path(rep_b["json_path"]).read_bytes(),
            )
            self.assertEqual(
                Path(rep_a["md_path"]).read_bytes(),
                Path(rep_b["md_path"]).read_bytes(),
            )

            doc = json.loads(Path(rep_a["json_path"]).read_text(encoding="utf-8"))
            self.assertEqual(doc["schema"], exporter.SCHEMA_VERSION)
            self.assertTrue(doc["offline_only"])
            self.assertFalse(doc["live_siyuan_http_touched"])
            self.assertGreaterEqual(doc["counts"]["kb_cards"], 1)
            self.assertGreaterEqual(doc["counts"]["backport_modules"], 1)
            self.assertGreaterEqual(doc["counts"]["decisions"], 1)

    def test_redacts_synthetic_local_drive_and_copyrighted_paths(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            fake_repo = Path(tmp) / "repo"
            (fake_repo / "docs").mkdir(parents=True, exist_ok=True)

            (fake_repo / "DECISIONS.md").write_text(
                "## DEC-004: Zero-Motion Launcher\nNo timers. Ref C:\\Users\\Dev\\game.iso\n",  # ngc-audit: allow-drive-path
                encoding="utf-8",
            )
            (fake_repo / "docs" / "SIYUAN_KB_DRAFT_GVFJ08.md").write_text(
                "---\ntitle: \"Synthetic Test\"\n---\n## 卡片 1：测试\n路径 D:\\Dumps\\main.dol\n",  # ngc-audit: allow-drive-path
                encoding="utf-8",
            )
            (fake_repo / "docs" / "TEMPLATE_BACKPORT_CHECKLIST.md").write_text(
                "| Domain | Source Files | Reusable Capability | Backport Requirements |\n"
                "| :--- | :--- | :--- | :--- |\n"
                "| **Audio** | `src/runtime/vj_audio_ax.hpp` | AX Mixer | Zero coupling |\n",
                encoding="utf-8",
            )

            out_dir = Path(tmp) / "out"
            rep = exporter.export_siyuan_archive(fake_repo, out_dir)
            self.assertTrue(rep["ok"])
            self.assertFalse(rep["has_drive_leak"])
            self.assertFalse(rep["has_copyright_path"])

            md_text = Path(rep["md_path"]).read_text(encoding="utf-8")
            self.assertNotIn("C:\\Users", md_text)  # ngc-audit: allow-drive-path
            self.assertNotIn("D:\\Dumps", md_text)  # ngc-audit: allow-drive-path
            self.assertIn("<REDACTED_LOCAL_PATH>", md_text)

    def test_cli_main_succeeds(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            rc = exporter.main(["--repo", str(REPO_ROOT), "--out-dir", tmp])
            self.assertEqual(rc, 0)
            self.assertTrue((Path(tmp) / "siyuan_kb_archive_gvfj08.md").is_file())
            self.assertTrue((Path(tmp) / "siyuan_kb_archive_gvfj08.json").is_file())


if __name__ == "__main__":
    unittest.main()

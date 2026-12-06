#!/usr/bin/env python3
"""Unit tests for tools/vj_ci_artifact_smoke.py."""
from __future__ import annotations

import json
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path

REPO_TOOLS_DIR = Path(__file__).resolve().parents[2] / "tools"
if str(REPO_TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(REPO_TOOLS_DIR))

import vj_ci_artifact_smoke as smoke


class TestCiArtifactSmoke(unittest.TestCase):
    def _build_zip(
        self,
        zip_path: Path,
        *,
        iso_path: str = "",
        extra_files: dict[str, bytes] | None = None,
        locale_zh_entries: dict[str, str] | None = None,
        locale_en_entries: dict[str, str] | None = None,
    ) -> None:
        prefix = "ViewtifulJoe_WinPort_v1.0.0_win64"
        zh = locale_zh_entries if locale_zh_entries is not None else {"k1": "你好", "k2": "开始"}
        en = locale_en_entries if locale_en_entries is not None else {"k1": "Hello", "k2": "Start"}
        with zipfile.ZipFile(zip_path, "w", compression=zipfile.ZIP_DEFLATED) as zf:
            zf.writestr(f"{prefix}/vj_port.exe", b"MZ_SYNTHETIC_EXE")
            zf.writestr(f"{prefix}/README.md", "# Release\n")
            zf.writestr(
                f"{prefix}/config/game_settings.template.json",
                json.dumps({"iso_path": iso_path, "backend": "vulkan"}),
            )
            zf.writestr(
                f"{prefix}/assets/locales/zh_CN.json",
                json.dumps({"locale": "zh-CN", "entries": zh}, ensure_ascii=False),
            )
            zf.writestr(
                f"{prefix}/assets/locales/en_US.json",
                json.dumps({"locale": "en-US", "entries": en}, ensure_ascii=False),
            )
            if extra_files:
                for rel, payload in extra_files.items():
                    zf.writestr(f"{prefix}/{rel}", payload)

    def test_clean_zip_and_sha256_pass(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            zp = Path(tmp) / "ViewtifulJoe_WinPort_v1.0.0_win64.zip"
            self._build_zip(zp)
            sums = Path(tmp) / "SHA256SUMS.txt"
            sums.write_text(f"{smoke.sha256_file(zp)}  {zp.name}\n", encoding="utf-8")

            rep = smoke.verify_artifact(zp, sums)
            self.assertTrue(rep["ok"], rep)
            self.assertEqual(rep["errors"], [])

    def test_rejects_dirty_dol_asset(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            zp = Path(tmp) / "dirty.zip"
            self._build_zip(zp, extra_files={"leaked/main.dol": b"BAD"})
            rep = smoke.verify_artifact(zp)
            self.assertFalse(rep["ok"])
            self.assertTrue(any("forbidden_asset_in_zip" in e for e in rep["errors"]))

    def test_rejects_corrupted_sha256(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            zp = Path(tmp) / "release.zip"
            self._build_zip(zp)
            sums = Path(tmp) / "SHA256SUMS.txt"
            sums.write_text(("0" * 64) + f"  {zp.name}\n", encoding="utf-8")
            rep = smoke.verify_artifact(zp, sums)
            self.assertFalse(rep["ok"])
            self.assertTrue(any("sha256_mismatch" in e for e in rep["errors"]))

    def test_rejects_non_empty_iso_path(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            zp = Path(tmp) / "bad_cfg.zip"
            self._build_zip(zp, iso_path="C:\\Games\\disc.img")  # ngc-audit: allow-drive-path
            rep = smoke.verify_artifact(zp)
            self.assertFalse(rep["ok"])
            self.assertTrue(any("template_iso_path_not_empty" in e for e in rep["errors"]))


if __name__ == "__main__":
    unittest.main()

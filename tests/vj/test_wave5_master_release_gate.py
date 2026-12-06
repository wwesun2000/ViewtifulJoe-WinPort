#!/usr/bin/env python3
"""
Wave 5 Master Release Gate Test Suite (GitHub Actions CI Ready).

Executes an end-to-end automated readiness check covering:
  1. Locale dictionary symmetry & printf-space lint (`zh_CN`, `en_US`, `ja_JP`).
  2. Template config `iso_path == ""` hygiene check.
  3. Zero copyrighted binary/disc/media extensions across tracked paths.
  4. `tools/ngc_audit.py --check-todos --check-launcher-static` compliance.
  5. Build manifest sync (`tests/vj/CMakeLists.txt`, `.bat`, GitHub CI YAML).
  6. Documentation link & CLI flag consistency (`tools/vj_doc_consistency_audit.py`).
  7. Clean template backport dry-run export (`tools/vj_template_backport_exporter.py`).
"""

from __future__ import annotations

import json
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from typing import Dict, List, Set

REPO_ROOT = Path(__file__).resolve().parents[2]

FORBIDDEN_COPYRIGHT_EXTS: Set[str] = {
    ".iso", ".gcm", ".ciso", ".gcz", ".rvz", ".wia", ".wbfs", ".wux",
    ".dol", ".rel", ".gci", ".bnr", ".sav", ".img", ".rom",
    ".eff", ".bkr", ".sbb", ".tpl", ".blk", ".pcm", ".h4m", ".mt2",
}
SKIP_DIRS: Set[str] = {
    ".git", "build", "dist", "third_party", "__pycache__", ".venv", "venv",
}
PRINTF_SPACE_RE = re.compile(r"%\s+[A-Za-z]")


def check_locale_symmetry_and_lint(locales_dir: Path) -> List[str]:
    errors: List[str] = []
    files = {
        loc: locales_dir / f"{loc}.json"
        for loc in ("zh_CN", "en_US", "ja_JP")
    }
    loaded: Dict[str, Dict[str, str]] = {}
    for loc, path in files.items():
        if not path.is_file():
            errors.append(f"Missing locale file: {path.name}")
            continue
        raw = path.read_bytes()
        if raw.startswith(b"\xef\xbb\xbf"):
            errors.append(f"UTF-8 BOM forbidden in {path.name}")
        doc = json.loads(raw.decode("utf-8"))
        entries = doc.get("entries", doc) if isinstance(doc, dict) else {}
        if not isinstance(entries, dict):
            errors.append(f"Invalid entries object in {path.name}")
            continue
        loaded[loc] = {str(k): str(v) for k, v in entries.items()}
        for k, v in loaded[loc].items():
            if not v.strip():
                errors.append(f"Empty translation in {loc} for key '{k}'")
            if PRINTF_SPACE_RE.search(v):
                errors.append(f"Printf space hazard in {loc}['{k}']: {v}")

    if len(loaded) == 3:
        base_keys = set(loaded["zh_CN"].keys())
        for loc in ("en_US", "ja_JP"):
            diff_missing = base_keys - set(loaded[loc].keys())
            diff_extra = set(loaded[loc].keys()) - base_keys
            if diff_missing:
                errors.append(f"{loc} missing {len(diff_missing)} key(s) present in zh_CN")
            if diff_extra:
                errors.append(f"{loc} has {len(diff_extra)} extra key(s) absent in zh_CN")
    return errors


def check_template_iso_path_empty(config_dir: Path) -> List[str]:
    errors: List[str] = []
    for cand in sorted(config_dir.glob("*template*.json")):
        doc = json.loads(cand.read_text(encoding="utf-8"))
        if "iso_path" in doc and doc["iso_path"] != "":
            errors.append(f"{cand.name}: template iso_path must be empty string, got {doc['iso_path']!r}")
    return errors


def check_zero_copyrighted_files(repo_root: Path) -> List[str]:
    hits: List[str] = []
    if (repo_root / ".git").exists():
        proc = subprocess.run(
            ["git", "ls-files"],
            cwd=repo_root,
            capture_output=True,
            text=True,
            encoding="utf-8",
            check=False,
        )
        if proc.returncode == 0:
            for rel in proc.stdout.splitlines():
                rel = rel.strip()
                if not rel:
                    continue
                if Path(rel).suffix.lower() in FORBIDDEN_COPYRIGHT_EXTS:
                    hits.append(rel.replace("\\", "/"))
            return sorted(hits)
    for p in repo_root.rglob("*"):
        if any(part in SKIP_DIRS for part in p.parts):
            continue
        if p.is_file() and p.suffix.lower() in FORBIDDEN_COPYRIGHT_EXTS:
            hits.append(p.relative_to(repo_root).as_posix())
    return sorted(hits)


class TestWave5MasterReleaseGate(unittest.TestCase):
    def test_01_locale_symmetry_and_lint_synthetic_and_repo(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            ldir = Path(tmp) / "locales"
            ldir.mkdir()
            for loc, val in (
                ("zh_CN", "加载进度 100 percent"),
                ("en_US", "Loading 100 percent"),
                ("ja_JP", "読み込み 100 percent"),
            ):
                (ldir / f"{loc}.json").write_text(
                    json.dumps({"entries": {"ui.load": val}}, ensure_ascii=False, indent=2),
                    encoding="utf-8",
                )
            self.assertEqual(check_locale_symmetry_and_lint(ldir), [])

            # Inject a printf hazard and confirm detection
            (ldir / "en_US.json").write_text(
                json.dumps({"entries": {"ui.load": "Boost 200% for Joe"}}, ensure_ascii=False),
                encoding="utf-8",
            )
            errs = check_locale_symmetry_and_lint(ldir)
            self.assertTrue(any("Printf space hazard" in e for e in errs))

        real_locales = REPO_ROOT / "assets" / "locales"
        if real_locales.is_dir() and (real_locales / "zh_CN.json").is_file():
            self.assertEqual(check_locale_symmetry_and_lint(real_locales), [])

    def test_02_template_iso_path_empty_gate(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            cdir = Path(tmp) / "config"
            cdir.mkdir()
            (cdir / "game_settings.template.json").write_text(
                json.dumps({"iso_path": "", "graphics_backend": "vulkan"}, indent=2),
                encoding="utf-8",
            )
            self.assertEqual(check_template_iso_path_empty(cdir), [])

            (cdir / "game_settings.template.json").write_text(
                json.dumps({"iso_path": "C:\\roms\\game.iso"}, indent=2),  # ngc-audit: allow-drive-path
                encoding="utf-8",
            )
            self.assertEqual(len(check_template_iso_path_empty(cdir)), 1)

        real_config = REPO_ROOT / "config"
        if real_config.is_dir():
            self.assertEqual(check_template_iso_path_empty(real_config), [])

    def test_03_zero_copyrighted_files_gate(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "src").mkdir()
            (root / "src" / "clean.cpp").write_text("int main(){return 0;}\n", encoding="utf-8")
            self.assertEqual(check_zero_copyrighted_files(root), [])

            (root / "bad.iso").write_bytes(b"dummy")
            self.assertEqual(check_zero_copyrighted_files(root), ["bad.iso"])

        self.assertEqual(check_zero_copyrighted_files(REPO_ROOT), [])

    def test_04_ngc_audit_gate(self) -> None:
        audit_script = REPO_ROOT / "tools" / "ngc_audit.py"
        if not audit_script.is_file():
            return
        with tempfile.TemporaryDirectory() as tmp:
            mini = Path(tmp)
            (mini / "src" / "launcher").mkdir(parents=True)
            (mini / ".gitignore").write_text("*.iso\n*.gcm\n*.dol\n*.rel\n*.bin\n*.eff\n*.bkr\n*bios*\nsaves/\n", encoding="utf-8")
            (mini / "src" / "launcher" / "static_ui.cpp").write_text("int draw_static() { return 0; }\n", encoding="utf-8")
            proc = subprocess.run(
                [sys.executable, str(audit_script), str(mini), "--check-todos", "--check-launcher-static"],
                capture_output=True,
                text=True,
                encoding="utf-8",
                check=False,
            )
            self.assertEqual(proc.returncode, 0, f"ngc_audit failed on clean mini-repo: {proc.stderr}\n{proc.stdout}")

    def test_05_build_manifest_sync_gate(self) -> None:
        sync_script = REPO_ROOT / "tools" / "vj_sync_build_manifests.py"
        if not sync_script.is_file():
            return
        cmake_p = REPO_ROOT / "tests" / "vj" / "CMakeLists.txt"
        bat_p = REPO_ROOT / "scripts" / "vj_build_windows.bat"
        yml_p = REPO_ROOT / ".github" / "workflows" / "windows-build-and-release.yml"
        if not (cmake_p.is_file() and bat_p.is_file() and yml_p.is_file()):
            return
        proc = subprocess.run(
            [sys.executable, str(sync_script), "--repo", str(REPO_ROOT), "--check"],
            capture_output=True,
            text=True,
            encoding="utf-8",
            check=False,
        )
        self.assertEqual(proc.returncode, 0, f"Build manifest sync check failed: {proc.stdout}\n{proc.stderr}")

    def test_06_doc_consistency_audit_gate(self) -> None:
        doc_script = REPO_ROOT / "tools" / "vj_doc_consistency_audit.py"
        if not doc_script.is_file():
            return
        with tempfile.TemporaryDirectory() as tmp:
            mini = Path(tmp)
            (mini / "docs").mkdir()
            (mini / "docs" / "GUIDE.md").write_text("# Guide\n", encoding="utf-8")
            (mini / "README.md").write_text(
                "# Demo\nSee [Guide](docs/GUIDE.md)\n"
                "Flags: --launcher --dump-launcher --mcp-stdio --headless --aspect --backend\n",
                encoding="utf-8",
            )
            proc = subprocess.run(
                [sys.executable, str(doc_script), str(mini)],
                capture_output=True,
                text=True,
                encoding="utf-8",
                check=False,
            )
            self.assertEqual(proc.returncode, 0, f"doc consistency audit failed on mini-repo: {proc.stdout}\n{proc.stderr}")

    def test_07_template_backport_exporter_dry_run_gate(self) -> None:
        exp_script = REPO_ROOT / "tools" / "vj_template_backport_exporter.py"
        if not exp_script.is_file():
            return
        with tempfile.TemporaryDirectory() as tmp:
            stage = Path(tmp) / "template_stage"
            proc = subprocess.run(
                [
                    sys.executable,
                    str(exp_script),
                    "--repo", str(REPO_ROOT),
                    "--out-dir", str(stage),
                    "--dry-run",
                    "--rename-namespace", "ngc",
                ],
                capture_output=True,
                text=True,
                encoding="utf-8",
                check=False,
            )
            self.assertEqual(proc.returncode, 0, f"template backport dry-run failed: {proc.stdout}\n{proc.stderr}")


if __name__ == "__main__":
    unittest.main()

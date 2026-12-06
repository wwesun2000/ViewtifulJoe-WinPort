#!/usr/bin/env python3
"""Wave 5 E2E stress suite for all trilingual locale dictionaries, patches, and l10n JSON assets."""

from __future__ import annotations

import json
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from typing import Any

REPO_ROOT = Path(__file__).resolve().parents[2]
TOOLS_DIR = REPO_ROOT / "tools"
LOCALES_DIR = REPO_ROOT / "assets" / "locales"
PATCHES_DIR = LOCALES_DIR / "patches"
L10N_DIR = REPO_ROOT / "assets" / "l10n"

if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

# Detects accidental printf format bugs like "200% for" or "50% of" (% followed by whitespace + ASCII letter)
PRINTF_SPACE_ALPHA_RE = re.compile(r"(?<!%)%\s+[A-Za-z]")
BRACKET_TAG_RE = re.compile(r"\[([^\]]+)\]")
ANGLE_TAG_RE = re.compile(r"<([/]?[0-9A-Za-z]{1,4})>")
PAGE_SEP_RE = re.compile(r"<04>|\[PAGE\]", re.IGNORECASE)

BASE_LOCALE_NAMES = ("zh_CN.json", "en_US.json", "ja_JP.json")
MIN_BASE_KEYS = 3000
MAX_PAGE_COLS = 160


def display_cols(text: str) -> int:
    stripped = ANGLE_TAG_RE.sub("", BRACKET_TAG_RE.sub("", text))
    return sum(2 if ord(ch) > 0x7F else 1 for ch in stripped if ch not in ("\r", "\n"))


def load_json_strict(path: Path) -> tuple[dict[str, Any], list[str]]:
    errors: list[str] = []
    raw = path.read_bytes()
    if raw.startswith(b"\xef\xbb\xbf"):
        errors.append(f"{path.name}: UTF-8 BOM detected")
        raw = raw[3:]

    def _no_dup_hook(pairs: list[tuple[str, Any]]) -> dict[str, Any]:
        out: dict[str, Any] = {}
        for k, v in pairs:
            if k in out:
                errors.append(f"{path.name}: duplicate JSON key '{k}'")
            out[k] = v
        return out

    data = json.loads(raw.decode("utf-8"), object_pairs_hook=_no_dup_hook)
    if not isinstance(data, dict):
        errors.append(f"{path.name}: root JSON must be an object")
        return {}, errors
    return data, errors


def check_text_safety(fname: str, key: str, text: str, max_cols: int = MAX_PAGE_COLS) -> list[str]:
    issues: list[str] = []
    if not isinstance(text, str) or not text.strip():
        return [f"{fname}: '{key}' has empty text"]
    m = PRINTF_SPACE_ALPHA_RE.search(text)
    if m:
        issues.append(f"{fname}: '{key}' contains printf-unsafe sequence '{m.group(0)}'")
    for idx, page in enumerate(PAGE_SEP_RE.split(text)):
        cols = display_cols(page)
        if cols > max_cols:
            issues.append(f"{fname}: '{key}' page #{idx} has {cols} cols > {max_cols}")
    return issues


class TestWave5AllLocalesScaleE2E(unittest.TestCase):
    def test_base_locales_scale_bom_printf_and_page_budget(self) -> None:
        self.assertTrue(LOCALES_DIR.is_dir(), f"Missing locales dir: {LOCALES_DIR}")
        zh_path = LOCALES_DIR / "zh_CN.json"
        self.assertTrue(zh_path.is_file(), "assets/locales/zh_CN.json must exist")

        present_bases = [LOCALES_DIR / name for name in BASE_LOCALE_NAMES if (LOCALES_DIR / name).is_file()]
        self.assertGreaterEqual(len(present_bases), 1)

        all_errors: list[str] = []
        for path in present_bases:
            doc, errs = load_json_strict(path)
            all_errors.extend(errs)
            entries = doc.get("entries")
            self.assertIsInstance(entries, dict, f"{path.name}: missing 'entries' object")
            self.assertGreaterEqual(
                len(entries),
                MIN_BASE_KEYS,
                f"{path.name}: expected >= {MIN_BASE_KEYS} base keys, got {len(entries)}",
            )
            for key, item in entries.items():
                if not isinstance(item, dict):
                    all_errors.append(f"{path.name}: entry '{key}' is not an object")
                    continue
                all_errors.extend(check_text_safety(path.name, key, item.get("text", "")))

        self.assertEqual(all_errors, [], f"Base locale violations (showing first 10): {all_errors[:10]}")

    def test_locale_patches_idempotent_and_safe(self) -> None:
        if not PATCHES_DIR.is_dir():
            return
        patch_files = sorted(PATCHES_DIR.glob("*.json"))
        if not patch_files:
            return

        zh_doc, zh_errs = load_json_strict(LOCALES_DIR / "zh_CN.json")
        self.assertEqual(zh_errs, [])
        base_entries: dict[str, Any] = zh_doc.get("entries", {})

        patch_errors: list[str] = []
        for pfile in patch_files:
            doc, errs = load_json_strict(pfile)
            patch_errors.extend(errs)
            entries = doc.get("entries", {})
            if not isinstance(entries, dict):
                patch_errors.append(f"{pfile.name}: 'entries' must be an object")
                continue
            for key, val in entries.items():
                if not isinstance(val, dict):
                    patch_errors.append(f"{pfile.name}: entry '{key}' must be an object")
                    continue
                for lang in ("zh_CN", "en_US", "ja_JP"):
                    if lang in val:
                        patch_errors.extend(check_text_safety(pfile.name, f"{key}.{lang}", val[lang]))
                # Idempotent post-merge check
                if key in base_entries and "zh_CN" in val:
                    existing_txt = base_entries[key].get("text") if isinstance(base_entries[key], dict) else None
                    if existing_txt != val["zh_CN"]:
                        patch_errors.append(
                            f"{pfile.name}: post-merge mismatch for '{key}' ({existing_txt!r} != {val['zh_CN']!r})"
                        )

        self.assertEqual(patch_errors, [], f"Patch violations: {patch_errors[:10]}")

    def test_l10n_extra_json_assets_safe(self) -> None:
        if not L10N_DIR.is_dir():
            return
        json_files = sorted(L10N_DIR.glob("*.json"))
        errors: list[str] = []
        for jfile in json_files:
            doc, errs = load_json_strict(jfile)
            errors.extend(errs)
            for key, val in doc.items():
                if isinstance(val, str):
                    m = PRINTF_SPACE_ALPHA_RE.search(val)
                    if m:
                        errors.append(f"{jfile.name}: '{key}' contains printf-unsafe '{m.group(0)}'")
        self.assertEqual(errors, [], f"assets/l10n violations: {errors[:10]}")

    def test_validate_locales_cli_passes(self) -> None:
        script = TOOLS_DIR / "validate_locales.py"
        if not script.is_file():
            self.skipTest("tools/validate_locales.py not present")
        if not all((LOCALES_DIR / name).is_file() for name in BASE_LOCALE_NAMES):
            self.skipTest("Not all 3 base locale files present for full validate_locales run")

        proc = subprocess.run(
            [sys.executable, str(script), str(LOCALES_DIR), "--min-entries", str(MIN_BASE_KEYS)],
            cwd=REPO_ROOT,
            capture_output=True,
            text=True,
            encoding="utf-8",
            timeout=120,
            check=False,
        )
        self.assertEqual(proc.returncode, 0, f"validate_locales failed:\n{proc.stdout}\n{proc.stderr}")
        payload = json.loads(proc.stdout)
        self.assertTrue(payload.get("passed"), f"validate_locales reported failure: {payload.get('errors', [])[:5]}")
        self.assertEqual(payload.get("error_count"), 0)

    def test_glossary_lint_cli_passes(self) -> None:
        script = TOOLS_DIR / "vj_locale_glossary_lint.py"
        if not script.is_file():
            self.skipTest("tools/vj_locale_glossary_lint.py not present")

        with tempfile.TemporaryDirectory() as tmpdir:
            report_path = Path(tmpdir) / "glossary_report.json"
            cmd_base = [
                sys.executable,
                str(script),
                "--locales-dir",
                str(LOCALES_DIR),
                "--patches-dir",
                "_none",
                "--max-page-cols",
                str(MAX_PAGE_COLS),
                "--json-report",
                str(report_path),
            ]
            proc = subprocess.run(
                cmd_base,
                cwd=REPO_ROOT,
                capture_output=True,
                text=True,
                encoding="utf-8",
                timeout=120,
                check=False,
            )
            self.assertEqual(proc.returncode, 0, f"vj_locale_glossary_lint failed:\n{proc.stdout}\n{proc.stderr}")
            if PATCHES_DIR.is_dir():
                proc_p = subprocess.run(
                    [
                        sys.executable,
                        str(script),
                        "--locales-dir",
                        "_none",
                        "--patches-dir",
                        str(PATCHES_DIR),
                        "--max-page-cols",
                        str(MAX_PAGE_COLS),
                    ],
                    cwd=REPO_ROOT,
                    capture_output=True,
                    text=True,
                    encoding="utf-8",
                    timeout=120,
                    check=False,
                )
                self.assertEqual(proc_p.returncode, 0, f"vj_locale_glossary_lint patches failed:\n{proc_p.stdout}\n{proc_p.stderr}")
            report = json.loads(report_path.read_text(encoding="utf-8"))
            self.assertEqual(report.get("error_count"), 0)
            self.assertGreaterEqual(report.get("entries_checked", 0), MIN_BASE_KEYS)

    def test_negative_detectors_catch_bom_printf_and_overflow(self) -> None:
        # Printf space+alpha bug detector
        bad_printf = check_text_safety("synthetic.json", "k_pct", "Boosts damage by 200% for 5 seconds.")
        self.assertTrue(any("printf-unsafe" in msg for msg in bad_printf))

        safe_pct = check_text_safety("synthetic.json", "k_pct", "Boosts damage by 200 percent for 5 seconds.")
        self.assertEqual(safe_pct, [])

        # Page 160-col overflow detector
        overlong = "汉" * 85  # 170 display cols > 160
        bad_cols = check_text_safety("synthetic.json", "k_long", overlong)
        self.assertTrue(any("170 cols > 160" in msg for msg in bad_cols))

        # Split across <04> stays within budget
        split_ok = ("汉" * 45) + "<04>" + ("汉" * 45)
        self.assertEqual(check_text_safety("synthetic.json", "k_split", split_ok), [])

        # BOM detector
        with tempfile.TemporaryDirectory() as tmpdir:
            bom_file = Path(tmpdir) / "bom.json"
            bom_file.write_bytes(b"\xef\xbb\xbf{\"entries\": {}}")
            _, errs = load_json_strict(bom_file)
            self.assertTrue(any("BOM" in e for e in errs))


if __name__ == "__main__":
    unittest.main()

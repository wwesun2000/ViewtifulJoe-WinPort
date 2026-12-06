#!/usr/bin/env python3
"""Wave 6 E2E stress suite for full-repository trilingual locale dictionaries, patches, and l10n JSON assets."""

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

# Detects accidental printf format hazards (% followed by whitespace + ASCII letter)
PRINTF_SPACE_ALPHA_RE = re.compile(r"(?<!%)%\s+[A-Za-z]")
BRACKET_TAG_RE = re.compile(r"\[([^\]]+)\]")
ANGLE_TAG_RE = re.compile(r"<([/]?[0-9A-Za-z]{1,4})>")
PAGE_SEP_RE = re.compile(r"<04>|\[PAGE\]", re.IGNORECASE)

EXCLUDED_LOCALE_FILES = {"locale_template.json"}
BASE_LOCALE_NAMES = ("zh_CN.json", "en_US.json", "ja_JP.json")
MIN_BASE_KEYS = 3000
MAX_PAGE_COLS = 160

REQUIRED_STYLIZED_SKIP_KEYS = (
    "NEW GAME",
    "LOAD GAME",
    "OPTION",
    "OPTIONS",
    "VIEW MOVIE",
    "SWEET",
    "SWEET MODE",
    "KIDS",
    "ADULT",
    "V-RATED",
    "@-RATED",
    "ULTRA V-RATED",
    "HENSHIN-A-GO-GO, BABY!",
)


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


def scan_strings_recursive(fname: str, obj: Any, prefix: str = "") -> list[str]:
    issues: list[str] = []
    if isinstance(obj, dict):
        for k, v in obj.items():
            sub = f"{prefix}.{k}" if prefix else str(k)
            issues.extend(scan_strings_recursive(fname, v, sub))
    elif isinstance(obj, list):
        for i, v in enumerate(obj):
            issues.extend(scan_strings_recursive(fname, v, f"{prefix}[{i}]"))
    elif isinstance(obj, str):
        m = PRINTF_SPACE_ALPHA_RE.search(obj)
        if m:
            issues.append(f"{fname}: '{prefix}' contains printf-unsafe sequence '{m.group(0)}'")
    return issues


class TestWave6HeavyL10nScaleE2E(unittest.TestCase):
    def test_all_locale_jsons_bom_symmetry_printf_page_budget_and_stylized_skip(self) -> None:
        self.assertTrue(LOCALES_DIR.is_dir(), f"Missing locales dir: {LOCALES_DIR}")
        locale_files = sorted(
            p for p in LOCALES_DIR.glob("*.json")
            if p.name not in EXCLUDED_LOCALE_FILES and not p.name.endswith("_patch.json")
        )
        self.assertGreaterEqual(len(locale_files), 1, "At least zh_CN.json must exist in assets/locales/")

        all_errors: list[str] = []
        key_sets: dict[str, set[str]] = {}

        for path in locale_files:
            doc, errs = load_json_strict(path)
            all_errors.extend(errs)
            entries = doc.get("entries")
            self.assertIsInstance(entries, dict, f"{path.name}: missing 'entries' object")
            self.assertGreaterEqual(
                len(entries),
                MIN_BASE_KEYS,
                f"{path.name}: expected >= {MIN_BASE_KEYS} entries, got {len(entries)}",
            )
            key_sets[path.name] = set(entries.keys())

            # DEC-022 StylizedArtSkip scope enforcement
            for art_key in REQUIRED_STYLIZED_SKIP_KEYS:
                if art_key not in entries:
                    all_errors.append(f"{path.name}: missing required StylizedArtSkip key '{art_key}'")
                else:
                    scope_val = entries[art_key].get("scope") if isinstance(entries[art_key], dict) else None
                    if scope_val != "StylizedArtSkip":
                        all_errors.append(
                            f"{path.name}: '{art_key}' must have scope 'StylizedArtSkip', got '{scope_val}'"
                        )

            for key, item in entries.items():
                if not isinstance(item, dict):
                    all_errors.append(f"{path.name}: entry '{key}' is not an object")
                    continue
                all_errors.extend(check_text_safety(path.name, key, item.get("text", "")))

        # Exact key symmetry across all present non-template base locale dictionaries
        if len(key_sets) > 1:
            ref_name = next(iter(key_sets))
            ref_keys = key_sets[ref_name]
            for other_name, other_keys in key_sets.items():
                if other_keys != ref_keys:
                    only_ref = sorted(ref_keys - other_keys)[:5]
                    only_other = sorted(other_keys - ref_keys)[:5]
                    all_errors.append(
                        f"Key asymmetry between {ref_name} ({len(ref_keys)}) and {other_name} ({len(other_keys)}): "
                        f"missing={only_ref}, extra={only_other}"
                    )

        self.assertEqual(all_errors, [], f"Locale violations (first 10): {all_errors[:10]}")

    def test_patches_idempotent_post_merge_and_safety(self) -> None:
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
                # Mandatory idempotent post-merge check
                if key in base_entries and "zh_CN" in val:
                    existing_txt = base_entries[key].get("text") if isinstance(base_entries[key], dict) else None
                    if existing_txt != val["zh_CN"]:
                        patch_errors.append(
                            f"{pfile.name}: post-merge mismatch for '{key}' ({existing_txt!r} != {val['zh_CN']!r})"
                        )

        self.assertEqual(patch_errors, [], f"Patch violations (first 10): {patch_errors[:10]}")

    def test_assets_l10n_json_files_safe(self) -> None:
        if not L10N_DIR.is_dir():
            return
        errors: list[str] = []
        for jfile in sorted(L10N_DIR.glob("*.json")):
            doc, errs = load_json_strict(jfile)
            errors.extend(errs)
            errors.extend(scan_strings_recursive(jfile.name, doc))
        self.assertEqual(errors, [], f"assets/l10n violations (first 10): {errors[:10]}")

    def test_validate_locales_cli_when_all_three_present(self) -> None:
        script = TOOLS_DIR / "validate_locales.py"
        if not script.is_file():
            self.skipTest("tools/validate_locales.py not present")
        if not all((LOCALES_DIR / name).is_file() for name in BASE_LOCALE_NAMES):
            self.skipTest("Not all 3 base locale files present in workspace")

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
        self.assertTrue(payload.get("passed"), f"validate_locales failed: {payload.get('errors', [])[:5]}")
        self.assertEqual(payload.get("error_count"), 0)

    def test_glossary_lint_cli_patches_dir_none_passes(self) -> None:
        script = TOOLS_DIR / "vj_locale_glossary_lint.py"
        if not script.is_file():
            self.skipTest("tools/vj_locale_glossary_lint.py not present")

        with tempfile.TemporaryDirectory() as tmpdir:
            report_path = Path(tmpdir) / "wave6_glossary_report.json"
            proc = subprocess.run(
                [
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
                ],
                cwd=REPO_ROOT,
                capture_output=True,
                text=True,
                encoding="utf-8",
                timeout=120,
                check=False,
            )
            self.assertEqual(
                proc.returncode,
                0,
                f"vj_locale_glossary_lint --patches-dir _none failed:\n{proc.stdout}\n{proc.stderr}",
            )
            report = json.loads(report_path.read_text(encoding="utf-8"))
            self.assertEqual(report.get("error_count"), 0)
            self.assertGreaterEqual(report.get("entries_checked", 0), MIN_BASE_KEYS)

    def test_negative_detectors_bom_printf_overflow_and_symmetry(self) -> None:
        bad_str = "Boosts VFX power by 200%" + " for 5 seconds."
        self.assertTrue(
            any("printf-unsafe" in msg for msg in check_text_safety("neg.json", "k1", bad_str))
        )
        safe_str = "Boosts VFX power by 200 percent for 5 seconds."
        self.assertEqual(check_text_safety("neg.json", "k1", safe_str), [])

        overlong = "汉" * 85  # 170 display cols > 160
        self.assertTrue(
            any("170 cols > 160" in msg for msg in check_text_safety("neg.json", "k2", overlong))
        )
        split_ok = ("汉" * 45) + "<04>" + ("汉" * 45)
        self.assertEqual(check_text_safety("neg.json", "k3", split_ok), [])

        with tempfile.TemporaryDirectory() as tmpdir:
            bom_path = Path(tmpdir) / "bom_locale.json"
            bom_path.write_bytes(b"\xef\xbb\xbf{\"entries\": {}}")
            _, errs = load_json_strict(bom_path)
            self.assertTrue(any("BOM" in e for e in errs))


if __name__ == "__main__":
    unittest.main()

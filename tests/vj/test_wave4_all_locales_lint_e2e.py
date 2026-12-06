import importlib.util
import json
import pathlib
import re
import sys
import unittest
from typing import Any, Dict, List, Set

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
LOCALES_DIR = REPO_ROOT / "assets" / "locales"
PATCHES_DIR = LOCALES_DIR / "patches"
GLOSSARY_LINT_PATH = REPO_ROOT / "tools" / "vj_locale_glossary_lint.py"

BASE_LOCALE_NAMES = ("zh_CN", "en_US", "ja_JP")
VALID_PALETTES = {
    "DialogueWhite",
    "HeroRed",
    "VfxGold",
    "AlertYellow",
    "SystemCyan",
    "OutlineBlack",
    "ShadowDark",
}
VALID_SCOPES = {
    "StoryDialogue",
    "FunctionalMenu",
    "SystemPrompt",
    "StylizedArtSkip",
}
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
    "ULTRA V-RATED",
)

RAW_C0_RE = re.compile(r"[\x00-\x08\x0b\x0c\x0e-\x1f]")
ACCIDENTAL_PRINTF_RE = re.compile(r"%\s+[diuoxXfFeEgGsc]")
LEAKED_CTRL_RE = re.compile(r"<(?!04>)[0-9A-Fa-f]{2}>")


def _display_cols(text: str) -> int:
    return sum(2 if ord(ch) > 0x7F else 1 for ch in text)


def _load_glossary_linter():
    if not GLOSSARY_LINT_PATH.is_file():
        return None
    spec = importlib.util.spec_from_file_location("vj_locale_glossary_lint", GLOSSARY_LINT_PATH)
    if spec is None or spec.loader is None:
        return None
    mod = importlib.util.module_from_spec(spec)
    sys.modules["vj_locale_glossary_lint"] = mod
    spec.loader.exec_module(mod)
    return mod


def _discover_all_locale_jsons() -> List[pathlib.Path]:
    found: List[pathlib.Path] = []
    if LOCALES_DIR.is_dir():
        found.extend(
            sorted(
                p for p in LOCALES_DIR.glob("*.json")
                if p.is_file() and p.name != "locale_template.json"
            )
        )
    if PATCHES_DIR.is_dir():
        found.extend(sorted(p for p in PATCHES_DIR.glob("*.json") if p.is_file()))
    return found


def _is_base_locale_file(path: pathlib.Path) -> bool:
    return path.parent == LOCALES_DIR and path.stem in BASE_LOCALE_NAMES


class TestWave4AllLocalesLintE2E(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.all_jsons = _discover_all_locale_jsons()
        cls.glossary_mod = _load_glossary_linter()

    def test_discovered_jsons_are_utf8_no_bom_and_valid(self):
        self.assertGreater(len(self.all_jsons), 0, "Expected at least one locale/patch JSON file")
        for path in self.all_jsons:
            raw = path.read_bytes()
            self.assertFalse(
                raw.startswith(b"\xef\xbb\xbf"),
                f"UTF-8 BOM is forbidden in {path.relative_to(REPO_ROOT).as_posix()}",
            )
            doc = json.loads(raw.decode("utf-8"))
            self.assertIsInstance(doc, dict)
            self.assertIsInstance(doc.get("entries"), dict)

    def test_base_locales_symmetry_and_stylized_art_skip(self):
        base_paths = {loc: LOCALES_DIR / f"{loc}.json" for loc in BASE_LOCALE_NAMES}
        if not all(p.is_file() for p in base_paths.values()):
            self.skipTest("Base zh_CN/en_US/ja_JP.json not all present in minimal workspace")

        docs: Dict[str, Dict[str, Any]] = {
            loc: json.loads(p.read_text(encoding="utf-8")) for loc, p in base_paths.items()
        }
        key_sets = {loc: set(docs[loc]["entries"].keys()) for loc in BASE_LOCALE_NAMES}
        self.assertEqual(key_sets["zh_CN"], key_sets["en_US"], "zh_CN vs en_US key mismatch")
        self.assertEqual(key_sets["zh_CN"], key_sets["ja_JP"], "zh_CN vs ja_JP key mismatch")

        for art_key in REQUIRED_STYLIZED_SKIP_KEYS:
            if art_key in docs["zh_CN"]["entries"]:
                for loc in BASE_LOCALE_NAMES:
                    rec = docs[loc]["entries"][art_key]
                    if isinstance(rec, dict):
                        self.assertEqual(
                            rec.get("scope"),
                            "StylizedArtSkip",
                            f"{loc}.json '{art_key}' must keep scope=StylizedArtSkip",
                        )

    def test_all_patches_symmetry_page_budget_printf_and_idempotent_merge(self):
        patch_files = [p for p in self.all_jsons if not _is_base_locale_file(p)]
        if not patch_files:
            self.skipTest("No locale patch JSON files present")

        base_zh_path = LOCALES_DIR / "zh_CN.json"
        base_zh_entries: Dict[str, Any] = {}
        if base_zh_path.is_file():
            base_zh_entries = json.loads(base_zh_path.read_text(encoding="utf-8")).get("entries", {})

        seen_patch_keys: Dict[str, str] = {}
        for p in patch_files:
            rel = p.relative_to(REPO_ROOT).as_posix()
            doc = json.loads(p.read_text(encoding="utf-8"))
            entries = doc.get("entries", {})
            self.assertGreater(len(entries), 0, f"{rel} has empty entries")

            for key, val in entries.items():
                self.assertIsInstance(val, dict, f"{rel}:{key} must be an object")
                self.assertNotIn(
                    key,
                    seen_patch_keys,
                    f"Duplicate patch key '{key}' in {rel} and {seen_patch_keys.get(key)}",
                )
                seen_patch_keys[key] = rel

                self.assertIn(val.get("palette"), VALID_PALETTES, f"{rel}:{key} invalid palette")
                self.assertIn(val.get("scope"), VALID_SCOPES, f"{rel}:{key} invalid scope")

                for loc in BASE_LOCALE_NAMES:
                    txt = val.get(loc)
                    self.assertIsInstance(txt, str, f"{rel}:{key} missing {loc}")
                    self.assertTrue(txt.strip(), f"{rel}:{key} empty {loc}")
                    self.assertIsNone(RAW_C0_RE.search(txt), f"{rel}:{key} ({loc}) has raw C0 byte")
                    self.assertIsNone(LEAKED_CTRL_RE.search(txt), f"{rel}:{key} ({loc}) leaked hex code")
                    self.assertIsNone(
                        ACCIDENTAL_PRINTF_RE.search(txt),
                        f"{rel}:{key} ({loc}) contains accidental printf sequence ('% <letter>'): {txt!r}",
                    )
                    for idx, page in enumerate(txt.split("<04>")):
                        cols = _display_cols(page)
                        self.assertLessEqual(
                            cols,
                            160,
                            f"{rel}:{key} ({loc}) page {idx} exceeds 160 cols ({cols})",
                        )

                # Idempotent post-merge compatibility check against base zh_CN.json
                if key in base_zh_entries:
                    existing = base_zh_entries[key]
                    existing_txt = existing.get("text") if isinstance(existing, dict) else existing
                    self.assertEqual(
                        existing_txt,
                        val["zh_CN"],
                        f"Idempotent post-merge mismatch for key '{key}' in {rel}",
                    )

    def test_glossary_linter_zero_errors_across_all_files(self):
        if self.glossary_mod is None:
            self.skipTest("tools/vj_locale_glossary_lint.py not present")

        all_errors: List[str] = []
        seen_patch_keys: Dict[str, str] = {}
        for p in self.all_jsons:
            _, issues = self.glossary_mod.lint_locale_file(
                str(p),
                seen_patch_keys=seen_patch_keys,
                max_page_cols=160,
            )
            for iss in issues:
                if iss.severity == "ERROR":
                    all_errors.append(f"{iss.file_path}:{iss.key} [{iss.lang}] {iss.code}: {iss.message}")

        self.assertEqual(all_errors, [], "Glossary lint errors:\n" + "\n".join(all_errors[:25]))


if __name__ == "__main__":
    unittest.main()

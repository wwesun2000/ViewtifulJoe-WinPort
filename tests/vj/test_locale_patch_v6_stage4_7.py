import json
import pathlib
import re
import unittest

VALID_PALETTES = {"DialogueWhite", "HeroRed", "VfxGold", "AlertYellow", "SystemCyan", "OutlineBlack", "ShadowDark"}
VALID_SCOPES = {"StoryDialogue", "FunctionalMenu", "SystemPrompt"}
WHITELIST = ("VIEWTIFUL!", "AWESOME!", "COOL!", "AMAZING!", "GOOD!", "K.O.!", "4:3", "16:9", "21:9", "<04>")


def display_cols(text: str) -> int:
    cols = 0
    for ch in text:
        cp = ord(ch)
        cols += 2 if ((0x3000 <= cp <= 0x9FFF) or (0xF900 <= cp <= 0xFAFF) or (0xFF00 <= cp <= 0xFFEF)) else 1
    return cols


class TestLocalePatchV6Stage47(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.repo_root = pathlib.Path(__file__).resolve().parents[2]
        cls.patch_path = cls.repo_root / "assets/locales/patches/vj_patch_v6_stage4_7_finale_modes.json"
        raw = cls.patch_path.read_bytes()
        assert not raw.startswith(b"\xef\xbb\xbf"), "UTF-8 BOM is forbidden"
        cls.data = json.loads(raw.decode("utf-8"))

    def test_schema_and_entry_count(self):
        self.assertEqual(self.data.get("schema_version"), "1.1.0")
        self.assertEqual(self.data.get("patch_id"), "vj_patch_v6_stage4_7_finale_modes")
        entries = self.data.get("entries")
        self.assertIsInstance(entries, dict)
        self.assertEqual(len(entries), 80)
        for key in entries:
            self.assertTrue(key.startswith("VJV6_S47_"), f"Unexpected key prefix: {key}")

    def test_glossary_and_formatting_invariants(self):
        for key, entry in self.data["entries"].items():
            self.assertIn(entry.get("palette"), VALID_PALETTES, key)
            self.assertIn(entry.get("scope"), VALID_SCOPES, key)
            self.assertEqual(entry.get("page_tag"), "04", key)
            for lang in ("zh_CN", "en_US", "ja_JP"):
                txt = entry.get(lang, "")
                self.assertTrue(isinstance(txt, str) and len(txt.strip()) > 0, f"{key}.{lang}")
                self.assertNotIn("蓝色队长", txt, f"{key}.{lang}")
                self.assertIsNone(re.search(r"%\s+[A-Za-z]", txt), f"{key}.{lang}")
                for page in txt.split("<04>"):
                    self.assertLessEqual(display_cols(page), 160, f"{key}.{lang} page > 160 cols")
                cleaned = txt
                for wl in WHITELIST:
                    cleaned = cleaned.replace(wl, " ")
                self.assertIsNone(
                    re.search(r"[\u3000-\u9fff][,\.!?:;\(\)\[\]\"']|[,\.!?:;\(\)\[\]\"'][\u3000-\u9fff]", cleaned),
                    f"{key}.{lang} half-width punctuation adjacent to CJK: {txt}",
                )

    def test_idempotent_with_master_locales_if_present(self):
        # Idempotent both before and after scripts/merge_locale_patch.py:
        # if master locale files exist and already contain a patch key, verify value parity.
        locales_dir = self.repo_root / "assets" / "locales"
        for lang in ("zh_CN", "en_US", "ja_JP"):
            master_path = locales_dir / f"{lang}.json"
            if not master_path.exists():
                continue
            master = json.loads(master_path.read_text(encoding="utf-8"))
            master_entries = master.get("entries", master)
            for key, entry in self.data["entries"].items():
                if key in master_entries:
                    val = master_entries[key]
                    if isinstance(val, dict) and "text" in val:
                        self.assertEqual(val["text"], entry[lang], f"Mismatch for {key} in {lang}")
                    elif isinstance(val, str):
                        self.assertEqual(val, entry[lang], f"Mismatch for {key} in {lang}")


if __name__ == "__main__":
    unittest.main()

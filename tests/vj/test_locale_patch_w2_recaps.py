import json
import pathlib
import unicodedata
import unittest

PATCH_PATH = pathlib.Path(__file__).resolve().parents[2] / "assets/locales/patches/vj_patch_w2_stage_recaps_tips.json"


def display_cols(text: str) -> int:
    return sum(2 if unicodedata.east_asian_width(c) in ("W", "F") else 1 for c in text)


class TestWave2LocalePatch(unittest.TestCase):
    def setUp(self) -> None:
        raw = PATCH_PATH.read_bytes()
        self.assertFalse(raw.startswith(b"\xef\xbb\xbf"), "UTF-8 BOM is forbidden")
        self.data = json.loads(raw.decode("utf-8"))

    def test_schema_metadata_and_count(self) -> None:
        self.assertEqual(self.data["schema_version"], 1)
        self.assertEqual(self.data["patch_id"], "vj_w2_stage_recaps_hydrogen_v1")
        self.assertEqual(self.data["game_id"], "GVFJ08")
        entries = self.data["entries"]
        self.assertIsInstance(entries, dict)
        self.assertGreaterEqual(len(entries), 90)
        self.assertLessEqual(len(entries), 105)

    def test_glossary_and_page_col_limits(self) -> None:
        valid_palettes = {"DialogueWhite", "HeroRed", "VfxGold", "AlertYellow", "SystemCyan"}
        valid_scopes = {"StoryDialogue", "FunctionalMenu", "SystemPrompt"}
        for key, entry in self.data["entries"].items():
            self.assertIn(entry["palette"], valid_palettes, key)
            self.assertIn(entry["scope"], valid_scopes, key)
            self.assertEqual(entry["page_tag"], "04", key)
            for lang in ("zh_CN", "en_US", "ja_JP"):
                val = entry[lang]
                self.assertTrue(isinstance(val, str) and val.strip(), f"{key}.{lang}")
                self.assertNotIn("TODO", val)
                self.assertNotIn("FIXME", val)
                for seg in val.split("<04>"):
                    self.assertLessEqual(display_cols(seg), 160, f"{key}.{lang} exceeds 160 cols")
            zh = entry["zh_CN"]
            self.assertNotIn("蓝船长", zh, key)
            self.assertNotIn("蓝色队长", zh, key)

    def test_no_conflict_with_base_locale_if_present(self) -> None:
        base_zh = PATCH_PATH.parents[1] / "zh_CN.json"
        if base_zh.exists():
            base_data = json.loads(base_zh.read_text(encoding="utf-8"))
            base_entries = base_data.get("entries", base_data)
            for key, entry in self.data["entries"].items():
                if key in base_entries:
                    merged_val = base_entries[key]
                    if isinstance(merged_val, dict):
                        self.assertEqual(merged_val.get("text", merged_val.get("zh_CN")), entry["zh_CN"])
                    else:
                        self.assertEqual(merged_val, entry["zh_CN"])


if __name__ == "__main__":
    unittest.main()

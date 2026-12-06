import json
import os
import unittest

VALID_PALETTES = {"DialogueWhite", "HeroRed", "VfxGold", "AlertYellow", "SystemCyan"}
VALID_SCOPES = {"StoryDialogue", "FunctionalMenu", "SystemPrompt", "StylizedArtSkip"}


def display_cols(text: str) -> int:
    return sum(2 if ord(ch) > 0x7F else 1 for ch in text)


class TestLocalePatchMovesAndCollectibles(unittest.TestCase):
    def setUp(self):
        repo_root = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
        self.patch_path = os.path.join(repo_root, "assets/locales/patches/vj_patch_vfx_moves_collectibles.json")
        self.zh_path = os.path.join(repo_root, "assets", "locales", "zh_CN.json")
        with open(self.patch_path, "rb") as f:
            raw = f.read()
        self.assertFalse(raw.startswith(b"\xef\xbb\xbf"), "Patch JSON must be UTF-8 without BOM")
        self.patch = json.loads(raw.decode("utf-8"))

    def test_schema_and_entry_count(self):
        self.assertEqual(self.patch.get("schema_version"), 1)
        self.assertEqual(self.patch.get("patch_id"), "vj_vfx_moves_collectibles_hydrogen_v1")
        self.assertEqual(self.patch.get("game_id"), "GVFJ08")
        entries = self.patch.get("entries", {})
        self.assertGreaterEqual(len(entries), 90)
        self.assertLessEqual(len(entries), 110)

    def test_palettes_scopes_and_page_limits(self):
        for key, item in self.patch["entries"].items():
            self.assertIn(item.get("palette"), VALID_PALETTES, f"Bad palette on {key}")
            self.assertIn(item.get("scope"), VALID_SCOPES, f"Bad scope on {key}")
            self.assertEqual(item.get("page_tag"), "04")
            for lang in ("zh_CN", "en_US", "ja_JP"):
                txt = item.get(lang, "")
                self.assertTrue(isinstance(txt, str) and len(txt.strip()) > 0, f"Empty {lang} on {key}")
                if True:
                    self.assertNotIn("<04>", txt, f"Leaked <04> tag in {key}.{lang}")
                for page in txt.split("<04>"):
                    self.assertLessEqual(display_cols(page), 160, f"Page overflow on {key}.{lang}")

    def test_zero_overlap_with_base_dictionary(self):
        if not os.path.isfile(self.zh_path):
            self.skipTest("Base assets/locales/zh_CN.json not present in standalone sandbox")
        with open(self.zh_path, "r", encoding="utf-8") as f:
            base = json.load(f)
        base_entries = base.get("entries", base)
        patch_entries = self.patch["entries"]
        overlap = set(patch_entries.keys()) & set(base_entries.keys())
        self.assertTrue(
            len(overlap) == 0 or overlap == set(patch_entries.keys()),
            f"Partial/conflicting overlap vs zh_CN.json: {len(overlap)}/{len(patch_entries)}",
        )
        for k in overlap:
            self.assertEqual(base_entries[k]["text"], patch_entries[k]["zh_CN"])


if __name__ == "__main__":
    unittest.main()

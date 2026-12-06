import json
import os
import sys
import tempfile
import unittest

REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
TOOLS_DIR = os.path.join(REPO_ROOT, "tools")
if TOOLS_DIR not in sys.path:
    sys.path.insert(0, TOOLS_DIR)

import vj_locale_glossary_lint as linter  # noqa: E402


class TestLocaleGlossaryLint(unittest.TestCase):
    def test_clean_base_and_patch_pass(self):
        with tempfile.TemporaryDirectory() as tmp:
            loc_dir = os.path.join(tmp, "locales")
            patch_dir = os.path.join(loc_dir, "patches")
            os.makedirs(patch_dir)

            base_zh = {
                "SYS_OK": {"text": "蓝队长与希尔维娅已就绪！", "palette": "SystemCyan", "scope": "SystemPrompt"}
            }
            with open(os.path.join(loc_dir, "zh_CN.json"), "w", encoding="utf-8") as f:
                json.dump(base_zh, f, ensure_ascii=False)

            patch = {
                "schema_version": 1,
                "patch_id": "test_clean_v1",
                "game_id": "GVFJ08",
                "entries": {
                    "DLG_TEST_1": {
                        "palette": "HeroRed",
                        "scope": "StoryDialogue",
                        "page_tag": "04",
                        "zh_CN": "发动 VFX 慢动作 Slow 与 Mach Speed，变身出发，宝贝！",
                        "en_US": "Activate VFX Slow and Mach Speed with Captain Blue and Six Majin!",
                        "ja_JP": "VFXスローとマッハスピードを発動しろ！",
                    }
                },
            }
            with open(os.path.join(patch_dir, "p1.json"), "w", encoding="utf-8") as f:
                json.dump(patch, f, ensure_ascii=False)

            res = linter.lint_directories(loc_dir, patch_dir)
            self.assertEqual(res["files_scanned"], 2)
            self.assertEqual(res["entries_checked"], 2)
            self.assertEqual(res["error_count"], 0, f"Unexpected issues: {res['issues']}")

    def test_detects_glossary_mismatches_and_halfwidth_cjk_punct(self):
        issues = []
        issues.extend(linter.lint_text_value("p.json", "K1", "zh_CN", "使用 vfx 力量打倒蓝船长!"))
        issues.extend(linter.lint_text_value("p.json", "K2", "zh_CN", "快救西尔维亚,别犹豫?"))
        issues.extend(linter.lint_text_value("p.json", "K3", "en_US", "Capt. Blue fights 6 Majin in Viewtifull mode."))

        codes = {i.code for i in issues}
        self.assertIn("GLOSSARY_MISMATCH", codes)
        self.assertIn("HALFWIDTH_CJK_PUNCT", codes)
        self.assertGreaterEqual(len(issues), 6)

    def test_detects_duplicate_keys_and_utf8_bom(self):
        with tempfile.TemporaryDirectory() as tmp:
            loc_dir = os.path.join(tmp, "locales")
            patch_dir = os.path.join(loc_dir, "patches")
            os.makedirs(patch_dir)

            with open(os.path.join(loc_dir, "zh_CN.json"), "w", encoding="utf-8") as f:
                json.dump({"DUP_KEY": {"text": "已存在。", "palette": "DialogueWhite", "scope": "StoryDialogue"}}, f)

            bad_patch = {
                "schema_version": 1,
                "patch_id": "bad_v1",
                "game_id": "GVFJ08",
                "entries": {
                    "DUP_KEY": {
                        "palette": "BadPalette",
                        "scope": "StoryDialogue",
                        "page_tag": "04",
                        "zh_CN": "重复键。",
                        "en_US": "Duplicate.",
                        "ja_JP": "重複。",
                    }
                },
            }
            with open(os.path.join(patch_dir, "bad.json"), "wb") as f:
                f.write(b"\xef\xbb\xbf" + json.dumps(bad_patch, ensure_ascii=False).encode("utf-8"))

            res = linter.lint_directories(loc_dir, patch_dir)
            codes = {i["code"] for i in res["issues"]}
            self.assertIn("UTF8_BOM", codes)
            self.assertIn("DUPLICATE_BASE_KEY", codes)
            self.assertIn("INVALID_PALETTE", codes)


if __name__ == "__main__":
    unittest.main()

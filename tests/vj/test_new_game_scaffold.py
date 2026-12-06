import json
import pathlib
import re
import sys
import tempfile
import unittest

TOOLS_DIR = pathlib.Path(__file__).resolve().parents[2] / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import ngc_new_game_scaffold as scaff_mod  # noqa: E402


class TestNewGameScaffold(unittest.TestCase):
    def test_generates_clean_zero_copyright_skeleton(self) -> None:
        banned_marker_a = "TO" + "DO"
        banned_marker_b = "FIX" + "ME"
        with tempfile.TemporaryDirectory() as td:
            out_dir = pathlib.Path(td) / "new_game"
            rc = scaff_mod.main([
                "--game-id", "GM4E01",
                "--prefix", "mp1",
                "--title", "Sample NGC Adventure",
                "--out-dir", str(out_dir),
                "--audio-driver", "MusyX",
            ])
            self.assertEqual(rc, 0)

            expected_files = [
                ".gitignore",
                "AGENTS.md",
                "CMakeLists.txt",
                "DECISIONS.md",
                "README.md",
                "config/game_settings.template.json",
                "include/mp1_game_adapter.hpp",
            ]
            for rel in expected_files:
                p = out_dir / rel
                self.assertTrue(p.is_file(), f"Missing generated file: {rel}")
                raw = p.read_bytes()
                self.assertFalse(raw.startswith(b"\xef\xbb\xbf"), f"BOM found in {rel}")
                txt = raw.decode("utf-8")
                self.assertNotIn(banned_marker_a, txt)
                self.assertNotIn(banned_marker_b, txt)
                self.assertIsNone(re.search(r"0x80[0-9A-Fa-f]{6}", txt), f"Fabricated VA in {rel}")

            tpl = json.loads((out_dir / "config" / "game_settings.template.json").read_text(encoding="utf-8"))
            self.assertEqual(tpl["iso_path"], "")
            self.assertEqual(tpl["game_id"], "GM4E01")

            adapter = (out_dir / "include" / "mp1_game_adapter.hpp").read_text(encoding="utf-8")
            self.assertIn("namespace mp1 {", adapter)
            self.assertIn("ngc::AudioDriverKind::MusyX", adapter)

            rc_dup = scaff_mod.main([
                "--game-id", "GM4E01",
                "--prefix", "mp1",
                "--title", "Sample NGC Adventure",
                "--out-dir", str(out_dir),
            ])
            self.assertEqual(rc_dup, 1)

    def test_rejects_invalid_game_id_or_prefix(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            self.assertEqual(
                scaff_mod.main(["--game-id", "bad", "--prefix", "ok1", "--title", "T", "--out-dir", td]),
                1,
            )
            self.assertEqual(
                scaff_mod.main(["--game-id", "GM4E01", "--prefix", "Bad-Prefix", "--title", "T", "--out-dir", td]),
                1,
            )


if __name__ == "__main__":
    unittest.main()

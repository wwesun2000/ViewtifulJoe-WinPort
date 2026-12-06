import json
import pathlib
import sys
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from tools import vj_config_migration_tool as migrator


class TestConfigMigrationTool(unittest.TestCase):
    def test_preserves_user_iso_path_and_upgrades_missing_fields(self):
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            user_cfg = root / "game_settings.json"
            tpl_cfg = root / "game_settings.template.json"

            tpl_cfg.write_text(json.dumps(migrator.DEFAULT_SETTINGS, indent=2), encoding="utf-8")
            user_cfg.write_text(
                json.dumps(
                    {
                        "iso_path": "local_roms/gvfj08_rev0.iso",
                        "render_width": 2560,
                        "render_height": 1440,
                        "internal_scale_factor": 99,
                        "custom_user_note": "keep_me",
                    },
                    indent=2,
                ),
                encoding="utf-8",
            )

            rc = migrator.main([str(user_cfg), "--template", str(tpl_cfg)])
            self.assertEqual(rc, 0)

            upgraded = json.loads(user_cfg.read_text(encoding="utf-8"))
            self.assertEqual(upgraded["iso_path"], "local_roms/gvfj08_rev0.iso")
            self.assertEqual(upgraded["render_width"], 2560)
            self.assertEqual(upgraded["render_height"], 1440)
            self.assertEqual(upgraded["internal_scale_factor"], 6)
            self.assertEqual(upgraded["custom_user_note"], "keep_me")
            self.assertEqual(upgraded["locale_overlay_path"], "assets/locales/zh_CN.json")
            self.assertTrue((root / "game_settings.json.bak").is_file())

    def test_refuses_non_empty_iso_path_in_tracked_template(self):
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            dirty_tpl = root / "game_settings.template.json"
            dirty_tpl.write_text(
                json.dumps({"iso_path": "dumps/private.iso", "backend": 2}),
                encoding="utf-8",
            )

            with self.assertRaises(PermissionError):
                migrator.migrate_settings_file(dirty_tpl)
            self.assertNotEqual(migrator.main([str(dirty_tpl)]), 0)


if __name__ == "__main__":
    unittest.main()

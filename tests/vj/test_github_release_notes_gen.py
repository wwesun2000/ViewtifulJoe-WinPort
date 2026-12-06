import json
import pathlib
import sys
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from tools import vj_github_release_notes_gen as gen


def _setup_fixture(root: pathlib.Path, iso_path_value: str = "") -> dict[str, pathlib.Path]:
    sha_path = root / "SHA256SUMS.txt"
    sha_path.write_text(
        f"{'a' * 64}  ViewtifulJoe_WinPort_v1.0.0_win64.zip\n"
        f"{'b' * 64}  vj_port.exe\n",
        encoding="utf-8",
    )
    ci_path = root / "ci_summary.json"
    ci_path.write_text(
        json.dumps(
            {
                "ok": True,
                "steps": [
                    {"name": "ngc_audit", "status": "passed"},
                    {"name": "validate_locales", "status": "passed"},
                    {"name": "cpp_unit_tests", "status": "passed"},
                ],
            }
        ),
        encoding="utf-8",
    )
    loc_dir = root / "locales"
    loc_dir.mkdir(parents=True)
    for loc in ("zh_CN", "en_US", "ja_JP"):
        (loc_dir / f"{loc}.json").write_text(
            json.dumps({"locale": loc, "entries": {"K1": {"text": "A"}, "K2": {"text": "B"}}}),
            encoding="utf-8",
        )
    tpl_path = root / "game_settings.template.json"
    tpl_path.write_text(json.dumps({"iso_path": iso_path_value}), encoding="utf-8")
    return {
        "sha": sha_path,
        "ci": ci_path,
        "locales": loc_dir,
        "tpl": tpl_path,
    }


class TestGithubReleaseNotesGen(unittest.TestCase):
    def test_clean_release_notes_markdown_and_sha256_rendering(self):
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            fx = _setup_fixture(root, iso_path_value="")
            out_md = root / "RELEASE_NOTES.md"

            rc = gen.main(
                [
                    "--tag",
                    "v1.0.0",
                    "--sha256sums",
                    str(fx["sha"]),
                    "--ci-summary",
                    str(fx["ci"]),
                    "--locales-dir",
                    str(fx["locales"]),
                    "--settings-template",
                    str(fx["tpl"]),
                    "--out",
                    str(out_md),
                ]
            )
            self.assertEqual(rc, 0)
            md = out_md.read_text(encoding="utf-8")
            self.assertIn("Release v1.0.0", md)
            self.assertIn("ViewtifulJoe_WinPort_v1.0.0_win64.zip", md)
            self.assertIn("a" * 64, md)
            self.assertIn("3/3 passed", md)
            self.assertIn("SYMMETRIC", md)
            self.assertIn("zh_CN=2, en_US=2, ja_JP=2", md)
            self.assertNotIn("COMPLIANCE WARNING", md)

    def test_dirty_iso_path_triggers_guard_and_nonzero_exit(self):
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            fx = _setup_fixture(root, iso_path_value="dumps/gvfj08_private.iso")
            out_md = root / "DIRTY_NOTES.md"

            rc = gen.main(
                [
                    "--tag",
                    "v1.0.0",
                    "--sha256sums",
                    str(fx["sha"]),
                    "--ci-summary",
                    str(fx["ci"]),
                    "--locales-dir",
                    str(fx["locales"]),
                    "--settings-template",
                    str(fx["tpl"]),
                    "--out",
                    str(out_md),
                ]
            )
            self.assertNotEqual(rc, 0)
            md = out_md.read_text(encoding="utf-8")
            self.assertIn("COMPLIANCE WARNING", md)
            self.assertIn("DIRTY", md)


if __name__ == "__main__":
    unittest.main()

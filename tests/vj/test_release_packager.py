import json
import pathlib
import sys
import tempfile
import unittest
import zipfile

TOOLS_DIR = pathlib.Path(__file__).resolve().parents[2] / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import vj_release_packager as pkg_mod  # noqa: E402


def _make_clean_repo(repo: pathlib.Path, build_dir: pathlib.Path) -> None:
    (repo / "config").mkdir(parents=True)
    (repo / "assets" / "locales").mkdir(parents=True)
    (repo / "docs").mkdir(parents=True)
    build_dir.mkdir(parents=True)

    (repo / "config" / "game_settings.template.json").write_text(
        json.dumps({"iso_path": "", "backend": "vulkan", "aspect": "16:9"}, indent=2) + "\n",
        encoding="utf-8",
    )
    (repo / "assets" / "locales" / "zh_CN.json").write_text(
        json.dumps({"entries": {"BACK": "返回"}}, ensure_ascii=False) + "\n",
        encoding="utf-8",
    )
    (repo / "README.md").write_text("# Viewtiful Joe WinPort\n", encoding="utf-8")
    (repo / "docs" / "USER_GUIDE.md").write_text("# User Guide\n", encoding="utf-8")
    (build_dir / "vj_port.exe").write_bytes(b"MZ-SYNTHETIC-PE-STUB")


class TestReleasePackager(unittest.TestCase):
    def test_clean_release_packaging_and_sha256sums(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            base = pathlib.Path(td)
            repo = base / "repo"
            build_dir = base / "build"
            out_dir = base / "dist"
            _make_clean_repo(repo, build_dir)

            res = pkg_mod.package_release(repo, build_dir, out_dir, version="v1.0.0")
            self.assertTrue(res.ok)
            zip_path = pathlib.Path(res.zip_path)
            sums_path = pathlib.Path(res.sha256sums_path)
            self.assertTrue(zip_path.is_file())
            self.assertTrue(sums_path.is_file())
            self.assertEqual(pkg_mod.sha256_file(zip_path), res.zip_sha256)

            with zipfile.ZipFile(zip_path, "r") as zf:
                names = set(zf.namelist())
                prefix = "ViewtifulJoe_WinPort_v1.0.0_win64/"
                self.assertIn(prefix + "vj_port.exe", names)
                self.assertIn(prefix + "config/game_settings.template.json", names)
                self.assertIn(prefix + "assets/locales/zh_CN.json", names)
                self.assertIn(prefix + "docs/USER_GUIDE.md", names)
                self.assertIn(prefix + "SHA256SUMS.txt", names)

    def test_rejects_forbidden_copyrighted_extensions(self) -> None:
        forbidden_samples = [
            "ViewtifulJoe.iso",
            "disc.gcm",
            "main.dol",
            "stage.rel",
            "stage00.bkr",
            "title.h4m",
            "st000mes.eff",
        ]
        for filename in forbidden_samples:
            with tempfile.TemporaryDirectory() as td:
                base = pathlib.Path(td)
                repo = base / "repo"
                build_dir = base / "build"
                out_dir = base / "dist"
                _make_clean_repo(repo, build_dir)
                (repo / "assets" / "locales" / filename).write_bytes(b"BAD")

                with self.assertRaises(pkg_mod.ComplianceError):
                    pkg_mod.package_release(repo, build_dir, out_dir, version="v1.0.0")

                # CLI must also exit 1
                rc = pkg_mod.main([
                    "--repo", str(repo),
                    "--build-dir", str(build_dir),
                    "--out-dir", str(out_dir),
                ])
                self.assertEqual(rc, 1)

    def test_rejects_non_empty_iso_path_in_template(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            base = pathlib.Path(td)
            repo = base / "repo"
            build_dir = base / "build"
            out_dir = base / "dist"
            _make_clean_repo(repo, build_dir)
            (repo / "config" / "game_settings.template.json").write_text(
                json.dumps({"iso_path": "D:/secret/game.iso"}) + "\n",  # ngc-audit: allow-drive-path
                encoding="utf-8",
            )
            with self.assertRaises(pkg_mod.ComplianceError):
                pkg_mod.package_release(repo, build_dir, out_dir, version="v1.0.0")


if __name__ == "__main__":
    unittest.main()

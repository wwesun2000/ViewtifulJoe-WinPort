import pathlib
import sys
import tempfile
import unittest

TOOLS_DIR = pathlib.Path(__file__).resolve().parents[2] / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import vj_sync_build_manifests as sync_mod  # noqa: E402


def _make_synthetic_repo(root: pathlib.Path) -> None:
    (root / "src" / "runtime").mkdir(parents=True)
    (root / "src" / "decompiled").mkdir(parents=True)
    (root / "tests" / "vj").mkdir(parents=True)
    (root / "scripts").mkdir(parents=True)
    (root / ".github" / "workflows").mkdir(parents=True)

    (root / "src" / "runtime" / "ngc_logger.cpp").write_text("// logger\n", encoding="utf-8")
    (root / "src" / "decompiled" / "vj_decomp_stage_fsm.cpp").write_text("// new stage fsm\n", encoding="utf-8")
    (root / "tests" / "vj" / "test_vj_main.cpp").write_text("int main(){return 0;}\n", encoding="utf-8")
    (root / "tests" / "vj" / "test_decomp_stage_fsm.cpp").write_text("int main(){return 0;}\n", encoding="utf-8")

    (root / "tests" / "vj" / "CMakeLists.txt").write_text(
        "add_executable(vj_tests test_vj_main.cpp ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp)\n",
        encoding="utf-8",
    )
    (root / "scripts" / "vj_build_windows.bat").write_text(
        "@echo off\r\n"
        "cl /nologo /std:c++20 /c ^\r\n"
        "  src\\runtime\\ngc_logger.cpp ^\r\n"
        "  tests\\vj\\test_vj_main.cpp ^\r\n"
        "  /Fo:build\\full\\obj\\\r\n"
        "link /nologo /OUT:build\\full\\Release\\vj_tests.exe build\\full\\obj\\test_vj_main.obj\r\n",
        encoding="utf-8",
        newline="",
    )
    (root / ".github" / "workflows" / "windows-build-and-release.yml").write_text(
        "jobs:\n"
        "  build:\n"
        "    steps:\n"
        "      - run: |\n"
        "          $unitTargets = @(\n"
        '            "vj_tests.exe"\n'
        "          )\n",
        encoding="utf-8",
    )


class TestSyncBuildManifests(unittest.TestCase):
    def test_check_detects_drift_and_apply_is_idempotent(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            repo = pathlib.Path(td)
            _make_synthetic_repo(repo)

            # 1. --check must report drift
            before = sync_mod.run_sync(repo, apply=False)
            self.assertFalse(before.aligned)
            self.assertEqual(before.missing_in_cmake, ["test_decomp_stage_fsm"])
            self.assertEqual(before.missing_src_in_bat, ["src/decompiled/vj_decomp_stage_fsm.cpp"])
            self.assertEqual(before.missing_test_src_in_bat, ["tests/vj/test_decomp_stage_fsm.cpp"])
            self.assertEqual(before.missing_link_in_bat, ["test_decomp_stage_fsm"])
            self.assertEqual(before.missing_in_ci_yml, ["test_decomp_stage_fsm"])

            # 2. --apply must synchronize all 3 files cleanly
            after = sync_mod.run_sync(repo, apply=True)
            self.assertTrue(after.aligned)
            self.assertEqual(len(after.modified_files), 3)

            # Verify CRLF preserved in .bat and valid PowerShell comma formatting in YAML
            bat_raw = (repo / "scripts" / "vj_build_windows.bat").read_text(encoding="utf-8")
            self.assertIn("src\\decompiled\\vj_decomp_stage_fsm.cpp", bat_raw)
            self.assertIn("/OUT:build\\full\\Release\\test_decomp_stage_fsm.exe", bat_raw)

            yml_raw = (repo / ".github" / "workflows" / "windows-build-and-release.yml").read_text(encoding="utf-8")
            self.assertIn('"vj_tests.exe",', yml_raw)
            self.assertIn('"test_decomp_stage_fsm.exe"', yml_raw)

            # 3. Second --apply is 100% idempotent (zero modified files)
            second = sync_mod.run_sync(repo, apply=True)
            self.assertTrue(second.aligned)
            self.assertEqual(second.modified_files, [])

            # 4. CLI exit code 0 when aligned
            self.assertEqual(sync_mod.main(["--repo", str(repo), "--check"]), 0)

    def test_missing_manifest_returns_error(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            rc = sync_mod.main(["--repo", td, "--check"])
            self.assertEqual(rc, 1)


if __name__ == "__main__":
    unittest.main()

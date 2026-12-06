import json
import pathlib
import sys
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from tools import vj_msvc_warning_log_parser as log_parser


class TestMsvcWarningLogParser(unittest.TestCase):
    def test_clean_build_log_passes_with_zero_exit(self):
        clean_log = (
            "[1/4] Building CXX object src/core/vj_boot.cpp.obj\n"
            "[2/4] Linking CXX executable build/full/Release/vj_port.exe\n"
            "[100%] Built target vj_port\n"
        )
        with tempfile.TemporaryDirectory() as td:
            log_path = pathlib.Path(td) / "clean.log"
            out_json = pathlib.Path(td) / "summary.json"
            log_path.write_text(clean_log, encoding="utf-8")

            rc = log_parser.main([str(log_path), "--json-out", str(out_json)])
            self.assertEqual(rc, 0)
            summary = json.loads(out_json.read_text(encoding="utf-8"))
            self.assertTrue(summary["ok"])
            self.assertEqual(summary["warning_count"], 0)
            self.assertEqual(summary["error_count"], 0)
            self.assertEqual(summary["top_files"], [])
            self.assertIn("vj_port", summary["cmake_targets_seen"])

    def test_groups_c4996_c2011_lnk2019_and_exits_nonzero(self):
        noisy_log = "\n".join(
            [
                "src/core/legacy_io.cpp(42,12): warning C4996: 'fopen': This function may be unsafe.",
                "src/core/legacy_io.cpp(88): warning C4996: 'sscanf': Consider using std::from_chars.",
                "src/gfx/shader_defs.hpp(19): error C2011: 'ShaderSlot': 'struct' type redefinition",
                "vj_port.obj : error LNK2019: unresolved external symbol vj_boot_main referenced in function main",
            ]
        )
        with tempfile.TemporaryDirectory() as td:
            log_path = pathlib.Path(td) / "noisy.log"
            out_json = pathlib.Path(td) / "noisy.json"
            log_path.write_text(noisy_log, encoding="utf-8")

            rc = log_parser.main([str(log_path), "--json-out", str(out_json)])
            self.assertNotEqual(rc, 0)

            summary = json.loads(out_json.read_text(encoding="utf-8"))
            self.assertFalse(summary["ok"])
            self.assertEqual(summary["warning_count"], 2)
            self.assertEqual(summary["error_count"], 2)
            self.assertEqual(summary["by_code"]["C4996"], 2)
            self.assertEqual(summary["by_code"]["C2011"], 1)
            self.assertEqual(summary["by_code"]["LNK2019"], 1)
            self.assertGreaterEqual(len(summary["top_files"]), 3)

    def test_warning_only_fails_zero_warning_gate(self):
        warn_log = "src/launcher/panel.cpp(12): warning C4100: 'unused': unreferenced formal parameter\n"
        with tempfile.TemporaryDirectory() as td:
            log_path = pathlib.Path(td) / "warn.log"
            log_path.write_text(warn_log, encoding="utf-8")

            self.assertNotEqual(log_parser.main([str(log_path)]), 0)
            self.assertEqual(log_parser.main([str(log_path), "--allow-warnings"]), 0)


if __name__ == "__main__":
    unittest.main()

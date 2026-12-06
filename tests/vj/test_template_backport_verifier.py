import json
import pathlib
import sys
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from tools import vj_template_backport_verifier as verifier


class TestTemplateBackportVerifier(unittest.TestCase):
    def _seed_clean_template(self, root: pathlib.Path) -> None:
        (root / "src" / "runtime").mkdir(parents=True)
        (root / "CMakeLists.txt").write_text(
            "cmake_minimum_required(VERSION 3.24)\n"
            "project(ngc_winport_template LANGUAGES CXX)\n"
            "add_library(ngc_runtime STATIC src/runtime/ngc_audio_ax.cpp)\n",
            encoding="utf-8",
        )
        (root / "src" / "runtime" / "ngc_audio_ax.cpp").write_text(
            "namespace ngc::audio {\n"
            "int mix_voices(int count) { return count; }\n"
            "}\n",
            encoding="utf-8",
        )

    def test_clean_synthetic_template_passes(self):
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            self._seed_clean_template(root)
            out_json = root / "verify.json"

            rc = verifier.main([str(root), "--json-out", str(out_json)])
            self.assertEqual(rc, 0)
            rep = json.loads(out_json.read_text(encoding="utf-8"))
            self.assertTrue(rep["ok"])
            self.assertTrue(rep["cmake_valid"])
            self.assertEqual(rep["violation_count"], 0)

    def test_rejects_gvfj08_mem1_address_and_vj_namespace_leaks(self):
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            self._seed_clean_template(root)
            (root / "src" / "runtime" / "leaked.hpp").write_text(
                "// Accidentally copied from Viewtiful Joe (GVFJ08)\n"
                "namespace vj { inline constexpr unsigned kSys = 0x80338F90u; }\n"
                "inline int f() { return vj::kSys > 0 ? 1 : 0; }\n",
                encoding="utf-8",
            )

            rc = verifier.main([str(root)])
            self.assertNotEqual(rc, 0)
            rep = verifier.verify_template_dir(root)
            self.assertFalse(rep["ok"])
            kinds = {v["kind"] for v in rep["violations"]}
            self.assertIn("game_brand_leak", kinds)
            self.assertIn("mem1_address_leak", kinds)
            self.assertIn("vj_namespace_leak", kinds)


if __name__ == "__main__":
    unittest.main()

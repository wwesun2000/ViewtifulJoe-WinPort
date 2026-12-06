import json
import pathlib
import sys
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from tools import vj_cpp_test_coverage_matrix as cov


class TestCppTestCoverageMatrix(unittest.TestCase):
    def _build_synthetic_repo(self, root: pathlib.Path) -> None:
        (root / "src" / "runtime").mkdir(parents=True)
        (root / "src" / "gfx").mkdir(parents=True)
        (root / "src" / "launcher").mkdir(parents=True)
        (root / "tests" / "vj").mkdir(parents=True)

        # Covered via #include
        (root / "src" / "runtime" / "vj_card_save.cpp").write_text("// card\n", encoding="utf-8")
        # Covered via stem match
        (root / "src" / "gfx" / "vj_cel_outline.cpp").write_text("// cel\n", encoding="utf-8")
        # Uncovered module
        (root / "src" / "launcher" / "vj_untested_panel.cpp").write_text("// panel\n", encoding="utf-8")

        (root / "tests" / "vj" / "test_save_roundtrip.cpp").write_text(
            '#include "runtime/vj_card_save.hpp"\nint main() { return 0; }\n',
            encoding="utf-8",
        )
        (root / "tests" / "vj" / "test_cel_outline.cpp").write_text(
            "int main() { return 0; }\n",
            encoding="utf-8",
        )
        # Orphan test
        (root / "tests" / "vj" / "test_phantom_legacy.cpp").write_text(
            "int main() { return 0; }\n",
            encoding="utf-8",
        )

    def test_covered_uncovered_and_orphan_detection(self):
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            self._build_synthetic_repo(root)
            out_json = root / "cov.json"
            out_md = root / "cov.md"

            rc = cov.main(
                [
                    "--repo",
                    str(root),
                    "--json-out",
                    str(out_json),
                    "--md-out",
                    str(out_md),
                ]
            )
            self.assertEqual(rc, 0)
            report = json.loads(out_json.read_text(encoding="utf-8"))
            self.assertEqual(report["total_modules"], 3)
            self.assertEqual(report["covered_modules"], 2)
            self.assertEqual(report["uncovered_modules"], 1)
            self.assertAlmostEqual(report["coverage_pct"], 66.67, places=2)
            self.assertEqual(report["uncovered_sources"], ["src/launcher/vj_untested_panel.cpp"])
            self.assertEqual(report["orphan_tests"], ["tests/vj/test_phantom_legacy.cpp"])

            md_text = out_md.read_text(encoding="utf-8")
            self.assertIn("src/runtime/vj_card_save.cpp", md_text)
            self.assertIn("UNCOVERED", md_text)
            self.assertIn("test_phantom_legacy.cpp", md_text)

    def test_min_coverage_gate_enforces_threshold(self):
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            self._build_synthetic_repo(root)
            self.assertEqual(cov.main(["--repo", str(root), "--min-coverage", "60"]), 0)
            self.assertNotEqual(cov.main(["--repo", str(root), "--min-coverage", "80"]), 0)


if __name__ == "__main__":
    unittest.main()

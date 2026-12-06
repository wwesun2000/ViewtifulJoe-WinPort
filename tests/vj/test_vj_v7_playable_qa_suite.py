import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tools import vj_v7_playable_qa_suite as qa


class TestVjV7PlayableQaSuite(unittest.TestCase):
    def test_mock_self_test_generates_bilingual_report_and_keeps_release_locked(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            tmp_path = Path(tmp)
            rep = tmp_path / "QA_REPORT.md"
            rc = qa.main([
                "--mock-self-test",
                "--out-dir", str(tmp_path / "out"),
                "--report-md", str(rep),
            ])
            self.assertEqual(rc, 0)
            self.assertTrue(rep.is_file())
            txt = rep.read_text(encoding="utf-8")
            self.assertIn("English Summary", txt)
            self.assertIn("\u4e2d\u6587\u6458\u8981", txt)
            self.assertIn("LOCKED", txt)
            self.assertIn("6 / 6", txt)


if __name__ == "__main__":
    unittest.main()

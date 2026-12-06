import json
import pathlib
import sys
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from tools import vj_iso_fst_search as fst_search


class TestIsoFstSearch(unittest.TestCase):
    def _write_synthetic_manifest(self, tmp_dir: pathlib.Path) -> pathlib.Path:
        manifest = {
            "game_id": "GVFJ08",
            "revision": 0,
            "entries": [
                {"index": 1, "path": "/bgm/", "type": "dir", "next_index": 4},
                {"index": 2, "path": "/bgm/stage00.bkr", "type": "file", "offset": 4096, "size": 1664},
                {"index": 3, "path": "/bgm/stage00.sbb", "type": "file", "offset": 8192, "size": 24657920},
                {"index": 4, "path": "/core/st000mes.eff", "type": "file", "offset": 16384, "size": 230048},
                {"index": 5, "path": "/core/st010mes.eff", "type": "file", "offset": 32768, "size": 746592},
                {"index": 6, "path": "/movie/op.h4m", "type": "file", "offset": 65536, "size": 1048576},
            ],
        }
        path = tmp_dir / "synthetic_fst.json"
        path.write_text(json.dumps(manifest, indent=2), encoding="utf-8")
        return path

    def test_synthetic_filters_and_json_out(self):
        with tempfile.TemporaryDirectory() as td:
            tmp = pathlib.Path(td)
            manifest_path = self._write_synthetic_manifest(tmp)
            out_json = tmp / "report.json"

            rc = fst_search.main(
                [
                    "--manifest",
                    str(manifest_path),
                    "--ext",
                    "eff",
                    "--top-dir",
                    "core",
                    "--glob",
                    "/core/st00*.eff",
                    "--summary",
                    "--json-out",
                    str(out_json),
                ]
            )
            self.assertEqual(rc, 0)
            report = json.loads(out_json.read_text(encoding="utf-8"))
            self.assertEqual(report["summary"]["matched_count"], 1)
            self.assertEqual(report["entries"][0]["path"], "/core/st000mes.eff")
            self.assertEqual(report["summary"]["total_bytes"], 230048)

    def test_refuses_raw_iso_binary(self):
        with tempfile.TemporaryDirectory() as td:
            fake_iso = pathlib.Path(td) / "disc.iso"
            fake_iso.write_bytes(b"FAKE")
            with self.assertRaises(ValueError):
                fst_search.load_fst_manifest(fake_iso)

    def test_repo_manifest_if_present(self):
        repo_manifest = REPO_ROOT / "re_data" / "fst_manifest.json"
        if not repo_manifest.exists():
            self.skipTest("re_data/fst_manifest.json not present in workspace")
        manifest = fst_search.load_fst_manifest(repo_manifest)
        eff_entries = fst_search.query_fst_entries(manifest, extensions=["eff"], top_dir="core")
        summary = fst_search.build_summary(manifest, eff_entries)
        self.assertGreater(summary["matched_count"], 0)
        self.assertEqual(summary["game_id"], "GVFJ08")


if __name__ == "__main__":
    unittest.main()

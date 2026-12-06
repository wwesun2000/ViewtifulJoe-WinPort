import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tools import vj_v7_live_vwatch_driver as drv


class TestVjV7LiveVwatchDriver(unittest.TestCase):
    def test_mock_self_test_all_six_pillars_pass_but_release_stays_locked(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            tmp_path = Path(tmp)
            ev_path = tmp_path / "evidence.json"
            rc = drv.main([
                "--mock-self-test",
                "--backends", "vulkan,d3d11",
                "--aspects", "16:9,21:9",
                "--out-dir", str(tmp_path / "caps"),
                "--emit-evidence", str(ev_path),
            ])
            self.assertEqual(rc, 0)
            data = json.loads(ev_path.read_text(encoding="utf-8"))
            self.assertTrue(data["all_six_pillars_passed"])
            # Mock mode must NEVER unlock real Phase 5 release
            self.assertFalse(data["phase5_and_git_release_unlocked"])
            for key in drv.VJV7_PILLAR_KEYS:
                self.assertEqual(data["pillars"][key]["status"], "PASS")
            self.assertEqual(len(data["runs"]), 4)
            for run in data["runs"]:
                self.assertEqual(len(run["captured_pngs"]), 1)
                self.assertTrue(Path(run["captured_pngs"][0]).is_file())

    def test_honest_failure_when_vwatch_unreached(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            srv = drv.VjV7MockMcpServer(backend="vulkan", aspect="16:9", fail_vwatch=True)
            out = drv.run_single_sequence(srv, iso_path="test.iso", backend="vulkan", aspect="16:9", out_dir=Path(tmp))
            self.assertFalse(out.phase_c_vwatch_ok)
            ev = drv.build_six_pillar_evidence([out], is_mock=False)
            self.assertEqual(ev["pillars"]["vwatch_transformation_and_vfx"]["status"], "FAIL")
            self.assertFalse(ev["all_six_pillars_passed"])
            self.assertFalse(ev["phase5_and_git_release_unlocked"])

    def test_seam_detector_catches_injected_43_pillar(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            bmp = Path(tmp) / "seam.bmp"
            drv.write_synthetic_bmp(bmp, 160, 90, inject_seam=True)
            w, h, rows = drv.read_bmp_rgb(bmp)
            res = drv.detect_43_pillar_seam(w, h, rows)
            self.assertTrue(res["seam_detected"])


if __name__ == "__main__":
    unittest.main()

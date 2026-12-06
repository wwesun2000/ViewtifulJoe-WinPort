import json
import pathlib
import sys
import tempfile
import unittest

TOOLS_DIR = pathlib.Path(__file__).resolve().parents[2] / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import vj_v6_campaign_playtester as harness


class TestVjV6CampaignPlaytester(unittest.TestCase):
    def test_mae_psnr_exact_and_near_match(self):
        a = bytes([100, 120, 140, 160] * 16)
        mae0, psnr0 = harness.compute_mae_psnr(a, a)
        self.assertEqual(mae0, 0.0)
        self.assertGreaterEqual(psnr0, 99.0)

        b = bytes([101, 121, 141, 161] * 16)
        mae1, psnr1 = harness.compute_mae_psnr(a, b)
        self.assertAlmostEqual(mae1, 1.0, places=4)
        self.assertGreater(psnr1, 45.0)

    def test_pillar_seam_detector_catches_black_bars(self):
        w, h = 64, 36
        smooth = harness._make_synthetic_gradient_rgb(w, h)
        res_ok = harness.check_widescreen_pillar_seam(w, h, smooth, "16:9")
        self.assertFalse(res_ok["pillar_seam_detected"])

        barred = bytearray([200] * (w * h * 3))
        for y in range(h):
            for x in range(w):
                if x < 8 or x >= 56:
                    idx = (y * w + x) * 3
                    barred[idx] = 0
                    barred[idx + 1] = 0
                    barred[idx + 2] = 0
        res_bad = harness.check_widescreen_pillar_seam(w, h, bytes(barred), "16:9")
        self.assertTrue(res_bad["pillar_seam_detected"])

    def test_mock_self_test_and_six_pillar_evidence(self):
        with tempfile.TemporaryDirectory() as td:
            ev_path = pathlib.Path(td) / "readiness_evidence.json"
            rc = harness.main(["--mock-self-test", "--emit-readiness-evidence", str(ev_path)])
            self.assertEqual(rc, 0)
            self.assertTrue(ev_path.exists())
            data = json.loads(ev_path.read_text(encoding="utf-8"))
            self.assertTrue(data["overall_ok"])
            self.assertEqual(len(data["pillars"]), 6)
            for name, pillar in data["pillars"].items():
                self.assertEqual(pillar["status"], "PASS", f"Pillar {name} failed")


if __name__ == "__main__":
    unittest.main()

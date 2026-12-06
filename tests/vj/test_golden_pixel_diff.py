import pathlib
import sys
import tempfile
import unittest

TOOLS_DIR = pathlib.Path(__file__).resolve().parents[2] / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import vj_golden_pixel_diff as diff_mod  # noqa: E402


def _make_solid_image(w: int, h: int, color: tuple[int, int, int]) -> diff_mod.RgbImage:
    return diff_mod.RgbImage(width=w, height=h, rgb=bytes(color) * (w * h))


class TestGoldenPixelDiff(unittest.TestCase):
    def test_identical_bmp_and_png_zero_error(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            base = pathlib.Path(td)
            img = _make_solid_image(16, 12, (40, 80, 160))
            bmp_path = base / "vulkan.bmp"
            png_path = base / "d3d11.png"
            diff_mod.write_bmp24_rgb(img, bmp_path)
            diff_mod.write_png_rgb(img, png_path)

            loaded_a = diff_mod.load_image_rgb(bmp_path)
            loaded_b = diff_mod.load_image_rgb(png_path)
            report, _ = diff_mod.compare_images(loaded_a, loaded_b)
            self.assertTrue(report.ok)
            self.assertEqual(report.mae, 0.0)
            self.assertEqual(report.rmse, 0.0)
            self.assertIsNone(report.psnr_db)
            self.assertEqual(report.max_channel_diff, 0)
            self.assertEqual(report.differing_pixel_count, 0)
            self.assertIsNone(report.hotspot_bbox)

    def test_injected_anomaly_hotspot_and_diff_png_output(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            base = pathlib.Path(td)
            w, h = 10, 10
            buf_a = bytearray([20, 40, 60] * (w * h))
            buf_b = bytearray(buf_a)

            # Inject a 2x2 anomaly at (4..5, 6..7) with +60 on R channel
            for y in (6, 7):
                for x in (4, 5):
                    buf_b[(y * w + x) * 3] = 80

            img_a = diff_mod.RgbImage(w, h, bytes(buf_a))
            img_b = diff_mod.RgbImage(w, h, bytes(buf_b))
            path_a = base / "ref.png"
            path_b = base / "cand.bmp"
            diff_out = base / "diff.png"
            diff_mod.write_png_rgb(img_a, path_a)
            diff_mod.write_bmp24_rgb(img_b, path_b)

            report, _ = diff_mod.compare_images(
                diff_mod.load_image_rgb(path_a),
                diff_mod.load_image_rgb(path_b),
                diff_out_path=diff_out,
                max_mae=2.0,
            )
            self.assertTrue(report.ok)
            self.assertEqual(report.max_channel_diff, 60)
            self.assertEqual(report.differing_pixel_count, 4)
            self.assertEqual(report.hotspot_bbox, [4, 6, 5, 7])
            # MAE = (4 * 60) / (10 * 10 * 3) = 240 / 300 = 0.8
            self.assertAlmostEqual(report.mae, 0.8, places=4)
            self.assertIsNotNone(report.psnr_db)
            self.assertTrue(diff_out.is_file())
            reloaded_diff = diff_mod.read_png_rgb(diff_out)
            self.assertEqual((reloaded_diff.width, reloaded_diff.height), (w, h))

            # CLI fails when --max-mae is stricter than 0.8, passes when cropping outside hotspot
            rc_fail = diff_mod.main([str(path_a), str(path_b), "--max-mae", "0.2"])
            self.assertEqual(rc_fail, 1)
            rc_crop_ok = diff_mod.main([str(path_a), str(path_b), "--crop", "0,0,4,4", "--max-mae", "0.0"])
            self.assertEqual(rc_crop_ok, 0)


if __name__ == "__main__":
    unittest.main()

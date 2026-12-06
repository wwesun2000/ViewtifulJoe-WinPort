import json
import pathlib
import sys
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from tools import vj_re_anchor_cross_check as anchor_check


def _seed_synthetic_repo(root: pathlib.Path, *, drift_gsys_ptr: bool = False) -> None:
    (root / "re_data").mkdir(parents=True)
    (root / "include").mkdir(parents=True)
    (root / "src" / "decompiled").mkdir(parents=True)

    batch01 = {
        "sda_bases": {
            "r13_sda1_base": "0x80340440",
            "g_sys_ptr_addr": "0x80338F90",
        },
        "task_a_input_boot_font": {
            "pad_subsystem": {
                "port0_held_addr": "0x8026F7B4",
                "port0_trig_addr": "0x8026F7B8",
            },
            "progressive_scan_and_boot_flow": {
                "progressive_scan_fsm": "0x801A5390",
            },
            "builtin_font_renderer": {},
        },
        "task_b_widescreen_and_vfx": {"perspective_3d_builders": []},
    }
    phase4 = {
        "verified_globals": {
            "r13_sda1_base": "0x80340440",
            "g_sys_ptr_addr": "0x80338F90",
            "port0_held_addr": "0x8026F7B4",
        },
        "g_sys_verified_offsets": [
            {"offset": "0x00A4", "name": "viewport_x"},
            {"offset": "0x1B8C", "name": "camera_fovy_deg"},
        ],
    }
    (root / "re_data" / "re_anchors_batch01.json").write_text(json.dumps(batch01), encoding="utf-8")
    (root / "re_data" / "re_anchors_phase4_gameplay.json").write_text(json.dumps(phase4), encoding="utf-8")

    gsys_hex = "0x80338F94u" if drift_gsys_ptr else "0x80338F90u"
    (root / "include" / "vj_game_adapter.hpp").write_text(
        f"struct SdkAnchorMap {{ uint32_t progressive_scan_fsm = 0x801A5390u; }};\n"
        f"void init() {{ d.g_sys_ptr_va = {gsys_hex}; d.port0_held_va = 0x8026F7B4u; }}\n",
        encoding="utf-8",
    )
    (root / "src" / "decompiled" / "vj_decomp_abi_types.hpp").write_text(
        "inline constexpr uint32_t kR13Sda1Base = vj::runtime::kGcRamBase | 0x00340440u;\n"
        "inline constexpr uint32_t kGSysPtrAddr = vj::runtime::kGcRamBase | 0x00338F90u;\n"
        "class GSysView {\n"
        "public:\n"
        "  static constexpr uint32_t kOffViewportX = 0x00A4u;\n"
        "  static constexpr uint32_t kOffCameraFovyDeg = 0x1B8Cu;\n"
        "};\n",
        encoding="utf-8",
    )


class TestReAnchorCrossCheck(unittest.TestCase):
    def test_synthetic_clean_match_passes(self):
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            _seed_synthetic_repo(root, drift_gsys_ptr=False)
            rep = anchor_check.cross_check_repo(root)
            self.assertTrue(rep["ok"], rep)
            self.assertGreaterEqual(rep["checks_performed"], 6)
            self.assertEqual(rep["mismatch_count"], 0)

    def test_synthetic_address_drift_detected(self):
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            _seed_synthetic_repo(root, drift_gsys_ptr=True)
            rc = anchor_check.main(["--repo", str(root)])
            self.assertNotEqual(rc, 0)
            rep = anchor_check.cross_check_repo(root)
            self.assertFalse(rep["ok"])
            self.assertEqual(rep["mismatch_count"], 1)
            self.assertEqual(rep["mismatches"][0]["symbol"], "g_sys_ptr_va")

    def test_real_repo_anchors_clean_pass(self):
        if not (REPO_ROOT / "re_data" / "re_anchors_phase4_gameplay.json").is_file():
            self.skipTest("Repo anchor JSONs not present")
        rep = anchor_check.cross_check_repo(REPO_ROOT)
        self.assertTrue(rep["ok"], f"Anchor drift detected: {rep['mismatches']}")
        self.assertGreaterEqual(rep["checks_performed"], 40)


if __name__ == "__main__":
    unittest.main()

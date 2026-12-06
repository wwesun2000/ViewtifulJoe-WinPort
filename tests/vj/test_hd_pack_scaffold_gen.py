#!/usr/bin/env python3
"""Unit tests for tools/vj_hd_pack_scaffold_gen.py."""

from __future__ import annotations

import json
import pathlib
import sys
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
TOOLS_DIR = REPO_ROOT / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import vj_hd_pack_scaffold_gen as scaffold  # noqa: E402


class TestHdPackScaffoldGen(unittest.TestCase):
    def test_generate_and_validate_scaffold_passes(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            out_dir = pathlib.Path(td) / "starter_pack"
            res = scaffold.generate_hd_pack_scaffold(out_dir)
            self.assertTrue(res["ok"])
            self.assertTrue(res["validation"]["ok"])
            self.assertEqual(res["validation"]["texture_count"], 1)

            pack_dir = out_dir / "pack"
            self.assertTrue((pack_dir / "pack.json").is_file())
            self.assertTrue((out_dir / "README.md").is_file())
            self.assertTrue((out_dir / "sha256_manifest.json").is_file())

            png_path = pack_dir / res["sample_texture"]
            self.assertTrue(png_path.is_file())
            self.assertTrue(png_path.read_bytes().startswith(b"\x89PNG\r\n\x1a\n"))

            # Verify UTF-8 without BOM
            self.assertFalse((pack_dir / "pack.json").read_bytes().startswith(b"\xef\xbb\xbf"))

            # If vj_hd_pack_validator is present in repo tools/, cross-validate with it too
            validator_py = TOOLS_DIR / "vj_hd_pack_validator.py"
            if validator_py.is_file():
                import vj_hd_pack_validator as vld  # noqa: PLC0415

                v_res = vld.validate_hd_pack(pack_dir, verify_sha256=True)
                self.assertTrue(v_res["ok"], msg=str(v_res.get("errors")))
                self.assertEqual(v_res["texture_count"], 1)

    def test_tampered_sha256_fails_validation(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            out_dir = pathlib.Path(td) / "tampered_pack"
            res = scaffold.generate_hd_pack_scaffold(out_dir)
            pack_dir = out_dir / "pack"
            png_path = pack_dir / res["sample_texture"]
            png_path.write_bytes(png_path.read_bytes() + b"\x00")
            v = scaffold.validate_pack_directory(pack_dir)
            self.assertFalse(v["ok"])
            self.assertTrue(any("SHA-256 mismatch" in e for e in v["errors"]))

    def test_cli_entry_returns_zero(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            out_dir = pathlib.Path(td) / "cli_pack"
            rc = scaffold.main([str(out_dir), "--pack-id", "test_hd_pack"])
            self.assertEqual(rc, 0)
            manifest = json.loads((out_dir / "pack" / "pack.json").read_text(encoding="utf-8"))
            self.assertEqual(manifest["pack_id"], "test_hd_pack")


if __name__ == "__main__":
    unittest.main()

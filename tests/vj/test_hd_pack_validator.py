#!/usr/bin/env python3
"""Unit tests for tools/vj_hd_pack_validator.py."""

import hashlib
import json
import os
import sys
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools"))
import vj_hd_pack_validator as validator  # noqa: E402


class TestHdPackValidator(unittest.TestCase):
    def _write_png_stub(self, path: Path) -> str:
        data = b"\x89PNG\r\n\x1a\nSYNTHETIC_HD_TEX"
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        return hashlib.sha256(data).hexdigest()

    def test_valid_synthetic_pack_passes(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            tex1 = "textures/tex1_512x512_a1b2c3d4e5f60718_6.png"
            tex2 = "textures/tex1_256x256_0123456789abcdef_fedcba9876543210_9_mip1.dds"
            h1 = self._write_png_stub(root / tex1)
            h2 = self._write_png_stub(root / tex2)
            manifest = {
                "schema_version": 1,
                "pack_id": "vj_community_cel_4k",
                "name": "Viewtiful Joe Community Cel 4K",
                "target_game_ids": ["GVFJ08", "GVFE08", "GVFP08"],
                "sha256": {tex1: h1, tex2: h2},
            }
            (root / "pack.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")
            res = validator.validate_hd_pack(root)
            self.assertTrue(res["ok"], res["errors"])
            self.assertEqual(res["texture_count"], 2)
            by_path = {t["path"]: t for t in res["textures"]}
            self.assertEqual(by_path[tex1]["width"], 512)
            self.assertEqual(by_path[tex2]["mip_level"], 1)

    def test_forbidden_tpl_and_dol_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            manifest = {
                "schema_version": 1,
                "pack_id": "bad_pack",
                "name": "Bad Pack",
                "target_game_ids": ["GVFJ08"],
            }
            (root / "pack.json").write_text(json.dumps(manifest), encoding="utf-8")
            (root / "dump.tpl").write_bytes(b"TPL")
            (root / "main.dol").write_bytes(b"DOL")
            res = validator.validate_hd_pack(root)
            self.assertFalse(res["ok"])
            joined = "\n".join(res["errors"])
            self.assertIn("dump.tpl", joined)
            self.assertIn("main.dol", joined)

    def test_path_traversal_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            manifest = {
                "schema_version": 1,
                "pack_id": "traversal_pack",
                "name": "Traversal",
                "target_game_ids": ["GVFJ08"],
                "sha256": {"../escape.png": "0" * 64},
            }
            (root / "pack.json").write_text(json.dumps(manifest), encoding="utf-8")
            res = validator.validate_hd_pack(root)
            self.assertFalse(res["ok"])
            self.assertTrue(any("traversal" in e.lower() for e in res["errors"]))

    def test_malformed_pack_json_fails(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            (root / "pack.json").write_text("{broken json", encoding="utf-8")
            res = validator.validate_hd_pack(root)
            self.assertFalse(res["ok"])
            self.assertTrue(any("Malformed pack.json" in e for e in res["errors"]))


if __name__ == "__main__":
    unittest.main()

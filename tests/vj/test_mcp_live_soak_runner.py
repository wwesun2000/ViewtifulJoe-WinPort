#!/usr/bin/env python3
"""Unit tests for tools/vj_mcp_live_soak_runner.py."""

from __future__ import annotations

import io
import json
import pathlib
import sys
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
TOOLS_DIR = REPO_ROOT / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import vj_mcp_live_soak_runner as soak  # noqa: E402


class TestMcpLiveSoakRunner(unittest.TestCase):
    def test_full_mock_matrix_1000_frames_passes(self) -> None:
        report = soak.run_soak_matrix(
            backends=("vulkan", "d3d11"),
            aspects=("4:3", "16:9", "21:9"),
            frames=1000,
            chunk_size=100,
            mock=True,
        )
        self.assertTrue(report["ok"])
        self.assertEqual(report["total_cells"], 6)
        self.assertEqual(report["passed_cells"], 6)
        self.assertEqual(report["failed_cells"], 0)
        for cell in report["cells"]:
            self.assertTrue(cell["ok"])
            self.assertEqual(cell["completed_frames"], 1000)
            self.assertEqual(cell["step_chunks"], 10)
            self.assertTrue(cell["crc_matched"])
            self.assertFalse(cell["hang_detected"])

    def test_hang_watchdog_catches_stalled_frames(self) -> None:
        cell = soak.run_mock_soak_cell(
            backend="vulkan",
            aspect="16:9",
            target_frames=500,
            chunk_size=100,
            simulate_hang_at=200,
        )
        self.assertFalse(cell.ok)
        self.assertTrue(cell.hang_detected)
        self.assertEqual(cell.completed_frames, 200)
        self.assertIn("stalled", cell.error)

    def test_golden_crc_mismatch_fails_cell(self) -> None:
        cell = soak.run_mock_soak_cell(
            backend="d3d11",
            aspect="21:9",
            target_frames=300,
            chunk_size=100,
            expected_crc="0xDEADBEEF",
        )
        self.assertFalse(cell.ok)
        self.assertFalse(cell.crc_matched)
        self.assertFalse(cell.hang_detected)
        self.assertIn("CRC mismatch", cell.error)

    def test_content_length_frame_roundtrip(self) -> None:
        payload = {"jsonrpc": "2.0", "id": 7, "method": "ping"}
        raw = soak.encode_mcp_frame(payload)
        decoded = soak.read_mcp_frame(io.BytesIO(raw))
        self.assertEqual(decoded, payload)

    def test_cli_mock_writes_json_report(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            out_json = pathlib.Path(td) / "soak_report.json"
            rc = soak.main(["--mock", "--frames", "200", "--chunk-size", "50", "--json-out", str(out_json)])
            self.assertEqual(rc, 0)
            data = json.loads(out_json.read_text(encoding="utf-8"))
            self.assertTrue(data["ok"])
            self.assertEqual(data["total_cells"], 6)


if __name__ == "__main__":
    unittest.main()

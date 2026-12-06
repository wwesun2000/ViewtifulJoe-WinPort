#!/usr/bin/env python3
"""Unit tests for tools/vj_live_iso_playtest_harness.py (>= 15 test methods)."""

from __future__ import annotations

import io
import json
import pathlib
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

import vj_live_iso_playtest_harness as harness  # noqa: E402

MOCK_SERVER_SCRIPT = r"""
import json, sys, zlib

def read_frame():
    headers = {}
    while True:
        line = sys.stdin.buffer.readline()
        if not line:
            return None
        txt = line.decode("ascii", errors="replace").strip()
        if not txt:
            if headers:
                break
            continue
        if ":" in txt:
            k, v = txt.split(":", 1)
            headers[k.strip().lower()] = v.strip()
    n = int(headers.get("content-length", "0"))
    body = sys.stdin.buffer.read(n)
    return json.loads(body.decode("utf-8"))

def write_raw(b):
    sys.stdout.buffer.write(b)
    sys.stdout.buffer.flush()

def write_resp(req_id, result=None, error=None):
    obj = {"jsonrpc": "2.0", "id": req_id}
    if error is not None:
        obj["error"] = error
    else:
        obj["result"] = result
    raw = json.dumps(obj, separators=(",", ":")).encode("utf-8")
    write_raw(f"Content-Length: {len(raw)}\r\n\r\n".encode("ascii") + raw)

mode = sys.argv[1] if len(sys.argv) > 1 else "normal"
mem = {}
frame_count = 0

while True:
    req = read_frame()
    if req is None:
        break
    rid = req.get("id", 0)
    method = req.get("method", "")
    params = req.get("params", {})

    if mode == "malformed_json":
        bad = b"{not-valid-json"
        write_raw(f"Content-Length: {len(bad)}\r\n\r\n".encode("ascii") + bad)
        break
    if mode == "broken_pipe" and method == "step_frames":
        sys.exit(2)
    if mode == "rpc_error" and method == "boot":
        write_resp(rid, error={"code": -32000, "message": "boot_failed"})
        break

    if method == "initialize":
        write_resp(rid, {"protocolVersion": "2024-11-05", "server": "mock_vj"})
    elif method == "ping":
        write_resp(rid, {"pong": True})
    elif method == "boot":
        write_resp(rid, {"booted": True, "iso": params.get("iso_path", "")})
    elif method == "step_frames":
        frame_count += int(params.get("count", 1))
        mem[0x80340000 + 0x00B4] = frame_count
        write_resp(rid, {"frames": frame_count})
    elif method == "inject_pad":
        write_resp(rid, {"ok": True, "buttons": params.get("buttons", 0)})
    elif method == "write_mem_u32_be":
        mem[int(params["address"])] = int(params["value"])
        write_resp(rid, {"ok": True})
    elif method == "read_mem_u32_be":
        val = mem.get(int(params["address"]), 0)
        write_resp(rid, {"value": val})
    elif method == "get_gx_state":
        write_resp(rid, {"aspect": "16:9", "ortho_symmetric": True, "frame": frame_count})
    elif method == "get_l10n_state":
        write_resp(rid, {"locale": "zh_CN", "overlay_enabled": True})
    elif method == "capture_frame":
        tag = params.get("tag", "cap")
        seed = f"{tag}|{frame_count}" if mode != "parity_mismatch" else f"{tag}|{frame_count}|{sys.argv}"
        h = f"0x{(zlib.crc32(seed.encode()) & 0xFFFFFFFF):08X}"
        write_resp(rid, {"width": 64, "height": 36, "hash": h})
    elif method == "shutdown":
        write_resp(rid, {"shutdown": True})
        break
    else:
        write_resp(rid, {"ok": True})
"""


class TestVjLiveIsoPlaytestHarness(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.tmp_path = pathlib.Path(self._tmp.name)
        self.mock_server = self.tmp_path / "mock_mcp_server.py"
        with self.mock_server.open("w", encoding="utf-8") as f:
            f.write(MOCK_SERVER_SCRIPT)

    def tearDown(self) -> None:
        self._tmp.cleanup()

    def _mock_cmd(self, mode: str = "normal") -> list[str]:
        return [sys.executable, str(self.mock_server), mode]

    def test_01_encode_and_read_jsonrpc_frame_roundtrip(self) -> None:
        payload = {"jsonrpc": "2.0", "id": 1, "method": "ping", "params": {}}
        framed = harness.encode_jsonrpc_frame(payload)
        decoded = harness.read_jsonrpc_frame(io.BytesIO(framed))
        self.assertEqual(decoded, payload)

    def test_02_read_jsonrpc_frame_rejects_eof(self) -> None:
        with self.assertRaises(harness.McpTransportError):
            harness.read_jsonrpc_frame(io.BytesIO(b""))

    def test_03_read_jsonrpc_frame_rejects_invalid_header(self) -> None:
        with self.assertRaises(harness.McpTransportError):
            harness.read_jsonrpc_frame(io.BytesIO(b"Content-Length: abc\r\n\r\n{}"))

    def test_04_read_jsonrpc_frame_rejects_truncated_body(self) -> None:
        with self.assertRaises(harness.McpTransportError):
            harness.read_jsonrpc_frame(io.BytesIO(b"Content-Length: 50\r\n\r\n{}"))

    def test_05_read_jsonrpc_frame_rejects_malformed_json(self) -> None:
        with self.assertRaises(harness.McpTransportError):
            harness.read_jsonrpc_frame(io.BytesIO(b"Content-Length: 5\r\n\r\n{bad}"))

    def test_06_absent_iso_skips_cleanly_for_ci(self) -> None:
        cfg = harness.PlaytestConfig(exe_cmd=self._mock_cmd(), iso_path="", scenario="vfx_trio")
        rep = harness.run_playtest(cfg)
        self.assertTrue(rep["ok"])
        self.assertEqual(rep["status"], "skipped_no_iso")

    def test_07_dry_run_script_emits_steps_without_iso(self) -> None:
        cfg = harness.PlaytestConfig(exe_cmd=["vj_port.exe"], iso_path="", scenario="stage1_7_sweep", dry_run_script=True)
        rep = harness.run_playtest(cfg)
        self.assertTrue(rep["ok"])
        self.assertEqual(rep["status"], "dry_run")
        self.assertGreater(rep["runs"][0]["step_count"], 40)

    def test_08_boot_title_scenario_over_mock_pipes(self) -> None:
        cfg = harness.PlaytestConfig(exe_cmd=self._mock_cmd(), iso_path="synthetic.iso", scenario="boot_title")
        rep = harness.run_playtest(cfg)
        self.assertTrue(rep["ok"])
        self.assertEqual(rep["runs"][0]["status"], "passed")
        self.assertEqual(len(rep["runs"][0]["captures"]), 1)

    def test_09_vfx_trio_scenario_slow_mach_zoom(self) -> None:
        cfg = harness.PlaytestConfig(exe_cmd=self._mock_cmd(), iso_path="synthetic.iso", scenario="vfx_trio")
        rep = harness.run_playtest(cfg)
        self.assertTrue(rep["ok"])
        tags = [c["tag"] for c in rep["runs"][0]["captures"]]
        self.assertIn("vfx_slow", tags)
        self.assertIn("vfx_mach", tags)
        self.assertIn("vfx_zoom", tags)

    def test_10_stage1_7_sweep_with_showcase_png_staging(self) -> None:
        showcase = self.tmp_path / "showcase"
        cfg = harness.PlaytestConfig(
            exe_cmd=self._mock_cmd(),
            iso_path="synthetic.iso",
            scenario="stage1_7_sweep",
            showcase_dir=str(showcase),
        )
        rep = harness.run_playtest(cfg)
        self.assertTrue(rep["ok"])
        self.assertEqual(len(rep["runs"][0]["captures"]), 11)  # title + 3 vfx + 7 stages
        pngs = list(showcase.glob("*.png"))
        metas = list(showcase.glob("*.meta.json"))
        self.assertEqual(len(pngs), 11)
        self.assertEqual(len(metas), 11)
        with pngs[0].open("rb") as f:
            sig = f.read(8)
        self.assertEqual(sig, b"\x89PNG\r\n\x1a\n")

    def test_11_dual_backend_both_parity_matches(self) -> None:
        cfg = harness.PlaytestConfig(
            exe_cmd=self._mock_cmd(),
            iso_path="synthetic.iso",
            backend="both",
            aspect="21:9",
            scenario="vfx_trio",
        )
        rep = harness.run_playtest(cfg)
        self.assertTrue(rep["ok"])
        self.assertTrue(rep["parity"]["checked"])
        self.assertTrue(rep["parity"]["matched"])
        self.assertEqual(len(rep["runs"]), 2)

    def test_12_dual_backend_parity_mismatch_detected(self) -> None:
        cfg = harness.PlaytestConfig(
            exe_cmd=self._mock_cmd("parity_mismatch"),
            iso_path="synthetic.iso",
            backend="both",
            scenario="boot_title",
        )
        rep = harness.run_playtest(cfg)
        self.assertFalse(rep["ok"])
        self.assertTrue(rep["parity"]["checked"])
        self.assertFalse(rep["parity"]["matched"])

    def test_13_broken_pipe_recovery(self) -> None:
        cfg = harness.PlaytestConfig(
            exe_cmd=self._mock_cmd("broken_pipe"),
            iso_path="synthetic.iso",
            scenario="boot_title",
        )
        rep = harness.run_playtest(cfg)
        self.assertFalse(rep["ok"])
        self.assertEqual(rep["runs"][0]["status"], "failed")
        self.assertNotEqual(rep["runs"][0]["error"], "")

    def test_14_malformed_json_from_server_handled_cleanly(self) -> None:
        cfg = harness.PlaytestConfig(
            exe_cmd=self._mock_cmd("malformed_json"),
            iso_path="synthetic.iso",
            scenario="boot_title",
        )
        rep = harness.run_playtest(cfg)
        self.assertFalse(rep["ok"])
        self.assertIn("Malformed JSON-RPC", rep["runs"][0]["error"])

    def test_15_rpc_error_response_handled_cleanly(self) -> None:
        cfg = harness.PlaytestConfig(
            exe_cmd=self._mock_cmd("rpc_error"),
            iso_path="synthetic.iso",
            scenario="boot_title",
        )
        rep = harness.run_playtest(cfg)
        self.assertFalse(rep["ok"])
        self.assertIn("boot_failed", rep["runs"][0]["error"])

    def test_16_cli_main_dry_run_and_json_report_output(self) -> None:
        rep_file = self.tmp_path / "playtest_report.json"
        rc = harness.main(["--dry-run-script", "--backend", "both", "--aspect", "4:3", "--locale", "ja_JP", "--json-report", str(rep_file)])
        self.assertEqual(rc, 0)
        self.assertTrue(rep_file.exists())
        with rep_file.open("r", encoding="utf-8") as f:
            data = json.load(f)
        self.assertEqual(data["status"], "dry_run")
        self.assertEqual(len(data["runs"]), 2)


if __name__ == "__main__":
    unittest.main()

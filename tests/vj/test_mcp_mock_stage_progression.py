#!/usr/bin/env python3
"""
Mocked --mcp-stdio Stage 1-7 Progression & Aspect Parity Regression Test Suite.
Tests tools/vj_mcp_regression.py helper functions and runs a real subprocess
JSON-RPC 2.0 mock server simulating Boot -> Progressive Scan -> Title (0x05000000)
-> Difficulty (0x06030000) -> Stage 1 telemetry (g_sys+0xB4 / 0xAB8 / 0x1B8C)
across 4:3, 16:9, and 21:9 with zero physical ISO required.
"""
from __future__ import annotations

import json
import struct
import subprocess
import sys
import tempfile
import textwrap
import unittest
from pathlib import Path

REPO_TOOLS_DIR = Path(__file__).resolve().parents[2] / "tools"
if str(REPO_TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(REPO_TOOLS_DIR))

import vj_mcp_regression as reg


MOCK_SERVER_SCRIPT = textwrap.dedent(
    r'''
    import json
    import struct
    import sys
    from pathlib import Path

    aspect = "16:9"
    args = sys.argv[1:]
    for i, a in enumerate(args):
        if a == "--aspect" and i + 1 < len(args):
            aspect = args[i + 1]

    if aspect == "16:9":
        ratio = 16.0 / 9.0
    elif aspect == "21:9":
        ratio = 21.0 / 9.0
    else:
        ratio = 4.0 / 3.0
    pad_x = (480.0 * ratio - 640.0) * 0.5
    ortho_left = -pad_x
    ortho_right = 640.0 + pad_x

    MEM1_BASE = 1 << 31
    G_SYS_PTR_ADDR = MEM1_BASE | 0x00338F90
    G_TITLE_CTX_ADDR = MEM1_BASE | 0x0030C9A0
    G_SYS_BASE = MEM1_BASE | 0x00100000

    REQUIRED_TOOLS = [
        "boot", "reset", "step_frames", "inject_pad", "framebuffer_info",
        "screenshot", "read_be_u32", "write_be_u32", "read_be_range",
        "read_regs", "gx_diag", "l10n_diag", "audio_diag", "iso_info",
        "fst_list", "runtime_diag"
    ]

    state = {
        "iso_loaded": False,
        "frames": 0,
        "title_ctx": 0x05000000,
        "pad_buttons": 0,
        "vfx_bitmask": 0,
        "fovy": 45.0,
    }

    def f32_to_u32(val: float) -> int:
        return struct.unpack(">I", struct.pack(">f", val))[0]

    def handle_tool(name: str, arguments: dict) -> dict:
        if name == "boot":
            state["iso_loaded"] = True
            return {"ok": True, "message": "mock_booted"}
        if name == "reset":
            state["frames"] = 0
            return {"ok": True}
        if name == "iso_info":
            return {"loaded": state["iso_loaded"], "game_id": "GVFJ08", "fst_file_count": 3}
        if name == "fst_list":
            return {"count": 2, "entries": ["stage/s1.dat", "ui/title.dat"]}
        if name == "read_be_range":
            length = int(arguments.get("length", 32))
            return {"ok": True, "hex": "00" * length}
        if name == "inject_pad":
            btn = int(arguments.get("buttons", 0))
            state["pad_buttons"] = btn
            if btn == 0x0100 and state["title_ctx"] == 0x05000000:
                state["title_ctx"] = 0x06030000
            if btn & 0x0040:
                state["vfx_bitmask"] = 0x01
            elif btn & 0x0020:
                state["vfx_bitmask"] = 0x02
            elif btn & 0x0010:
                state["vfx_bitmask"] = 0x04
            else:
                state["vfx_bitmask"] = 0x00
            return {"ok": True}
        if name == "step_frames":
            cnt = int(arguments.get("frames", 1))
            state["frames"] += cnt
            return {"ok": True, "frames_stepped": cnt, "summary": f"frames={state['frames']} dvd_reads=16"}
        if name == "screenshot":
            p = Path(arguments["path"])
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_bytes(b"BM" + b"\x00" * 62)
            return {"ok": True, "path": str(p), "width": 640, "height": 480}
        if name == "framebuffer_info":
            return {"width": 640, "height": 480, "frame_count": state["frames"], "has_pixels": True}
        if name == "gx_diag":
            return {
                "frame_count": state["frames"],
                "ortho_left": ortho_left,
                "ortho_right": ortho_right,
                "ortho_top": 0.0,
                "ortho_bottom": 480.0,
            }
        if name == "l10n_diag":
            return {
                "active_locale": "zh_CN",
                "overlay_text_count": 2,
                "iso_loaded": state["iso_loaded"],
            }
        if name == "audio_diag":
            return {"sample_rate_hz": 32000, "muted": False, "active_voices": 4}
        if name == "runtime_diag":
            return {"frame_count": state["frames"], "vfx_mode_flags": state["vfx_bitmask"]}
        if name == "read_be_u32":
            addr = int(str(arguments.get("address", "0x0")), 0)
            if addr == G_SYS_PTR_ADDR:
                val = G_SYS_BASE
            elif addr == G_TITLE_CTX_ADDR:
                val = state["title_ctx"]
            elif addr == G_SYS_BASE + 0x00B4:
                val = state["frames"]
            elif addr == G_SYS_BASE + 0x00D4:
                val = 0x01
            elif addr == G_SYS_BASE + 0x0AB8:
                val = state["vfx_bitmask"]
            elif addr == G_SYS_BASE + 0x1B8C:
                val = f32_to_u32(state["fovy"])
            else:
                val = 0
            return {"ok": True, "value": val, "value_hex": f"0x{val:08X}"}
        return {"ok": True}

    for raw_line in sys.stdin:
        raw_line = raw_line.strip()
        if not raw_line:
            continue
        req = json.loads(raw_line)
        if "id" not in req:
            continue
        req_id = req["id"]
        method = req.get("method", "")
        params = req.get("params") or {}
        if method == "initialize":
            res = {"protocolVersion": "2025-03-26", "serverInfo": {"name": "mock-vj-mcp", "version": "1.0.0"}}
        elif method == "ping":
            res = {}
        elif method == "tools/list":
            res = {"tools": [{"name": t} for t in REQUIRED_TOOLS]}
        elif method == "tools/call":
            tool_out = handle_tool(params.get("name", ""), params.get("arguments") or {})
            res = {"structuredContent": tool_out}
        else:
            sys.stdout.write(json.dumps({"jsonrpc": "2.0", "id": req_id, "error": {"code": -32601, "message": "not found"}}) + "\n")
            sys.stdout.flush()
            continue
        sys.stdout.write(json.dumps({"jsonrpc": "2.0", "id": req_id, "result": res}) + "\n")
        sys.stdout.flush()
    '''
)


class PythonMockMcpClient(reg.McpStdioClient):
    """Launches the Python mock MCP server via sys.executable (cross-platform CI safe)."""

    def __init__(self, script_path: Path, extra_args: list[str] | None = None) -> None:
        cmd = [sys.executable, str(script_path), "--mcp-stdio"]
        if extra_args:
            cmd.extend(extra_args)
        self.proc = subprocess.Popen(
            cmd,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            encoding="utf-8",
            bufsize=1,
        )
        self._start_readers(timeout=10.0)


class TestMcpMockStageProgression(unittest.TestCase):
    def test_ortho_bounds_helpers_across_aspects(self) -> None:
        l43, r43 = reg.expected_ortho_bounds_for_aspect("4:3")
        self.assertAlmostEqual(l43, 0.0, places=3)
        self.assertAlmostEqual(r43, 640.0, places=3)

        l16, r16 = reg.expected_ortho_bounds_for_aspect("16:9")
        self.assertLess(l16, 0.0)
        self.assertGreater(r16, 640.0)

        l21, r21 = reg.expected_ortho_bounds_for_aspect("21:9")
        self.assertLess(l21, l16)
        self.assertGreater(r21, r16)

        ok_res = reg.validate_ortho_bounds_for_aspect({"ortho_left": l16, "ortho_right": r16}, "16:9")
        self.assertTrue(ok_res["ok"])

        with self.assertRaises(RuntimeError):
            reg.validate_ortho_bounds_for_aspect({"ortho_left": 0.0, "ortho_right": 640.0}, "21:9")

    def test_parse_be_f32_and_validate_diag_payloads(self) -> None:
        raw_45 = struct.unpack(">I", struct.pack(">f", 45.0))[0]
        self.assertAlmostEqual(reg.parse_be_f32_from_u32(raw_45), 45.0, places=4)

        reg.validate_diag_payloads(
            {"active_locale": "zh_CN", "overlay_text_count": 3, "iso_loaded": True},
            {"sample_rate_hz": 32000, "muted": False},
            expect_iso_loaded=True,
        )
        with self.assertRaises(RuntimeError):
            reg.validate_diag_payloads(
                {"active_locale": "zh_CN", "overlay_text_count": 3, "iso_loaded": False},
                {"sample_rate_hz": 32000, "muted": False},
                expect_iso_loaded=True,
            )

    def test_mock_mcp_stdio_stage1_progression_all_aspects(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            tmp_dir = Path(tmp)
            mock_py = tmp_dir / "mock_mcp_server.py"
            mock_py.write_text(MOCK_SERVER_SCRIPT, encoding="utf-8")

            for aspect in ("4:3", "16:9", "21:9"):
                out_dir = tmp_dir / f"out_{aspect.replace(':', 'x')}"
                out_dir.mkdir(parents=True, exist_ok=True)
                client = PythonMockMcpClient(mock_py, extra_args=["--aspect", aspect])
                try:
                    handshake = reg.verify_handshake(client)
                    self.assertGreaterEqual(handshake["tool_count"], len(reg.REQUIRED_MCP_TOOLS))
                    stage1 = reg.run_stage1_vfx_progression(
                        client,
                        out_dir,
                        handshake,
                        aspect=aspect,
                        max_insns_per_frame=100000,
                    )
                    self.assertTrue(stage1["reached_difficulty_0x06"])
                    self.assertTrue(stage1["frame_counter_advanced"])
                    self.assertEqual(stage1["vfx_probes"]["slow"]["vfx_active_bitmask"], 0x01)
                    self.assertEqual(stage1["vfx_probes"]["mach"]["vfx_active_bitmask"], 0x02)
                    self.assertEqual(stage1["vfx_probes"]["zoom"]["vfx_active_bitmask"], 0x04)
                    self.assertTrue(stage1["ortho_bounds_check"]["ok"])
                finally:
                    client.close()


if __name__ == "__main__":
    unittest.main()

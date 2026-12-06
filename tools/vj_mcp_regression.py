#!/usr/bin/env python3
"""
End-to-end automated regression script for Viewtiful Joe WinPort (`vj_port --mcp-stdio`).

Modes:
  1. Without --iso (or when ISO path does not exist):
     - Runs `<port-exe> --smoke-test --headless` (plus optional `--backend` / `--aspect`)
     - Launches `<port-exe> --mcp-stdio` and verifies JSON-RPC 2.0 `initialize`,
       `notifications/initialized`, `ping`, `tools/list` (including `read_be_range`,
       `l10n_diag`, `audio_diag`), and read-only no-ISO diagnostic payloads.
  2. With --iso <path> (default Title Screen regression):
     - Launches `<port-exe> --mcp-stdio`
     - Executes `initialize` -> `tools/list` -> `boot` -> `iso_info` -> `fst_list`
     - Validates `read_be_range`, `l10n_diag`, and `audio_diag`
     - Steps frames to progressive-scan prompt (`step_frames`), captures `pre_a.bmp`
     - Injects GameCube A button (`buttons=0x0100`) to confirm/advance past prompt,
       advances to Title Screen (`0x05000000`), validates `gx_diag` / `l10n_diag` /
       `audio_diag` / `framebuffer_info` / screenshot `post_a.bmp`, and writes `manifest.json`.
  3. With --iso <path> --stage1-vfx [--backend vulkan|d3d11] [--aspect 4:3|16:9|21:9]:
     - Continues from Title Screen (`0x05000000`) -> Difficulty Select (`0x06xxxxxx`) ->
       Stage 1 theater intro -> live 3D gameplay scene.
     - Periodically verifies `g_sys+0xB4` frame counter progression, `g_sys+0x1B8C`
       `camera_fovy_deg`, `g_sys+0xAB8` VFX bitmask under SLOW/MACH/ZOOM pad injections,
       optional `runtime_diag` telemetry, and symmetric `gx_diag` ortho bounds for `--aspect`.
"""
from __future__ import annotations

import argparse
from collections import deque
import json
import math
from queue import Empty, Queue
import struct
import subprocess
import sys
from threading import Thread
from pathlib import Path
from typing import Any

REQUIRED_MCP_TOOLS = {
    "boot",
    "reset",
    "step_frames",
    "inject_pad",
    "framebuffer_info",
    "screenshot",
    "read_be_u32",
    "write_be_u32",
    "read_be_range",
    "read_regs",
    "gx_diag",
    "l10n_diag",
    "audio_diag",
    "iso_info",
    "fst_list",
}

# Verified GVFJ08 Rev 0 globals & g_sys offsets (re_data/re_anchors_phase4_gameplay.json)
G_SYS_PTR_ADDR = 0x80338F90
G_TITLE_CTX_ADDR = 0x8030C9A0
G_SYS_OFF_FRAME_COUNTER = 0x00B4
G_SYS_OFF_DIFFICULTY_UNLOCK = 0x00D4
G_SYS_OFF_VFX_BITMASK = 0x0AB8
G_SYS_OFF_CAMERA_FOVY = 0x1B8C

MEM1_BASE = 0x80000000
MEM1_LIMIT = 0x81800000

PAD_BTN_A = 0x0100
PAD_BTN_START = 0x1000
PAD_BTN_L_SLOW = 0x0040
PAD_BTN_R_MACH = 0x0020
PAD_BTN_Z_ZOOM = 0x0010


def parse_be_f32_from_u32(raw_u32: int) -> float:
    return float(struct.unpack(">f", struct.pack(">I", raw_u32 & 0xFFFFFFFF))[0])


def expected_ortho_bounds_for_aspect(aspect: str) -> tuple[float, float]:
    if aspect == "16:9":
        ratio = 16.0 / 9.0
    elif aspect == "21:9":
        ratio = 21.0 / 9.0
    else:
        ratio = 4.0 / 3.0
    expanded_w = 480.0 * ratio
    pad_x = (expanded_w - 640.0) * 0.5
    return (-pad_x, 640.0 + pad_x)


def validate_ortho_bounds_for_aspect(
    gx_diag: dict[str, Any],
    aspect: str,
    *,
    tolerance: float = 1.5,
) -> dict[str, Any]:
    exp_left, exp_right = expected_ortho_bounds_for_aspect(aspect)
    got_left = float(gx_diag.get("ortho_left", 0.0))
    got_right = float(gx_diag.get("ortho_right", 640.0))
    if abs(got_left - exp_left) > tolerance or abs(got_right - exp_right) > tolerance:
        raise RuntimeError(
            f"gx_diag ortho bounds mismatch for aspect={aspect}: "
            f"expected ({exp_left:.2f}, {exp_right:.2f}), got ({got_left:.2f}, {got_right:.2f})"
        )
    return {
        "aspect": aspect,
        "expected_ortho_left": round(exp_left, 4),
        "expected_ortho_right": round(exp_right, 4),
        "actual_ortho_left": got_left,
        "actual_ortho_right": got_right,
        "ok": True,
    }


def _hex32(addr: int) -> str:
    return f"0x{addr & 0xFFFFFFFF:08X}"


class McpStdioClient:
    def __init__(
        self, port_exe: Path, extra_args: list[str] | None = None, *, timeout: float = 60.0,
    ) -> None:
        cmd = [str(port_exe), "--mcp-stdio"]
        if extra_args:
            cmd.extend(extra_args)
        self.proc = subprocess.Popen(
            cmd,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            encoding="utf-8",
            errors="replace",
            bufsize=1,
        )
        self._start_readers(timeout)

    def _start_readers(self, timeout: float) -> None:
        self._next_id = 1
        self._timeout = timeout
        self._responses: Queue[str] = Queue()
        self._stderr_tail: deque[str] = deque(maxlen=12)
        self._readers = [
            Thread(target=self._read_responses, daemon=True),
            Thread(target=self._drain_stderr, daemon=True),
        ]
        for reader in self._readers:
            reader.start()

    def _read_responses(self) -> None:
        assert self.proc.stdout is not None
        try:
            for line in self.proc.stdout:
                self._responses.put(line)
        finally:
            self._responses.put("")

    def _drain_stderr(self) -> None:
        assert self.proc.stderr is not None
        for line in self.proc.stderr:
            self._stderr_tail.append(line)

    def request(self, method: str, params: dict[str, Any] | None = None) -> dict[str, Any]:
        assert self.proc.stdin is not None and self.proc.stdout is not None
        req_id = self._next_id
        self._next_id += 1
        payload: dict[str, Any] = {"jsonrpc": "2.0", "id": req_id, "method": method}
        if params is not None:
            payload["params"] = params
        self.proc.stdin.write(json.dumps(payload, ensure_ascii=False) + "\n")
        self.proc.stdin.flush()

        try:
            line = self._responses.get(timeout=self._timeout)
        except Empty as exc:
            raise RuntimeError(f"MCP request '{method}' timed out after {self._timeout:g}s") from exc
        if not line:
            raise RuntimeError(f"MCP server closed stdout on '{method}'. stderr={''.join(self._stderr_tail.copy())}")
        resp = json.loads(line)
        if resp.get("id") != req_id:
            raise RuntimeError(f"Unexpected MCP response ID for '{method}': {resp.get('id')!r}")
        if "error" in resp:
            raise RuntimeError(f"MCP error on '{method}': {resp['error']}")
        return resp

    def notify(self, method: str, params: dict[str, Any] | None = None) -> None:
        assert self.proc.stdin is not None
        payload: dict[str, Any] = {"jsonrpc": "2.0", "method": method}
        if params is not None:
            payload["params"] = params
        self.proc.stdin.write(json.dumps(payload, ensure_ascii=False) + "\n")
        self.proc.stdin.flush()

    def call_tool(self, name: str, arguments: dict[str, Any] | None = None) -> dict[str, Any]:
        resp = self.request("tools/call", {"name": name, "arguments": arguments or {}})
        result = resp.get("result", {})
        if result.get("isError"):
            raise RuntimeError(f"Tool '{name}' returned error: {result}")
        structured = result.get("structuredContent")
        if isinstance(structured, dict):
            return structured
        content = result.get("content", [])
        if content and isinstance(content[0], dict) and "text" in content[0]:
            return json.loads(content[0]["text"])
        return result

    def close(self) -> None:
        if self.proc.stdin:
            try:
                self.proc.stdin.close()
            except OSError:
                pass
        try:
            self.proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            self.proc.wait(timeout=5)
        for reader in self._readers:
            reader.join(timeout=1)
        for stream in (self.proc.stdout, self.proc.stderr):
            if stream is not None:
                stream.close()


def validate_diag_payloads(
    l10n_diag: dict[str, Any],
    audio_diag: dict[str, Any],
    *,
    expect_iso_loaded: bool,
) -> None:
    if not isinstance(l10n_diag.get("active_locale"), str) or not l10n_diag["active_locale"]:
        raise RuntimeError(f"l10n_diag missing active_locale: {l10n_diag}")
    if not isinstance(l10n_diag.get("overlay_text_count"), int):
        raise RuntimeError(f"l10n_diag missing overlay_text_count: {l10n_diag}")
    if bool(l10n_diag.get("iso_loaded")) != expect_iso_loaded:
        raise RuntimeError(
            f"l10n_diag iso_loaded mismatch (expected {expect_iso_loaded}): {l10n_diag}"
        )
    if not isinstance(audio_diag.get("sample_rate_hz"), int) or audio_diag["sample_rate_hz"] <= 0:
        raise RuntimeError(f"audio_diag invalid sample_rate_hz: {audio_diag}")
    if not isinstance(audio_diag.get("muted"), bool):
        raise RuntimeError(f"audio_diag missing muted bool: {audio_diag}")


def verify_handshake(client: McpStdioClient) -> dict[str, Any]:
    init_resp = client.request(
        "initialize",
        {
            "protocolVersion": "2025-03-26",
            "capabilities": {},
            "clientInfo": {"name": "vj-mcp-regression", "version": "1.2.0"},
        },
    )
    client.notify("notifications/initialized")
    client.request("ping")

    tools_resp = client.request("tools/list")
    tools = tools_resp.get("result", {}).get("tools", [])
    tool_names = {t.get("name") for t in tools if isinstance(t, dict)}
    missing = sorted(REQUIRED_MCP_TOOLS - tool_names)
    if missing:
        raise RuntimeError(f"Missing expected MCP tools: {missing}")

    return {
        "server_info": init_resp.get("result", {}).get("serverInfo", {}),
        "protocol_version": init_resp.get("result", {}).get("protocolVersion", ""),
        "tool_count": len(tool_names),
        "tools": sorted(n for n in tool_names if isinstance(n, str)),
    }


def _read_u32_val(client: McpStdioClient, addr: int) -> int:
    res = client.call_tool("read_be_u32", {"address": _hex32(addr)})
    if not res.get("ok"):
        raise RuntimeError(f"read_be_u32({_hex32(addr)}) failed: {res}")
    if isinstance(res.get("value"), int):
        return int(res["value"]) & 0xFFFFFFFF
    return int(str(res.get("value_hex", "0x0")), 16) & 0xFFFFFFFF


def probe_gsys_telemetry(client: McpStdioClient) -> dict[str, Any]:
    g_sys_ptr = _read_u32_val(client, G_SYS_PTR_ADDR)
    telemetry: dict[str, Any] = {
        "g_sys_ptr": _hex32(g_sys_ptr),
        "g_sys_valid": False,
        "main_loop_frame_counter": None,
        "difficulty_unlock_flags": None,
        "vfx_active_bitmask": None,
        "camera_fovy_deg": None,
    }
    if MEM1_BASE <= g_sys_ptr < (MEM1_LIMIT - 0x2000):
        telemetry["g_sys_valid"] = True
        telemetry["main_loop_frame_counter"] = _read_u32_val(client, g_sys_ptr + G_SYS_OFF_FRAME_COUNTER)
        telemetry["difficulty_unlock_flags"] = _read_u32_val(client, g_sys_ptr + G_SYS_OFF_DIFFICULTY_UNLOCK)
        telemetry["vfx_active_bitmask"] = _read_u32_val(client, g_sys_ptr + G_SYS_OFF_VFX_BITMASK)
        raw_fovy = _read_u32_val(client, g_sys_ptr + G_SYS_OFF_CAMERA_FOVY)
        fovy = parse_be_f32_from_u32(raw_fovy)
        telemetry["camera_fovy_deg"] = round(fovy, 4) if math.isfinite(fovy) else None
    return telemetry


def _pulse_button(client: McpStdioClient, buttons: int, hold_frames: int = 4, budget: int = 2000000) -> None:
    client.call_tool("inject_pad", {"port": 0, "buttons": buttons})
    client.call_tool("step_frames", {"frames": hold_frames, "max_insns_per_frame": budget})
    client.call_tool("inject_pad", {"port": 0, "buttons": 0})


def run_stage1_vfx_progression(
    client: McpStdioClient,
    out_dir: Path,
    handshake: dict[str, Any],
    *,
    aspect: str,
    max_insns_per_frame: int = 2000000,
) -> dict[str, Any]:
    """
    Phase 4 Stage 1 + VFX progression:
      0x05000000 (Title) -> 0x06xxxxxx (Difficulty Select) -> Stage 1 theater intro -> Live 3D VFX checks.
    """
    has_runtime_diag = "runtime_diag" in set(handshake.get("tools", []))
    samples: list[dict[str, Any]] = []

    def record_sample(stage_label: str) -> dict[str, Any]:
        tel = probe_gsys_telemetry(client)
        entry: dict[str, Any] = {
            "stage": stage_label,
            "g_title_ctx_u32": _hex32(_read_u32_val(client, G_TITLE_CTX_ADDR)),
            "g_sys": tel,
        }
        if has_runtime_diag:
            entry["runtime_diag"] = client.call_tool("runtime_diag")
        samples.append(entry)
        return entry

    # Step 1: From Title Screen (0x05000000) press A on NEW GAME -> Difficulty Select (0x06xxxxxx)
    record_sample("title_before_new_game")
    _pulse_button(client, PAD_BTN_A, hold_frames=4, budget=max_insns_per_frame)

    reached_difficulty = False
    for _ in range(10):
        client.call_tool("step_frames", {"frames": 15, "max_insns_per_frame": max_insns_per_frame})
        ctx_u32 = _read_u32_val(client, G_TITLE_CTX_ADDR)
        if ((ctx_u32 >> 24) & 0xFF) == 0x06:
            reached_difficulty = True
            break

    difficulty_bmp = out_dir / "stage1_difficulty.bmp"
    shot_diff = client.call_tool("screenshot", {"path": str(difficulty_bmp)})
    if not difficulty_bmp.is_file() or difficulty_bmp.stat().st_size == 0:
        raise RuntimeError(f"Missing or empty difficulty screenshot: {difficulty_bmp}")
    record_sample("difficulty_select")

    # Step 2: Confirm Difficulty with A -> advance through Stage 1 theater intro into live 3D scene
    _pulse_button(client, PAD_BTN_A, hold_frames=4, budget=max_insns_per_frame)
    for idx in range(4):
        client.call_tool("step_frames", {"frames": 25, "max_insns_per_frame": max_insns_per_frame})
        record_sample(f"stage1_intro_step_{idx + 1}")
        _pulse_button(client, PAD_BTN_START if (idx % 2 == 0) else PAD_BTN_A, hold_frames=3, budget=max_insns_per_frame)

    live_bmp = out_dir / "stage1_live_3d.bmp"
    shot_live = client.call_tool("screenshot", {"path": str(live_bmp)})
    if not live_bmp.is_file() or live_bmp.stat().st_size == 0:
        raise RuntimeError(f"Missing or empty Stage 1 live screenshot: {live_bmp}")
    record_sample("stage1_live_3d")

    # Step 3: Exercise SLOW (L), MACH (R), ZOOM (Z) VFX buttons and sample g_sys+0xAB8
    vfx_probes: dict[str, Any] = {}
    for vfx_name, btn_mask in (
        ("slow", PAD_BTN_L_SLOW),
        ("mach", PAD_BTN_R_MACH),
        ("zoom", PAD_BTN_Z_ZOOM),
    ):
        client.call_tool("inject_pad", {"port": 0, "buttons": btn_mask})
        client.call_tool("step_frames", {"frames": 8, "max_insns_per_frame": max_insns_per_frame})
        tel = probe_gsys_telemetry(client)
        bmp_path = out_dir / f"stage1_vfx_{vfx_name}.bmp"
        shot = client.call_tool("screenshot", {"path": str(bmp_path)})
        if not bmp_path.is_file() or bmp_path.stat().st_size == 0:
            raise RuntimeError(f"Missing or empty VFX screenshot: {bmp_path}")
        client.call_tool("inject_pad", {"port": 0, "buttons": 0})
        client.call_tool("step_frames", {"frames": 4, "max_insns_per_frame": max_insns_per_frame})
        vfx_probes[vfx_name] = {
            "button_mask": _hex32(btn_mask),
            "vfx_active_bitmask": tel.get("vfx_active_bitmask"),
            "camera_fovy_deg": tel.get("camera_fovy_deg"),
            "main_loop_frame_counter": tel.get("main_loop_frame_counter"),
            "screenshot": shot,
        }

    # Verify g_sys+0xB4 monotonic frame progression across valid samples
    frame_counters = [
        int(s["g_sys"]["main_loop_frame_counter"])
        for s in samples
        if s["g_sys"].get("g_sys_valid") and isinstance(s["g_sys"].get("main_loop_frame_counter"), int)
    ]
    frame_advanced = len(frame_counters) >= 2 and frame_counters[-1] > frame_counters[0]
    if len(frame_counters) >= 2 and not frame_advanced:
        raise RuntimeError(
            f"g_sys+0xB4 main_loop_frame_counter did not advance during Stage 1 progression: {frame_counters}"
        )

    # Verify camera_fovy_deg sanity if present and non-zero
    fovy_values = [
        float(s["g_sys"]["camera_fovy_deg"])
        for s in samples
        if s["g_sys"].get("g_sys_valid")
        and isinstance(s["g_sys"].get("camera_fovy_deg"), (int, float))
        and float(s["g_sys"]["camera_fovy_deg"]) > 0.0
    ]
    for fovy in fovy_values:
        if not (5.0 <= fovy <= 150.0):
            raise RuntimeError(f"g_sys+0x1B8C camera_fovy_deg out of plausible 3D range: {fovy}")

    gx_stage1 = client.call_tool("gx_diag")
    ortho_check: dict[str, Any] | None = None
    if aspect:
        ortho_check = validate_ortho_bounds_for_aspect(gx_stage1, aspect)

    return {
        "reached_difficulty_0x06": reached_difficulty,
        "difficulty_screenshot": shot_diff,
        "live_3d_screenshot": shot_live,
        "frame_counters_observed": frame_counters,
        "frame_counter_advanced": frame_advanced,
        "camera_fovy_samples_deg": fovy_values,
        "vfx_probes": vfx_probes,
        "gx_diag_stage1": gx_stage1,
        "ortho_bounds_check": ortho_check,
        "telemetry_samples": samples,
    }


def _build_port_extra_args(backend: str, aspect: str) -> list[str]:
    extra: list[str] = []
    if backend:
        extra.extend(["--backend", backend])
    if aspect:
        extra.extend(["--aspect", aspect])
    return extra


def run_regression(
    port_exe: Path,
    iso_path: Path | None,
    out_dir: Path,
    frames_boot: int,
    frames_post_a: int,
    *,
    stage1_vfx: bool = False,
    backend: str = "",
    aspect: str = "",
) -> dict[str, Any]:
    out_dir.mkdir(parents=True, exist_ok=True)
    has_iso = iso_path is not None and iso_path.exists()
    extra_args = _build_port_extra_args(backend, aspect)

    smoke_report: str | None = None
    if not has_iso:
        smoke = subprocess.run(
            [str(port_exe), "--smoke-test", "--headless", *extra_args],
            capture_output=True,
            text=True,
            encoding="utf-8",
            check=False,
        )
        if smoke.returncode != 0:
            raise RuntimeError(
                f"--smoke-test --headless failed ({smoke.returncode}): {smoke.stderr or smoke.stdout}"
            )
        smoke_report = smoke.stdout.strip()

    client = McpStdioClient(port_exe, extra_args=extra_args)
    try:
        handshake = verify_handshake(client)
        mode_name = "no_iso_handshake_only"
        if has_iso:
            mode_name = "stage1_vfx_regression" if stage1_vfx else "full_iso_regression"

        manifest: dict[str, Any] = {
            "mode": mode_name,
            "port_exe": str(port_exe),
            "backend": backend or "default",
            "aspect": aspect or "default",
            "stage1_vfx_enabled": stage1_vfx,
            "handshake": handshake,
            "smoke_test_output": smoke_report,
        }

        if not has_iso:
            no_iso_info = client.call_tool("iso_info")
            no_iso_fb = client.call_tool("framebuffer_info")
            no_iso_gx = client.call_tool("gx_diag")
            no_iso_l10n = client.call_tool("l10n_diag")
            no_iso_audio = client.call_tool("audio_diag")
            validate_diag_payloads(no_iso_l10n, no_iso_audio, expect_iso_loaded=False)
            ortho_check = validate_ortho_bounds_for_aspect(no_iso_gx, aspect) if aspect else None
            manifest["no_iso_diagnostics"] = {
                "iso_info": no_iso_info,
                "framebuffer_info": no_iso_fb,
                "gx_diag": no_iso_gx,
                "l10n_diag": no_iso_l10n,
                "audio_diag": no_iso_audio,
                "ortho_bounds_check": ortho_check,
            }
        elif iso_path is not None:
            boot_res = client.call_tool("boot", {"iso_path": str(iso_path)})
            if not boot_res.get("ok"):
                raise RuntimeError(f"boot failed: {boot_res}")
            iso_info = client.call_tool("iso_info")
            fst_res = client.call_tool("fst_list", {"filter": "", "limit": 20})
            mem_hdr = client.call_tool("read_be_range", {"address": "0x80000000", "length": 32})
            if not mem_hdr.get("ok") or len(str(mem_hdr.get("hex", ""))) != 64:
                raise RuntimeError(f"read_be_range header probe failed: {mem_hdr}")

            step_pre = client.call_tool(
                "step_frames", {"frames": frames_boot, "max_insns_per_frame": 300000}
            )
            pre_bmp = out_dir / "pre_a.bmp"
            shot_pre = client.call_tool("screenshot", {"path": str(pre_bmp)})
            if not pre_bmp.is_file() or pre_bmp.stat().st_size == 0:
                raise RuntimeError(f"Missing or empty pre-A screenshot: {pre_bmp}")

            # Inject GameCube A button (0x0100) for Progressive Scan prompt -> confirm screen -> A2 -> Title
            client.call_tool("inject_pad", {"port": 0, "buttons": PAD_BTN_A})
            client.call_tool("step_frames", {"frames": 4, "max_insns_per_frame": 300000})
            client.call_tool("inject_pad", {"port": 0, "buttons": 0})
            client.call_tool("step_frames", {"frames": 125, "max_insns_per_frame": 300000})
            client.call_tool("inject_pad", {"port": 0, "buttons": PAD_BTN_A})
            client.call_tool("step_frames", {"frames": 4, "max_insns_per_frame": 300000})
            client.call_tool("inject_pad", {"port": 0, "buttons": 0})
            step_post = client.call_tool(
                "step_frames", {"frames": frames_post_a, "max_insns_per_frame": 2000000}
            )
            # Advance past card/title00/title.h4m to Title Screen (g_ctx=0x05000000)
            for _ in range(12):
                ctx_val = client.call_tool("read_be_u32", {"address": _hex32(G_TITLE_CTX_ADDR)}).get("value_hex")
                if ctx_val == "0x05000000":
                    break
                st_title = client.call_tool("step_frames", {"frames": 25, "max_insns_per_frame": 2000000})
                summary_str = st_title.get("summary", "")
                if "dvd_reads=" in summary_str and int(summary_str.split("dvd_reads=")[1].split(" ")[0]) >= 16:
                    client.call_tool("inject_pad", {"port": 0, "buttons": PAD_BTN_START})
                    client.call_tool("step_frames", {"frames": 4, "max_insns_per_frame": 2000000})
                    client.call_tool("inject_pad", {"port": 0, "buttons": 0})

            post_bmp = out_dir / "post_a.bmp"
            shot_post = client.call_tool("screenshot", {"path": str(post_bmp)})
            if not post_bmp.is_file() or post_bmp.stat().st_size == 0:
                raise RuntimeError(f"Missing or empty post-A screenshot: {post_bmp}")

            fb_info = client.call_tool("framebuffer_info")
            gx_diag = client.call_tool("gx_diag")
            l10n_diag = client.call_tool("l10n_diag")
            audio_diag = client.call_tool("audio_diag")
            validate_diag_payloads(l10n_diag, audio_diag, expect_iso_loaded=True)
            ortho_check = validate_ortho_bounds_for_aspect(gx_diag, aspect) if aspect else None

            manifest.update(
                {
                    "iso_info": iso_info,
                    "fst_sample_count": fst_res.get("count", 0),
                    "mem_header_probe": mem_hdr,
                    "step_pre_a": step_pre,
                    "step_post_a": step_post,
                    "screenshot_pre_a": shot_pre,
                    "screenshot_post_a": shot_post,
                    "framebuffer_info": fb_info,
                    "gx_diag": gx_diag,
                    "ortho_bounds_check": ortho_check,
                    "l10n_diag": l10n_diag,
                    "audio_diag": audio_diag,
                }
            )

            if stage1_vfx:
                manifest["stage1_vfx"] = run_stage1_vfx_progression(
                    client,
                    out_dir,
                    handshake,
                    aspect=aspect,
                )

        manifest_path = out_dir / "manifest.json"
        manifest_path.write_text(json.dumps(manifest, indent=2, ensure_ascii=False), encoding="utf-8")
        return manifest
    finally:
        client.close()


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Automated --mcp-stdio regression runner for Viewtiful Joe WinPort"
    )
    parser.add_argument(
        "--port-exe",
        default="build/src/runtime/Release/vj_port.exe",
        help="Path to vj_port executable",
    )
    parser.add_argument(
        "--iso",
        default="",
        help="Optional path to user-provided legal GVFJ08/GVFE08/GVFP08 ISO/GCM or extracted dir",
    )
    parser.add_argument(
        "--out-dir",
        default="build/mcp_regression",
        help="Output directory for regression manifest and screenshots",
    )
    parser.add_argument("--frames-boot", type=int, default=12, help="Frames to step before A-press")
    parser.add_argument("--frames-post-a", type=int, default=20, help="Frames to step after A-press")
    parser.add_argument(
        "--stage1-vfx",
        action="store_true",
        help="Advance past Title Screen (0x05000000) -> Difficulty (0x06xxxxxx) -> Stage 1 3D VFX checks",
    )
    parser.add_argument(
        "--backend",
        choices=["", "vulkan", "d3d11"],
        default="",
        help="Optional graphics backend override passed to vj_port (vulkan or d3d11)",
    )
    parser.add_argument(
        "--aspect",
        choices=["", "4:3", "16:9", "21:9"],
        default="",
        help="Optional aspect ratio passed to vj_port and validated against gx_diag ortho bounds",
    )
    args = parser.parse_args(argv)

    port_exe = Path(args.port_exe)
    if not port_exe.is_file():
        print(f"[ERROR] --port-exe not found: {port_exe}", file=sys.stderr)
        return 2

    iso_path = Path(args.iso) if args.iso else None
    manifest = run_regression(
        port_exe=port_exe,
        iso_path=iso_path,
        out_dir=Path(args.out_dir),
        frames_boot=max(1, args.frames_boot),
        frames_post_a=max(1, args.frames_post_a),
        stage1_vfx=bool(args.stage1_vfx),
        backend=args.backend,
        aspect=args.aspect,
    )
    print(json.dumps({"ok": True, "mode": manifest["mode"], "out_dir": args.out_dir}))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

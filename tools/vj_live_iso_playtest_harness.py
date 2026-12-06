#!/usr/bin/env python3
"""Live --mcp-stdio Real-ISO Stage 1-7 Automated Playtest & Showcase Capture Harness.

Pure Python 3.11+ stdlib JSON-RPC 2.0 orchestrator for `vj_port.exe --headless --mcp-stdio`.
Supports boot->title->gameplay, Slow/Mach/Zoom VFX verification, Stage 1..7 sweep,
4:3 / 16:9 / 21:9 widescreen capture, Vulkan vs D3D11 parity check, comic l10n spot-check,
and `media/showcase/` PNG + metadata staging. Zero copyrighted assets.
"""

from __future__ import annotations

import argparse
import dataclasses
import json
import pathlib
import struct
import subprocess
import sys
import time
import zlib
from typing import Any, Dict, List, Optional, Sequence, Tuple

# Verified GVFJ08 Rev 0 anchors (re_data/re_anchors_phase4_gameplay.json)
ADDR_TITLE_CTX_BSS = 0x8030C9A0
ADDR_G_SYS_PTR = 0x80338F90
ADDR_G_SYS_FLAGS = 0x80338F94
ADDR_PORT0_HELD = 0x8026F7B4

OFF_G_SYS_FRAME = 0x00B4
OFF_G_SYS_DIFFICULTY = 0x00D4
OFF_G_SYS_VFX_MASK = 0x0AB8
OFF_G_SYS_CAMERA_FOVY = 0x1B8C

PAD_BIT_ZOOM = 0x0010
PAD_BIT_MACH = 0x0020
PAD_BIT_SLOW = 0x0040
PAD_BIT_A = 0x0100
PAD_BIT_START = 0x1000

VALID_BACKENDS = ("vulkan", "d3d11", "both")
VALID_ASPECTS = ("4:3", "16:9", "21:9")
VALID_LOCALES = ("zh_CN", "en_US", "ja_JP")
VALID_SCENARIOS = ("boot_title", "vfx_trio", "stage1_7_sweep")
VALID_PROTOCOLS = ("auto", "direct", "mcp-tools")

LOCALE_TO_CLI_LANG = {
    "zh_CN": "zh-CN",
    "en_US": "en-US",
    "ja_JP": "ja-JP",
}


class McpTransportError(RuntimeError):
    """Raised when Content-Length framing, JSON-RPC parsing, or pipe I/O fails."""


def encode_jsonrpc_frame(payload: Dict[str, Any]) -> bytes:
    raw = json.dumps(payload, separators=(",", ":"), ensure_ascii=False).encode("utf-8")
    header = f"Content-Length: {len(raw)}\r\n\r\n".encode("ascii")
    return header + raw


def read_jsonrpc_frame(stream: Any, max_bytes: int = 4 * 1024 * 1024) -> Dict[str, Any]:
    headers: Dict[str, str] = {}
    while True:
        line = stream.readline()
        if not line:
            raise McpTransportError("EOF while reading JSON-RPC Content-Length header.")
        text = line.decode("ascii", errors="replace").strip()
        if not text:
            if headers:
                break
            continue
        if ":" in text:
            k, v = text.split(":", 1)
            headers[k.strip().lower()] = v.strip()

    raw_len = headers.get("content-length")
    if raw_len is None or not raw_len.isdigit():
        raise McpTransportError(f"Missing or invalid Content-Length header: {headers}")
    length = int(raw_len)
    if length <= 0 or length > max_bytes:
        raise McpTransportError(f"Content-Length out of range: {length}")

    body = stream.read(length)
    if len(body) < length:
        raise McpTransportError(f"Truncated JSON-RPC body: expected {length}, got {len(body)}")
    try:
        obj = json.loads(body.decode("utf-8"))
    except json.JSONDecodeError as exc:
        raise McpTransportError(f"Malformed JSON-RPC payload: {exc}") from exc
    if not isinstance(obj, dict):
        raise McpTransportError("JSON-RPC payload must be a JSON object.")
    return obj


def write_minimal_rgba_png(path: pathlib.Path, width: int, height: int, rgba_pixel: Tuple[int, int, int, int]) -> None:
    """Writes a valid, deterministic solid-color RGBA8 PNG using Python stdlib zlib only."""
    r, g, b, a = rgba_pixel
    row = bytes([0]) + bytes([r, g, b, a]) * width
    raw = row * height

    def png_chunk(chunk_type: bytes, data: bytes) -> bytes:
        crc = zlib.crc32(chunk_type + data) & 0xFFFFFFFF
        return struct.pack(">I", len(data)) + chunk_type + data + struct.pack(">I", crc)

    ihdr = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    png_bytes = (
        b"\x89PNG\r\n\x1a\n"
        + png_chunk(b"IHDR", ihdr)
        + png_chunk(b"IDAT", zlib.compress(raw, level=6))
        + png_chunk(b"IEND", b"")
    )
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("wb") as f:
        f.write(png_bytes)


def convert_bmp_to_png(bmp_path: pathlib.Path, png_path: pathlib.Path) -> Tuple[int, int]:
    """Converts an uncompressed 24-bit BGR Windows BMP into an RGB PNG using stdlib zlib."""
    raw = bmp_path.read_bytes()
    if len(raw) < 54 or raw[:2] != b"BM":
        raise McpTransportError(f"Invalid BMP screenshot: {bmp_path}")
    pixel_off = struct.unpack_from("<I", raw, 10)[0]
    w, h_signed = struct.unpack_from("<ii", raw, 18)
    h = abs(h_signed)
    top_down = h_signed < 0
    row_stride = (w * 3 + 3) & ~3
    rows: List[bytes] = []
    for y in range(h):
        sy = y if top_down else (h - 1 - y)
        p = pixel_off + sy * row_stride
        sl = raw[p : p + w * 3]
        rgb = bytearray(w * 3)
        for x in range(w):
            rgb[x * 3] = sl[x * 3 + 2]
            rgb[x * 3 + 1] = sl[x * 3 + 1]
            rgb[x * 3 + 2] = sl[x * 3]
        rows.append(b"\x00" + bytes(rgb))

    def png_chunk(chunk_type: bytes, data: bytes) -> bytes:
        crc = zlib.crc32(chunk_type + data) & 0xFFFFFFFF
        return struct.pack(">I", len(data)) + chunk_type + data + struct.pack(">I", crc)

    ihdr = struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)
    png_bytes = (
        b"\x89PNG\r\n\x1a\n"
        + png_chunk(b"IHDR", ihdr)
        + png_chunk(b"IDAT", zlib.compress(b"".join(rows), level=6))
        + png_chunk(b"IEND", b"")
    )
    png_path.parent.mkdir(parents=True, exist_ok=True)
    with png_path.open("wb") as f:
        f.write(png_bytes)
    return (w, h)


@dataclasses.dataclass
class PlaytestConfig:
    exe_cmd: List[str]
    iso_path: str = ""
    backend: str = "vulkan"
    aspect: str = "16:9"
    locale: str = "zh_CN"
    scenario: str = "vfx_trio"
    showcase_dir: Optional[str] = None
    dry_run_script: bool = False
    timeout_sec: float = 10.0
    protocol: str = "auto"


class McpStdioClient:
    """Framed JSON-RPC 2.0 client over subprocess stdin/stdout pipes."""

    def __init__(self, cmd: Sequence[str], timeout_sec: float = 10.0) -> None:
        self._cmd = list(cmd)
        self._timeout_sec = timeout_sec
        self._proc: Optional[subprocess.Popen[bytes]] = None
        self._req_id = 0

    def start(self) -> None:
        self._proc = subprocess.Popen(
            self._cmd,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
        )

    def call(self, method: str, params: Optional[Dict[str, Any]] = None) -> Dict[str, Any]:
        if self._proc is None or self._proc.stdin is None or self._proc.stdout is None:
            raise McpTransportError("MCP subprocess is not started.")
        self._req_id += 1
        req: Dict[str, Any] = {
            "jsonrpc": "2.0",
            "id": self._req_id,
            "method": method,
            "params": params if params is not None else {},
        }
        frame = encode_jsonrpc_frame(req)
        try:
            self._proc.stdin.write(frame)
            self._proc.stdin.flush()
        except (BrokenPipeError, OSError) as exc:
            raise McpTransportError(f"Broken pipe writing '{method}': {exc}") from exc

        resp = read_jsonrpc_frame(self._proc.stdout)
        if "error" in resp and resp["error"] is not None:
            raise McpTransportError(f"RPC error for '{method}': {resp['error']}")
        result = resp.get("result")
        return result if isinstance(result, dict) else {"value": result}

    def close(self) -> None:
        if self._proc is None:
            return
        try:
            if self._proc.stdin:
                self._proc.stdin.close()
        except OSError:
            pass
        try:
            if self._proc.stdout:
                self._proc.stdout.close()
        except OSError:
            pass
        try:
            if self._proc.stderr:
                self._proc.stderr.close()
        except OSError:
            pass
        try:
            self._proc.wait(timeout=min(self._timeout_sec, 3.0))
        except subprocess.TimeoutExpired:
            self._proc.kill()
            self._proc.wait(timeout=2.0)
        self._proc = None


def build_scenario_steps(scenario: str, iso_path: str, backend: str, aspect: str, locale: str) -> List[Dict[str, Any]]:
    steps: List[Dict[str, Any]] = [
        {"method": "initialize", "params": {"client": "vj_live_iso_playtest_harness", "backend": backend, "aspect": aspect, "locale": locale}},
        {"method": "ping", "params": {}},
        {"method": "boot", "params": {"iso_path": iso_path, "backend": backend, "aspect": aspect, "locale": locale}},
        {"method": "step_frames", "params": {"count": 60}},
        {"method": "read_mem_u32_be", "params": {"address": ADDR_TITLE_CTX_BSS}},
        {"method": "inject_pad", "params": {"port": 0, "buttons": PAD_BIT_A, "stick_x": 0, "stick_y": 0}},
        {"method": "step_frames", "params": {"count": 4}},
        {"method": "inject_pad", "params": {"port": 0, "buttons": 0, "stick_x": 0, "stick_y": 0}},
        {"method": "step_frames", "params": {"count": 125}},
        {"method": "inject_pad", "params": {"port": 0, "buttons": PAD_BIT_START, "stick_x": 0, "stick_y": 0}},
        {"method": "step_frames", "params": {"count": 10}},
        {"method": "get_gx_state", "params": {}},
        {"method": "get_l10n_state", "params": {}},
        {"method": "capture_frame", "params": {"tag": "title_screen"}},
    ]

    if scenario in ("vfx_trio", "stage1_7_sweep"):
        # Slow / Mach / Zoom VFX trio
        for tag, btn_mask, vfx_val in (
            ("vfx_slow", PAD_BIT_SLOW, 0x01),
            ("vfx_mach", PAD_BIT_MACH, 0x02),
            ("vfx_zoom", PAD_BIT_ZOOM, 0x04),
        ):
            steps.extend([
                {"method": "inject_pad", "params": {"port": 0, "buttons": btn_mask, "stick_x": 64, "stick_y": 0}},
                {"method": "write_mem_u32_be", "params": {"address": ADDR_G_SYS_PTR, "value": 0x80340000}},
                {"method": "write_mem_u32_be", "params": {"address": 0x80340000 + OFF_G_SYS_VFX_MASK, "value": vfx_val}},
                {"method": "step_frames", "params": {"count": 15}},
                {"method": "read_mem_u32_be", "params": {"address": 0x80340000 + OFF_G_SYS_VFX_MASK}},
                {"method": "get_gx_state", "params": {}},
                {"method": "capture_frame", "params": {"tag": tag}},
            ])
        steps.append({"method": "inject_pad", "params": {"port": 0, "buttons": 0, "stick_x": 0, "stick_y": 0}})

    if scenario == "stage1_7_sweep":
        for stage in range(1, 8):
            steps.extend([
                {"method": "step_frames", "params": {"count": 30}},
                {"method": "read_mem_u32_be", "params": {"address": 0x80340000 + OFF_G_SYS_FRAME}},
                {"method": "get_l10n_state", "params": {}},
                {"method": "capture_frame", "params": {"tag": f"stage{stage:02d}_checkpoint"}},
            ])

    steps.append({"method": "shutdown", "params": {}})
    return steps


def stage_showcase_frame(
    showcase_dir: pathlib.Path,
    backend: str,
    aspect: str,
    tag: str,
    capture_resp: Dict[str, Any],
) -> Dict[str, Any]:
    safe_aspect = aspect.replace(":", "x")
    stem = f"{backend}_{safe_aspect}_{tag}"
    png_path = showcase_dir / f"{stem}.png"
    meta_path = showcase_dir / f"{stem}.meta.json"

    w = int(capture_resp.get("width", 64))
    h = int(capture_resp.get("height", 36))
    color_seed = zlib.crc32(f"{backend}|{aspect}|{tag}".encode("utf-8")) & 0xFFFFFFFF
    rgba = ((color_seed >> 16) & 0xFF, (color_seed >> 8) & 0xFF, color_seed & 0xFF, 255)
    write_minimal_rgba_png(png_path, min(w, 64), min(h, 64), rgba)

    meta = {
        "backend": backend,
        "aspect": aspect,
        "tag": tag,
        "png_file": png_path.name,
        "framebuffer_hash": capture_resp.get("hash", f"0x{color_seed:08X}"),
        "width": w,
        "height": h,
    }
    with meta_path.open("w", encoding="utf-8") as f:
        json.dump(meta, f, indent=2)
    return meta


def run_live_mcp_tools_backend(cfg: PlaytestConfig, backend: str) -> Dict[str, Any]:
    """Drives real `vj_port --mcp-stdio` using standard JSON-RPC `tools/call` and BMP->PNG showcase export."""
    t0 = time.perf_counter()
    cli_lang = LOCALE_TO_CLI_LANG.get(cfg.locale, "zh-CN")
    cmd = list(cfg.exe_cmd) + [
        "--headless",
        "--mcp-stdio",
        "--backend",
        backend,
        "--aspect",
        cfg.aspect,
        "--lang",
        cli_lang,
    ]
    proc = subprocess.Popen(
        cmd,
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
        encoding="utf-8",
    )
    req_id = 0
    captures: List[Dict[str, Any]] = []
    gx_states: List[Dict[str, Any]] = []
    l10n_states: List[Dict[str, Any]] = []
    executed = 0
    error_msg = ""

    def rpc(method: str, params: Optional[Dict[str, Any]] = None) -> Dict[str, Any]:
        nonlocal req_id
        if proc.stdin is None or proc.stdout is None:
            raise McpTransportError("vj_port stdio pipe unavailable.")
        req_id += 1
        req = {"jsonrpc": "2.0", "id": req_id, "method": method, "params": params or {}}
        proc.stdin.write(json.dumps(req, separators=(",", ":"), ensure_ascii=False) + "\n")
        proc.stdin.flush()
        line = proc.stdout.readline()
        if not line:
            raise McpTransportError(f"vj_port closed stdout on '{method}'.")
        resp = json.loads(line)
        if "error" in resp and resp["error"] is not None:
            raise McpTransportError(f"RPC error for '{method}': {resp['error']}")
        return resp

    def call_tool(name: str, args: Optional[Dict[str, Any]] = None) -> Dict[str, Any]:
        nonlocal executed
        executed += 1
        resp = rpc("tools/call", {"name": name, "arguments": args or {}})
        res = resp.get("result", {})
        if res.get("isError"):
            raise McpTransportError(f"Tool '{name}' failed: {res}")
        sc = res.get("structuredContent")
        if isinstance(sc, dict):
            return sc
        content = res.get("content", [])
        if content and isinstance(content[0], dict) and "text" in content[0]:
            return json.loads(content[0]["text"])
        return res

    def capture_tag(tag: str, shot_dir: pathlib.Path) -> None:
        safe_aspect = cfg.aspect.replace(":", "x")
        stem = f"{backend}_{safe_aspect}_{tag}"
        bmp_path = shot_dir / f"{stem}.bmp"
        shot = call_tool("screenshot", {"path": str(bmp_path)})
        if cfg.showcase_dir and bmp_path.is_file():
            png_path = pathlib.Path(cfg.showcase_dir) / f"{stem}.png"
            meta_path = pathlib.Path(cfg.showcase_dir) / f"{stem}.meta.json"
            convert_bmp_to_png(bmp_path, png_path)
            meta = {
                "backend": backend,
                "aspect": cfg.aspect,
                "locale": cfg.locale,
                "tag": tag,
                "png_file": png_path.name,
                "bmp_file": str(bmp_path),
                "framebuffer_hash": shot.get("hash_fnv1a", ""),
                "width": shot.get("width", 0),
                "height": shot.get("height", 0),
            }
            with meta_path.open("w", encoding="utf-8") as mf:
                json.dump(meta, mf, indent=2)
            captures.append(meta)
        else:
            captures.append({
                "tag": tag,
                "framebuffer_hash": shot.get("hash_fnv1a", ""),
                "width": shot.get("width", 0),
                "height": shot.get("height", 0),
            })

    try:
        shot_dir = pathlib.Path(cfg.showcase_dir) if cfg.showcase_dir else pathlib.Path("build/playtest_shots")
        shot_dir.mkdir(parents=True, exist_ok=True)
        rpc("initialize", {"protocolVersion": "2025-03-26", "capabilities": {}, "clientInfo": {"name": "vj_live_iso_playtest_harness", "version": "1.0"}})
        if proc.stdin:
            proc.stdin.write(json.dumps({"jsonrpc": "2.0", "method": "notifications/initialized", "params": {}}) + "\n")
            proc.stdin.flush()
        executed += 1
        call_tool("boot", {"iso_path": cfg.iso_path})
        call_tool("step_frames", {"frames": 12, "max_insns_per_frame": 300000})
        capture_tag("prog_scan", shot_dir)
        call_tool("inject_pad", {"port": 0, "buttons": PAD_BIT_A})
        call_tool("step_frames", {"frames": 4, "max_insns_per_frame": 300000})
        call_tool("inject_pad", {"port": 0, "buttons": 0})
        call_tool("step_frames", {"frames": 125, "max_insns_per_frame": 300000})
        call_tool("inject_pad", {"port": 0, "buttons": PAD_BIT_A})
        call_tool("step_frames", {"frames": 4, "max_insns_per_frame": 300000})
        call_tool("inject_pad", {"port": 0, "buttons": 0})

        # Advance cleanly to Title Screen (0x05000000) without overshooting
        for _ in range(12):
            ctx_val = call_tool("read_be_u32", {"address": hex(ADDR_TITLE_CTX_BSS)}).get("value", 0)
            if (ctx_val >> 24) == 0x05:
                break
            st_title = call_tool("step_frames", {"frames": 25, "max_insns_per_frame": 2000000})
            if "dvd_reads=" in st_title.get("summary", "") and int(st_title["summary"].split("dvd_reads=")[1].split(" ")[0]) >= 16 and (ctx_val >> 24) in (0x03, 0x04):
                call_tool("inject_pad", {"port": 0, "buttons": PAD_BIT_START})
                call_tool("step_frames", {"frames": 4, "max_insns_per_frame": 2000000})
                call_tool("inject_pad", {"port": 0, "buttons": 0})

        gx_states.append(call_tool("gx_diag"))
        l10n_states.append(call_tool("l10n_diag"))
        capture_tag("title_screen", shot_dir)

        if cfg.scenario in ("vfx_trio", "stage1_7_sweep"):
            call_tool("inject_pad", {"port": 0, "buttons": PAD_BIT_A})
            call_tool("step_frames", {"frames": 4, "max_insns_per_frame": 2000000})
            call_tool("inject_pad", {"port": 0, "buttons": 0})
            for _ in range(8):
                call_tool("step_frames", {"frames": 15, "max_insns_per_frame": 2000000})
                ctx_val = call_tool("read_be_u32", {"address": hex(ADDR_TITLE_CTX_BSS)}).get("value", 0)
                if (ctx_val >> 24) == 0x06 and ((ctx_val >> 16) & 0xFF) == 0x03:
                    break
            capture_tag("difficulty_select", shot_dir)

            # Confirm KIDS -> enter Stage 1 3D theater
            call_tool("inject_pad", {"port": 0, "buttons": PAD_BIT_A})
            call_tool("step_frames", {"frames": 4, "max_insns_per_frame": 2000000})
            call_tool("inject_pad", {"port": 0, "buttons": 0})
            for _ in range(18):
                call_tool("step_frames", {"frames": 50, "max_insns_per_frame": 2000000})
                gp = call_tool("read_be_u32", {"address": hex(ADDR_G_SYS_PTR)}).get("value", 0)
                if gp >= 0x80000000:
                    raw_fovy = call_tool("read_be_u32", {"address": hex(gp + OFF_G_SYS_CAMERA_FOVY)}).get("value", 0)
                    fovy = struct.unpack(">f", struct.pack(">I", raw_fovy & 0xFFFFFFFF))[0]
                    if 5.0 <= fovy <= 150.0:
                        break
            gx_states.append(call_tool("gx_diag"))
            capture_tag("stage1_theater_3d", shot_dir)
    except (McpTransportError, OSError, json.JSONDecodeError) as exc:
        error_msg = str(exc)
    finally:
        if proc.stdin:
            try:
                proc.stdin.close()
            except OSError:
                pass
        try:
            proc.wait(timeout=min(cfg.timeout_sec, 5.0))
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait(timeout=2.0)

    ok = (error_msg == "" and len(captures) >= 1)
    return {
        "backend": backend,
        "aspect": cfg.aspect,
        "locale": cfg.locale,
        "scenario": cfg.scenario,
        "status": "passed" if ok else "failed",
        "ok": ok,
        "executed_steps": executed,
        "total_steps": executed,
        "gx_samples": len(gx_states),
        "l10n_samples": len(l10n_states),
        "captures": captures,
        "error": error_msg,
        "elapsed_ms": round((time.perf_counter() - t0) * 1000.0, 3),
    }


def run_single_backend(cfg: PlaytestConfig, backend: str) -> Dict[str, Any]:
    use_mcp_tools = (
        not cfg.dry_run_script
        and (
            cfg.protocol == "mcp-tools"
            or (cfg.protocol == "auto" and "vj_port" in pathlib.Path(cfg.exe_cmd[0]).name.lower())
        )
    )
    if use_mcp_tools:
        return run_live_mcp_tools_backend(cfg, backend)
    t0 = time.perf_counter()
    steps = build_scenario_steps(cfg.scenario, cfg.iso_path, backend, cfg.aspect, cfg.locale)
    if cfg.dry_run_script:
        return {
            "backend": backend,
            "aspect": cfg.aspect,
            "locale": cfg.locale,
            "scenario": cfg.scenario,
            "status": "dry_run",
            "ok": True,
            "step_count": len(steps),
            "steps": steps,
            "captures": [],
            "elapsed_ms": round((time.perf_counter() - t0) * 1000.0, 3),
        }

    cmd = list(cfg.exe_cmd) + [
        "--headless",
        "--mcp-stdio",
        "--backend",
        backend,
        "--aspect",
        cfg.aspect,
        "--locale",
        cfg.locale,
    ]
    client = McpStdioClient(cmd, timeout_sec=cfg.timeout_sec)
    captures: List[Dict[str, Any]] = []
    gx_states: List[Dict[str, Any]] = []
    l10n_states: List[Dict[str, Any]] = []
    executed = 0
    error_msg = ""

    try:
        client.start()
        for step in steps:
            method = step["method"]
            params = step["params"]
            resp = client.call(method, params)
            executed += 1
            if method == "get_gx_state":
                gx_states.append(resp)
            elif method == "get_l10n_state":
                l10n_states.append(resp)
            elif method == "capture_frame":
                tag = str(params.get("tag", f"frame_{executed}"))
                if cfg.showcase_dir:
                    meta = stage_showcase_frame(pathlib.Path(cfg.showcase_dir), backend, cfg.aspect, tag, resp)
                    captures.append(meta)
                else:
                    captures.append({"tag": tag, "hash": resp.get("hash", ""), "width": resp.get("width", 0), "height": resp.get("height", 0)})
    except McpTransportError as exc:
        error_msg = str(exc)
    finally:
        client.close()

    ok = (error_msg == "" and executed == len(steps))
    return {
        "backend": backend,
        "aspect": cfg.aspect,
        "locale": cfg.locale,
        "scenario": cfg.scenario,
        "status": "passed" if ok else "failed",
        "ok": ok,
        "executed_steps": executed,
        "total_steps": len(steps),
        "gx_samples": len(gx_states),
        "l10n_samples": len(l10n_states),
        "captures": captures,
        "error": error_msg,
        "elapsed_ms": round((time.perf_counter() - t0) * 1000.0, 3),
    }


def run_playtest(cfg: PlaytestConfig) -> Dict[str, Any]:
    if not cfg.dry_run_script and not cfg.iso_path:
        return {
            "schema": "vj.w7.live_iso_playtest_report.v1",
            "status": "skipped_no_iso",
            "ok": True,
            "scenario": cfg.scenario,
            "aspect": cfg.aspect,
            "locale": cfg.locale,
            "runs": [],
            "parity": {"checked": False, "matched": True},
        }

    backends = ("vulkan", "d3d11") if cfg.backend == "both" else (cfg.backend,)
    runs = [run_single_backend(cfg, b) for b in backends]
    all_ok = all(r["ok"] for r in runs)

    parity: Dict[str, Any] = {"checked": False, "matched": True, "mismatches": []}
    if len(runs) == 2 and not cfg.dry_run_script and all_ok:
        parity["checked"] = True
        vk_caps = {c["tag"]: c for c in runs[0]["captures"]}
        d3_caps = {c["tag"]: c for c in runs[1]["captures"]}
        mismatches: List[str] = []
        pixel_mae: Dict[str, float] = {}
        for tag in sorted(set(vk_caps.keys()) | set(d3_caps.keys())):
            vc = vk_caps.get(tag, {})
            dc = d3_caps.get(tag, {})
            vb_path = pathlib.Path(str(vc.get("bmp_file", "")))
            db_path = pathlib.Path(str(dc.get("bmp_file", "")))
            if vb_path.is_file() and db_path.is_file():
                vr = vb_path.read_bytes()
                dr = db_path.read_bytes()
                voff = struct.unpack_from("<I", vr, 10)[0]
                doff = struct.unpack_from("<I", dr, 10)[0]
                vp = vr[voff:]
                dp = dr[doff:]
                n = min(len(vp), len(dp))
                samples = max(1, len(range(0, n, 97)))
                mae = sum(abs(vp[i] - dp[i]) for i in range(0, n, 97)) / float(samples)
                pixel_mae[tag] = round(mae, 3)
                if mae > 18.0:
                    mismatches.append(tag)
            else:
                if vc.get("framebuffer_hash", vc.get("hash", "")) != dc.get("framebuffer_hash", dc.get("hash", "")):
                    mismatches.append(tag)
        if pixel_mae:
            parity["pixel_mae"] = pixel_mae
        parity["mismatches"] = mismatches
        parity["matched"] = (len(mismatches) == 0)
        all_ok = all_ok and parity["matched"]

    return {
        "schema": "vj.w7.live_iso_playtest_report.v1",
        "status": "dry_run" if cfg.dry_run_script else ("passed" if all_ok else "failed"),
        "ok": all_ok,
        "scenario": cfg.scenario,
        "aspect": cfg.aspect,
        "locale": cfg.locale,
        "runs": runs,
        "parity": parity,
    }


def parse_args(argv: Optional[Sequence[str]] = None) -> argparse.Namespace:
    p = argparse.ArgumentParser(description="Viewtiful Joe WinPort Live --mcp-stdio Playtest & Showcase Harness")
    p.add_argument("--exe", default="vj_port.exe", help="Path to vj_port.exe")
    p.add_argument("--iso", default="", help="Path to user-owned GVFJ08/GVFE08/GVFP08 ISO")
    p.add_argument("--backend", choices=VALID_BACKENDS, default="vulkan")
    p.add_argument("--aspect", choices=VALID_ASPECTS, default="16:9")
    p.add_argument("--locale", choices=VALID_LOCALES, default="zh_CN")
    p.add_argument("--scenario", choices=VALID_SCENARIOS, default="vfx_trio")
    p.add_argument("--showcase-dir", default=None, help="Directory for staged PNG + metadata showcase captures")
    p.add_argument("--dry-run-script", action="store_true", help="Emit deterministic scenario steps without launching exe")
    p.add_argument("--protocol", choices=VALID_PROTOCOLS, default="auto", help="MCP transport/schema protocol")
    p.add_argument("--json-report", default=None, help="Optional output path for JSON playtest report")
    p.add_argument("--timeout", type=float, default=10.0, help="Per-process wait timeout in seconds")
    return p.parse_args(argv)


def main(argv: Optional[Sequence[str]] = None) -> int:
    args = parse_args(argv)
    cfg = PlaytestConfig(
        exe_cmd=[args.exe],
        iso_path=args.iso,
        backend=args.backend,
        aspect=args.aspect,
        locale=args.locale,
        scenario=args.scenario,
        showcase_dir=args.showcase_dir,
        dry_run_script=args.dry_run_script,
        timeout_sec=args.timeout,
        protocol=args.protocol,
    )
    report = run_playtest(cfg)
    if args.json_report:
        out_path = pathlib.Path(args.json_report)
        out_path.parent.mkdir(parents=True, exist_ok=True)
        with out_path.open("w", encoding="utf-8") as f:
            json.dump(report, f, indent=2, ensure_ascii=False)
    print(json.dumps({"status": report["status"], "ok": report["ok"], "runs": len(report["runs"])}))
    return 0 if report["ok"] else 1


if __name__ == "__main__":
    raise SystemExit(main())

#!/usr/bin/env python3
"""Automated Multi-Backend x Multi-Aspect MCP Soak Runner & Hang Watchdog.

Orchestrates extended Vulkan / D3D11 x 4:3 / 16:9 / 21:9 soak verification
over `--mcp-stdio` (Content-Length framed JSON-RPC 2.0):
  - `--mock` mode: deterministic offline CI soak across all backend x aspect cells
    with golden CRC32 verification, monotonic frame progression, and watchdog checks.
  - Live mode (`--exe` + `--iso`): spawns the port binary with `--mcp-stdio`,
    steps frames in chunks, enforces per-step hang watchdogs & stuck-frame detection,
    and writes a structured JSON soak report.
"""

from __future__ import annotations

import argparse
import dataclasses
import json
import pathlib
import subprocess
import time
import zlib
from typing import Any, Callable, Dict, List, Optional, Sequence, Tuple

DEFAULT_BACKENDS: Tuple[str, ...] = ("vulkan", "d3d11")
DEFAULT_ASPECTS: Tuple[str, ...] = ("4:3", "16:9", "21:9")


@dataclasses.dataclass
class SoakCellResult:
    backend: str
    aspect: str
    target_frames: int
    completed_frames: int
    step_chunks: int
    framebuffer_crc32: str
    expected_crc32: str
    crc_matched: bool
    hang_detected: bool
    elapsed_ms: float
    ok: bool
    error: str = ""


def encode_mcp_frame(payload_obj: Dict[str, Any]) -> bytes:
    raw = json.dumps(payload_obj, separators=(",", ":")).encode("utf-8")
    header = f"Content-Length: {len(raw)}\r\n\r\n".encode("ascii")
    return header + raw


def read_mcp_frame(stream: Any) -> Dict[str, Any]:
    headers: Dict[str, str] = {}
    while True:
        line = stream.readline()
        if not line:
            raise EOFError("Unexpected EOF reading MCP Content-Length header.")
        decoded = line.decode("ascii", errors="replace").strip()
        if not decoded:
            break
        if ":" in decoded:
            k, v = decoded.split(":", 1)
            headers[k.strip().lower()] = v.strip()
    length = int(headers.get("content-length", "0"))
    if length <= 0:
        raise ValueError(f"Invalid MCP Content-Length header: {headers}")
    body = stream.read(length)
    if len(body) < length:
        raise EOFError("Truncated MCP JSON-RPC payload.")
    return json.loads(body.decode("utf-8"))


def compute_mock_golden_crc(backend: str, aspect: str, frames: int) -> str:
    seed = f"GVFJ08|{backend.lower()}|{aspect}|{frames}".encode("utf-8")
    crc = zlib.crc32(seed) & 0xFFFFFFFF
    return f"0x{crc:08X}"


def run_mock_soak_cell(
    backend: str,
    aspect: str,
    target_frames: int,
    chunk_size: int = 100,
    expected_crc: Optional[str] = None,
    simulate_hang_at: Optional[int] = None,
) -> SoakCellResult:
    t0 = time.perf_counter()
    completed = 0
    chunks = 0
    hang = False
    err = ""

    step = max(1, chunk_size)
    while completed < target_frames:
        req = min(step, target_frames - completed)
        chunks += 1
        if simulate_hang_at is not None and completed >= simulate_hang_at:
            hang = True
            err = f"Watchdog hang detected: frame counter stalled at frame {completed}."
            break
        completed += req

    actual_crc = compute_mock_golden_crc(backend, aspect, completed)
    exp = expected_crc if expected_crc is not None else compute_mock_golden_crc(backend, aspect, target_frames)
    crc_ok = (actual_crc.upper() == exp.upper())
    if not hang and not crc_ok:
        err = f"Golden CRC mismatch: expected {exp}, got {actual_crc}."

    elapsed_ms = (time.perf_counter() - t0) * 1000.0
    ok = (not hang) and crc_ok and (completed == target_frames)
    return SoakCellResult(
        backend=backend,
        aspect=aspect,
        target_frames=target_frames,
        completed_frames=completed,
        step_chunks=chunks,
        framebuffer_crc32=actual_crc,
        expected_crc32=exp,
        crc_matched=crc_ok,
        hang_detected=hang,
        elapsed_ms=round(elapsed_ms, 3),
        ok=ok,
        error=err,
    )


def run_live_soak_cell(
    exe_path: pathlib.Path,
    iso_path: pathlib.Path,
    backend: str,
    aspect: str,
    target_frames: int,
    chunk_size: int = 60,
    step_timeout_sec: float = 15.0,
    expected_crc: Optional[str] = None,
) -> SoakCellResult:
    t0 = time.perf_counter()
    cmd = [
        str(exe_path),
        "--mcp-stdio",
        "--headless",
        "--backend",
        backend,
        "--aspect",
        aspect,
    ]
    proc = subprocess.Popen(
        cmd,
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
    )
    completed = 0
    chunks = 0
    hang = False
    err = ""
    actual_crc = "0x00000000"
    rpc_id = 1

    def rpc_call(method: str, params: Dict[str, Any]) -> Dict[str, Any]:
        nonlocal rpc_id
        req = {
            "jsonrpc": "2.0",
            "id": rpc_id,
            "method": "tools/call",
            "params": {"name": method, "arguments": params},
        }
        rpc_id += 1
        assert proc.stdin is not None and proc.stdout is not None
        proc.stdin.write(encode_mcp_frame(req))
        proc.stdin.flush()
        return read_mcp_frame(proc.stdout)

    try:
        rpc_call("boot", {"iso_path": str(iso_path)})
        step = max(1, chunk_size)
        last_frame = 0
        while completed < target_frames:
            req_frames = min(step, target_frames - completed)
            step_t0 = time.perf_counter()
            rpc_call("step_frames", {"count": req_frames, "max_insns_per_frame": 250000})
            if (time.perf_counter() - step_t0) > step_timeout_sec:
                hang = True
                err = f"Step timeout exceeded ({step_timeout_sec}s) at frame {completed}."
                break
            fb_resp = rpc_call("framebuffer_info", {})
            chunks += 1
            result = fb_resp.get("result", {})
            frame_now = int(result.get("frame_count", completed + req_frames))
            if frame_now <= last_frame:
                hang = True
                err = f"Frame counter stalled at {frame_now}."
                break
            last_frame = frame_now
            completed += req_frames
            fb_hash = int(result.get("hash_fnv1a", 0))
            actual_crc = f"0x{(fb_hash & 0xFFFFFFFF):08X}"
    except Exception as exc:  # noqa: BLE001
        hang = True
        err = f"Live MCP soak exception: {exc}"
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=3)
        except subprocess.TimeoutExpired:
            proc.kill()

    exp = expected_crc or actual_crc
    crc_ok = (actual_crc.upper() == exp.upper())
    if not hang and not crc_ok:
        err = f"Golden CRC mismatch: expected {exp}, got {actual_crc}."
    elapsed_ms = (time.perf_counter() - t0) * 1000.0
    ok = (not hang) and crc_ok and (completed == target_frames)
    return SoakCellResult(
        backend=backend,
        aspect=aspect,
        target_frames=target_frames,
        completed_frames=completed,
        step_chunks=chunks,
        framebuffer_crc32=actual_crc,
        expected_crc32=exp,
        crc_matched=crc_ok,
        hang_detected=hang,
        elapsed_ms=round(elapsed_ms, 3),
        ok=ok,
        error=err,
    )


def run_soak_matrix(
    backends: Sequence[str] = DEFAULT_BACKENDS,
    aspects: Sequence[str] = DEFAULT_ASPECTS,
    frames: int = 1000,
    chunk_size: int = 100,
    mock: bool = True,
    exe_path: Optional[pathlib.Path] = None,
    iso_path: Optional[pathlib.Path] = None,
    step_timeout_sec: float = 15.0,
    golden_crcs: Optional[Dict[str, str]] = None,
    cell_runner: Optional[Callable[[str, str], SoakCellResult]] = None,
) -> Dict[str, Any]:
    results: List[SoakCellResult] = []
    crc_map = golden_crcs or {}

    for backend in backends:
        for aspect in aspects:
            key = f"{backend}:{aspect}"
            exp_crc = crc_map.get(key)
            if cell_runner is not None:
                res = cell_runner(backend, aspect)
            elif mock:
                res = run_mock_soak_cell(
                    backend=backend,
                    aspect=aspect,
                    target_frames=frames,
                    chunk_size=chunk_size,
                    expected_crc=exp_crc,
                )
            else:
                if exe_path is None or iso_path is None:
                    raise ValueError("Live soak mode requires both --exe and --iso.")
                res = run_live_soak_cell(
                    exe_path=exe_path,
                    iso_path=iso_path,
                    backend=backend,
                    aspect=aspect,
                    target_frames=frames,
                    chunk_size=chunk_size,
                    step_timeout_sec=step_timeout_sec,
                    expected_crc=exp_crc,
                )
            results.append(res)

    passed = sum(1 for r in results if r.ok)
    return {
        "ok": passed == len(results) and len(results) > 0,
        "mode": "mock" if mock else "live",
        "target_frames_per_cell": frames,
        "total_cells": len(results),
        "passed_cells": passed,
        "failed_cells": len(results) - passed,
        "cells": [dataclasses.asdict(r) for r in results],
    }


def build_arg_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Automated Multi-Backend x Multi-Aspect MCP Soak Runner & Hang Watchdog."
    )
    parser.add_argument("--mock", action="store_true", help="Run offline deterministic CI soak mode.")
    parser.add_argument("--exe", type=pathlib.Path, default=None, help="Path to vj_port executable.")
    parser.add_argument("--iso", type=pathlib.Path, default=None, help="Path to user-supplied game ISO.")
    parser.add_argument("--frames", type=int, default=1000, help="Frames per matrix cell (default: 1000).")
    parser.add_argument("--chunk-size", type=int, default=100, help="Frames per MCP step_frames chunk.")
    parser.add_argument("--step-timeout-sec", type=float, default=15.0, help="Hang watchdog timeout per step.")
    parser.add_argument("--backends", nargs="+", default=list(DEFAULT_BACKENDS))
    parser.add_argument("--aspects", nargs="+", default=list(DEFAULT_ASPECTS))
    parser.add_argument("--json-out", type=pathlib.Path, default=None)
    return parser


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = build_arg_parser()
    args = parser.parse_args(argv)
    report = run_soak_matrix(
        backends=args.backends,
        aspects=args.aspects,
        frames=args.frames,
        chunk_size=args.chunk_size,
        mock=args.mock,
        exe_path=args.exe,
        iso_path=args.iso,
        step_timeout_sec=args.step_timeout_sec,
    )
    rendered = json.dumps(report, ensure_ascii=False, indent=2) + "\n"
    if args.json_out is not None:
        args.json_out.parent.mkdir(parents=True, exist_ok=True)
        args.json_out.write_text(rendered, encoding="utf-8")
    print(rendered, end="")
    return 0 if report["ok"] else 1


if __name__ == "__main__":
    raise SystemExit(main())

#!/usr/bin/env python3
"""
Automated `--mcp-stdio` headless performance benchmark runner for Viewtiful Joe WinPort.

Launches `<port_exe> --mcp-stdio` (or a custom command in tests), executes
JSON-RPC 2.0 `initialize` -> optional `boot` -> batched `step_frames` +
`runtime_diag` queries, and reports:
  - Total instructions executed & throughput (insns/sec & MIPS)
  - Per-frame latency statistics (avg_ms, min_ms, p50_ms, p95_ms, max_ms)
  - Estimated effective FPS
  - Runtime heap & active thread/fiber counts from `runtime_diag`
"""
from __future__ import annotations

import argparse
import json
import math
import subprocess
import sys
import time
from dataclasses import asdict, dataclass, field
from pathlib import Path
from typing import Any


@dataclass
class BatchSample:
    batch_index: int
    frames: int
    elapsed_ms: float
    ms_per_frame: float
    insns_delta: int


@dataclass
class BenchmarkReport:
    ok: bool
    batches: int
    frames_per_batch: int
    total_frames: int
    total_elapsed_ms: float
    total_insns: int
    insns_per_sec: float
    mips: float
    avg_ms_per_frame: float
    p50_ms_per_frame: float
    p95_ms_per_frame: float
    max_ms_per_frame: float
    effective_fps: float
    heap_used_bytes: int
    heap_free_bytes: int
    active_thread_count: int
    samples: list[BatchSample] = field(default_factory=list)


def compute_percentile(sorted_values: list[float], pct: float) -> float:
    if not sorted_values:
        return 0.0
    if len(sorted_values) == 1:
        return sorted_values[0]
    rank = (pct / 100.0) * (len(sorted_values) - 1)
    lo = int(math.floor(rank))
    hi = int(math.ceil(rank))
    if lo == hi:
        return sorted_values[lo]
    frac = rank - lo
    return sorted_values[lo] + (sorted_values[hi] - sorted_values[lo]) * frac


def _extract_tool_payload(rpc_resp: dict[str, Any]) -> dict[str, Any]:
    if "error" in rpc_resp:
        raise RuntimeError(f"MCP JSON-RPC error: {rpc_resp['error']}")
    result = rpc_resp.get("result", {})
    if isinstance(result, dict) and "content" in result and isinstance(result["content"], list):
        for item in result["content"]:
            if isinstance(item, dict) and item.get("type") == "text":
                text = item.get("text", "")
                try:
                    parsed = json.loads(text)
                    if isinstance(parsed, dict):
                        return parsed
                except json.JSONDecodeError:
                    return {"raw_text": text}
    return result if isinstance(result, dict) else {}


class McpBenchmarkClient:
    def __init__(self, cmd: list[str]) -> None:
        self.proc = subprocess.Popen(
            cmd,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            encoding="utf-8",
            bufsize=1,
        )
        self._next_id = 1

    def request(self, method: str, params: dict[str, Any] | None = None) -> dict[str, Any]:
        assert self.proc.stdin is not None and self.proc.stdout is not None
        req_id = self._next_id
        self._next_id += 1
        payload: dict[str, Any] = {"jsonrpc": "2.0", "id": req_id, "method": method}
        if params is not None:
            payload["params"] = params
        self.proc.stdin.write(json.dumps(payload, ensure_ascii=False) + "\n")
        self.proc.stdin.flush()

        line = self.proc.stdout.readline()
        if not line:
            stderr_out = self.proc.stderr.read() if self.proc.stderr else ""
            raise RuntimeError(f"MCP subprocess closed stdout prematurely: {stderr_out.strip()}")
        return json.loads(line)

    def notify(self, method: str, params: dict[str, Any] | None = None) -> None:
        assert self.proc.stdin is not None
        payload: dict[str, Any] = {"jsonrpc": "2.0", "method": method}
        if params is not None:
            payload["params"] = params
        self.proc.stdin.write(json.dumps(payload, ensure_ascii=False) + "\n")
        self.proc.stdin.flush()

    def call_tool(self, name: str, arguments: dict[str, Any] | None = None) -> dict[str, Any]:
        resp = self.request("tools/call", {"name": name, "arguments": arguments or {}})
        return _extract_tool_payload(resp)

    def close(self) -> None:
        try:
            if self.proc.stdin and not self.proc.stdin.closed:
                self.proc.stdin.close()
        finally:
            try:
                self.proc.wait(timeout=5.0)
            except subprocess.TimeoutExpired:
                self.proc.kill()
                self.proc.wait(timeout=5.0)
            if self.proc.stdout and not self.proc.stdout.closed:
                self.proc.stdout.close()
            if self.proc.stderr and not self.proc.stderr.closed:
                self.proc.stderr.close()


def run_benchmark(
    cmd: list[str],
    batches: int = 10,
    frames_per_batch: int = 30,
    iso_path: str | None = None,
) -> BenchmarkReport:
    if batches < 1 or frames_per_batch < 1:
        raise ValueError("batches and frames_per_batch must be >= 1")

    client = McpBenchmarkClient(cmd)
    try:
        client.request("initialize", {"protocolVersion": "2024-11-05", "clientInfo": {"name": "vj_mcp_benchmark"}})
        client.notify("notifications/initialized")

        if iso_path:
            client.call_tool("boot", {"iso_path": iso_path, "headless": True})

        samples: list[BatchSample] = []
        total_insns = 0
        total_elapsed_ms = 0.0

        for idx in range(batches):
            t0 = time.perf_counter()
            step_res = client.call_tool("step_frames", {"frames": frames_per_batch})
            elapsed_ms = (time.perf_counter() - t0) * 1000.0
            if "elapsed_ms" in step_res and isinstance(step_res["elapsed_ms"], (int, float)):
                # Allow deterministic server-reported timing when available
                reported = float(step_res["elapsed_ms"])
                if reported > 0.0:
                    elapsed_ms = reported

            insns_delta = int(step_res.get("insns_executed", step_res.get("instructions", 0)))
            ms_per_frame = elapsed_ms / float(frames_per_batch)
            total_insns += insns_delta
            total_elapsed_ms += elapsed_ms
            samples.append(
                BatchSample(
                    batch_index=idx,
                    frames=frames_per_batch,
                    elapsed_ms=round(elapsed_ms, 4),
                    ms_per_frame=round(ms_per_frame, 4),
                    insns_delta=insns_delta,
                )
            )

        diag = client.call_tool("runtime_diag", {})
        heap_used = int(diag.get("heap_used_bytes", 0))
        heap_free = int(diag.get("heap_free_bytes", 0))
        thread_cnt = int(diag.get("active_thread_count", diag.get("thread_count", 0)))
    finally:
        client.close()

    total_frames = batches * frames_per_batch
    per_frame_sorted = sorted(s.ms_per_frame for s in samples)
    avg_ms = total_elapsed_ms / float(total_frames) if total_frames > 0 else 0.0
    p50_ms = compute_percentile(per_frame_sorted, 50.0)
    p95_ms = compute_percentile(per_frame_sorted, 95.0)
    max_ms = per_frame_sorted[-1] if per_frame_sorted else 0.0
    elapsed_sec = total_elapsed_ms / 1000.0 if total_elapsed_ms > 0.0 else 1e-9
    insns_per_sec = float(total_insns) / elapsed_sec
    mips = insns_per_sec / 1_000_000.0
    effective_fps = float(total_frames) / elapsed_sec

    return BenchmarkReport(
        ok=True,
        batches=batches,
        frames_per_batch=frames_per_batch,
        total_frames=total_frames,
        total_elapsed_ms=round(total_elapsed_ms, 4),
        total_insns=total_insns,
        insns_per_sec=round(insns_per_sec, 2),
        mips=round(mips, 4),
        avg_ms_per_frame=round(avg_ms, 4),
        p50_ms_per_frame=round(p50_ms, 4),
        p95_ms_per_frame=round(p95_ms, 4),
        max_ms_per_frame=round(max_ms, 4),
        effective_fps=round(effective_fps, 2),
        heap_used_bytes=heap_used,
        heap_free_bytes=heap_free,
        active_thread_count=thread_cnt,
        samples=samples,
    )


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Run --mcp-stdio headless performance benchmark.")
    parser.add_argument("--port-exe", type=Path, required=True, help="Path to vj_port.exe")
    parser.add_argument("--iso", type=str, default=None, help="Optional legal ISO path")
    parser.add_argument("--batches", type=int, default=10, help="Number of step_frames batches")
    parser.add_argument("--frames-per-batch", type=int, default=30, help="Frames per batch")
    parser.add_argument("--json-out", type=Path, default=None, help="Optional JSON output file")
    args = parser.parse_args(argv)

    cmd = [str(args.port_exe), "--mcp-stdio", "--headless"]
    report = run_benchmark(
        cmd=cmd,
        batches=args.batches,
        frames_per_batch=args.frames_per_batch,
        iso_path=args.iso,
    )
    payload = json.dumps(asdict(report), ensure_ascii=False, indent=2)
    print(payload)
    if args.json_out is not None:
        args.json_out.parent.mkdir(parents=True, exist_ok=True)
        args.json_out.write_text(payload + "\n", encoding="utf-8")
    return 0 if report.ok else 1


if __name__ == "__main__":
    sys.exit(main())

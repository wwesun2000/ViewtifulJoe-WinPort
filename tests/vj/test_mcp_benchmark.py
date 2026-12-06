import json
import pathlib
import sys
import tempfile
import unittest

TOOLS_DIR = pathlib.Path(__file__).resolve().parents[2] / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import vj_mcp_benchmark as bench_mod  # noqa: E402

MOCK_SERVER_SCRIPT = """
import json
import sys

batch_idx = 0
for raw in sys.stdin:
    line = raw.strip()
    if not line:
        continue
    req = json.loads(line)
    if "id" not in req:
        continue
    req_id = req["id"]
    method = req.get("method", "")
    if method == "initialize":
        resp = {"jsonrpc": "2.0", "id": req_id, "result": {"serverInfo": {"name": "mock_vj_port"}}}
    elif method == "tools/call":
        params = req.get("params", {})
        name = params.get("name")
        args = params.get("arguments", {})
        if name == "step_frames":
            frames = int(args.get("frames", 10))
            batch_idx += 1
            # Deterministic latency profile: 10ms, 12ms, ..., 20ms per batch
            elapsed_ms = 10.0 + float(batch_idx) * 2.0
            payload = {"frames_stepped": frames, "insns_executed": frames * 250000, "elapsed_ms": elapsed_ms}
            resp = {"jsonrpc": "2.0", "id": req_id, "result": {"content": [{"type": "text", "text": json.dumps(payload)}]}}
        elif name == "runtime_diag":
            payload = {"heap_used_bytes": 4194304, "heap_free_bytes": 12582912, "active_thread_count": 6}
            resp = {"jsonrpc": "2.0", "id": req_id, "result": {"content": [{"type": "text", "text": json.dumps(payload)}]}}
        else:
            resp = {"jsonrpc": "2.0", "id": req_id, "result": {"content": [{"type": "text", "text": "{}"}]}}
    else:
        resp = {"jsonrpc": "2.0", "id": req_id, "result": {}}
    sys.stdout.write(json.dumps(resp) + "\\n")
    sys.stdout.flush()
"""


class TestMcpBenchmark(unittest.TestCase):
    def test_mock_subprocess_benchmark_metrics(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            mock_py = pathlib.Path(td) / "mock_mcp_server.py"
            mock_py.write_text(MOCK_SERVER_SCRIPT, encoding="utf-8")

            report = bench_mod.run_benchmark(
                cmd=[sys.executable, str(mock_py)],
                batches=5,
                frames_per_batch=10,
            )
            self.assertTrue(report.ok)
            self.assertEqual(report.total_frames, 50)
            self.assertEqual(report.total_insns, 50 * 250000)
            # Batch latencies: 12, 14, 16, 18, 20 ms -> sum = 80 ms -> avg = 1.6 ms/frame
            self.assertAlmostEqual(report.total_elapsed_ms, 80.0, places=3)
            self.assertAlmostEqual(report.avg_ms_per_frame, 1.6, places=3)
            self.assertGreaterEqual(report.p95_ms_per_frame, report.p50_ms_per_frame)
            self.assertGreater(report.mips, 100.0)
            self.assertEqual(report.heap_used_bytes, 4194304)
            self.assertEqual(report.heap_free_bytes, 12582912)
            self.assertEqual(report.active_thread_count, 6)
            self.assertEqual(len(report.samples), 5)

    def test_percentile_interpolation(self) -> None:
        vals = [1.0, 2.0, 3.0, 4.0, 5.0]
        self.assertAlmostEqual(bench_mod.compute_percentile(vals, 50.0), 3.0)
        self.assertAlmostEqual(bench_mod.compute_percentile(vals, 95.0), 4.8)


if __name__ == "__main__":
    unittest.main()

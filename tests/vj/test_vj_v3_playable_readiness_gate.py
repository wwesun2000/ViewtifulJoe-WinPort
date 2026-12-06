#!/usr/bin/env python3
"""Unit tests for tools/vj_v3_playable_readiness_gate.py (stdlib unittest)."""
from __future__ import annotations

import json
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
TOOLS_DIR = REPO_ROOT / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import vj_v3_playable_readiness_gate as gate  # noqa: E402


def _make_result_dir(
    root: Path,
    name: str,
    files: dict[str, bytes],
    *,
    done_status: str = "DONE",
    protected_touched: list[str] | None = None,
) -> Path:
    rdir = root / name
    rdir.mkdir(parents=True, exist_ok=True)
    zip_path = rdir / f"OUT_{name}.zip"
    with zipfile.ZipFile(zip_path, "w", compression=zipfile.ZIP_DEFLATED) as zf:
        for rel, content in files.items():
            zf.writestr(rel, content)
    manifest = {
        "schema_version": "3.0",
        "batch": f"work0001 -> {name}",
        "revision": "v1",
        "profile": "code_engineering",
        "new_sources": list(files.keys()),
        "new_tests": [],
        "protected_files_touched": protected_touched or [],
    }
    (rdir / "manifest.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")
    done_rep = {
        "status": done_status,
        "batch": f"work0001 -> {name}",
        "revision": "v1",
        "profile": "code_engineering",
        "output_files": [zip_path.name, "manifest.json"],
    }
    (rdir / "00_DONE_REPORT.json").write_text(json.dumps(done_rep, indent=2), encoding="utf-8")
    return rdir


class TestVjV3PlayableReadinessGate(unittest.TestCase):
    def test_valid_result_dir_passes(self) -> None:
        with tempfile.TemporaryDirectory(prefix="vj_v3_gate_ok_") as tmp:
            rdir = _make_result_dir(
                Path(tmp),
                "result0001",
                {
                    "src/gfx/vj_v3_sample.hpp": b"#pragma once\nnamespace vj { struct VjV3Sample { int v = 0; }; }\n",
                    "tests/vj/test_v3_sample.cpp": (
                        b"// Synthetic path test: C:\\fake\\path.iso // ngc-audit: allow-drive-path\n"
                        b"int main() { return 0; }\n"
                    ),
                },
            )
            res = gate.vj_v3_validate_result_dir(rdir)
            self.assertTrue(res.passed, f"Expected pass, got violations: {res.violations}")
            self.assertEqual(res.zip_file_count, 2)

    def test_blocks_protected_file_overwrite(self) -> None:
        with tempfile.TemporaryDirectory(prefix="vj_v3_gate_prot_") as tmp:
            rdir = _make_result_dir(
                Path(tmp),
                "result0002",
                {
                    "src/gfx/vj_host_common.hpp": b"#pragma once\n",
                },
            )
            res = gate.vj_v3_validate_result_dir(rdir)
            self.assertFalse(res.passed)
            self.assertTrue(any("protected shared file" in v for v in res.violations))

    def test_blocks_bom_windows_h_todo_and_unexempted_drive_path(self) -> None:
        with tempfile.TemporaryDirectory(prefix="vj_v3_gate_hyg_") as tmp:
            bad_cpp = b'const char* p = "C:\\\\Users\\\\dev\\\\secret.iso";\n// TO' + b'DO fix later\n'  # ngc-audit: allow-drive-path
            rdir = _make_result_dir(
                Path(tmp),
                "result0003",
                {
                    "src/gfx/vj_v3_bad.hpp": b"\xef\xbb\xbf#pragma once\n#include <windows.h>\n",
                    "src/gfx/vj_v3_bad.cpp": bad_cpp,
                },
            )
            res = gate.vj_v3_validate_result_dir(rdir)
            self.assertFalse(res.passed)
            joined = "\n".join(res.violations)
            self.assertIn("UTF-8 BOM", joined)
            self.assertIn("<windows.h>", joined)
            self.assertIn("TODO/FIXME/PLACEHOLDER", joined)
            self.assertIn("unexempted Windows drive path", joined)

    def test_blocks_copyright_extension_and_zip_traversal(self) -> None:
        with tempfile.TemporaryDirectory(prefix="vj_v3_gate_sec_") as tmp:
            rdir = _make_result_dir(
                Path(tmp),
                "result0004",
                {
                    "../escape.cpp": b"int main() { return 0; }\n",
                    "assets/game.iso": b"FAKE",
                },
            )
            res = gate.vj_v3_validate_result_dir(rdir)
            self.assertFalse(res.passed)
            joined = "\n".join(res.violations)
            self.assertIn("unsafe traversal path", joined)
            self.assertIn("copyrighted binary extension", joined)

    def test_readiness_lock_remains_false_until_all_pillars_pass(self) -> None:
        with tempfile.TemporaryDirectory(prefix="vj_v3_gate_lock_") as tmp:
            rdir = _make_result_dir(
                Path(tmp),
                "result0001",
                {"src/gfx/vj_v3_ok.hpp": b"#pragma once\n"},
            )
            br = gate.vj_v3_validate_result_dir(rdir)
            self.assertTrue(br.passed)

            # Only 5 of 6 pillars PASS -> MUST stay locked (False)
            partial_ev = {
                pid: {"status": "PASS", "evidence": "Verified in live soak"}
                for pid, _ in gate.VJV3_PLAYABLE_PILLARS[:-1]
            }
            partial_ev[gate.VJV3_PLAYABLE_PILLARS[-1][0]] = {
                "status": "NOT_RUN",
                "evidence": "Pending live soak",
            }
            card_locked = gate.vj_v3_evaluate_playable_readiness(partial_ev, [br])
            self.assertFalse(card_locked.phase5_and_git_release_unlocked)
            self.assertEqual(card_locked.passed_pillars, 5)
            md_locked = gate.vj_v3_format_markdown_scorecard(card_locked)
            self.assertIn("LOCKED", md_locked)

            # All 6 pillars PASS + all batches PASS -> UNLOCKED (True)
            full_ev = {
                pid: {"status": "PASS", "evidence": "Verified in live dual-backend soak"}
                for pid, _ in gate.VJV3_PLAYABLE_PILLARS
            }
            ev_path = Path(tmp) / "evidence.json"
            json_out = Path(tmp) / "scorecard.json"
            md_out = Path(tmp) / "scorecard.md"
            ev_path.write_text(json.dumps(full_ev, indent=2), encoding="utf-8")

            rc = gate.main([
                "--result-dir", str(rdir),
                "--evidence-json", str(ev_path),
                "--json-out", str(json_out),
                "--md-out", str(md_out),
            ])
            self.assertEqual(rc, 0)
            out_data = json.loads(json_out.read_text(encoding="utf-8"))
            self.assertTrue(out_data["phase5_and_git_release_unlocked"])
            self.assertIn("UNLOCKED", md_out.read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()

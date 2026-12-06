#!/usr/bin/env python3
"""Unit tests for tools/vj_ppc_lifted_audit.py (work76)."""

import importlib.util
import json
import pathlib
import sys
import tempfile

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
TOOL_PATH = REPO_ROOT / "tools" / "vj_ppc_lifted_audit.py"

spec = importlib.util.spec_from_file_location("vj_ppc_lifted_audit", TOOL_PATH)
assert spec is not None and spec.loader is not None
mod = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mod)


def _write_synthetic_symbols(tmp: pathlib.Path) -> tuple[pathlib.Path, pathlib.Path, int, int, int]:
    base = (1 << 31) + 0x00003100
    a1 = base + 0x0000
    a2 = base + 0x0040
    a3 = base + 0x0080

    re_dir = tmp / "re_data"
    re_dir.mkdir(parents=True, exist_ok=True)
    syms_path = re_dir / "vj_text_symbols.json"
    sdk_path = re_dir / "vj_sdk_matches.json"

    syms_path.write_text(
        json.dumps({
            "game_id": "GVFJ08",
            "symbols": [
                {"address": f"0x{a1:08X}", "address_int": a1, "name": "OSInit", "size": 64},
                {"address": f"0x{a2:08X}", "address_int": a2, "name": "DVDReadPrio", "size": 64},
                {"address": f"0x{a3:08X}", "address_int": a3, "name": "DVDClose", "size": 48},
            ],
        }),
        encoding="utf-8",
    )
    sdk_path.write_text(
        json.dumps({
            "matches": [
                {"address": f"0x{a1:08X}", "unit": "OS.o", "name": "OSInit"},
                {"address": f"0x{a2:08X}", "unit": "dvd.o", "name": "DVDReadPrio"},
                {"address": f"0x{a3:08X}", "unit": "dvd.o", "name": "DVDClose"},
            ]
        }),
        encoding="utf-8",
    )
    return syms_path, sdk_path, a1, a2, a3


def test_pass_on_verified_entries() -> None:
    with tempfile.TemporaryDirectory() as td:
        tmp = pathlib.Path(td)
        syms_path, sdk_path, a1, a2, _ = _write_synthetic_symbols(tmp)

        decomp = tmp / "src" / "decompiled"
        decomp.mkdir(parents=True, exist_ok=True)
        (decomp / "vj_lift_os_dvd.cpp").write_text(
            f"""
void register_os_dvd_hooks(auto& interp) {{
    interp.register_hook(0x{a1:08X}u, fn_os_init);
    interp.register_handler(0x{a2:08X}u, "DVDReadPrio", fn_dvd_read);
}}
""",
            encoding="utf-8",
        )

        json_out = tmp / "audit_ok.json"
        rc = mod.main([
            "--repo-root", str(tmp),
            "--symbols", str(syms_path),
            "--sdk-matches", str(sdk_path),
            "--json-out", str(json_out),
        ])
        assert rc == 0, "Verified entry points must pass audit with exit code 0"

        rep = json.loads(json_out.read_text(encoding="utf-8"))
        assert rep["ok"] is True
        assert rep["zero_non_entry_compliant"] is True
        assert rep["vj_lift_files_audited"] == 1
        assert rep["unique_lifted_entries"] == 2
        assert rep["non_entry_violation_count"] == 0
        assert rep["per_unit_lifting"]["OS.o"]["lifted_percent"] == 100.0
        assert rep["per_unit_lifting"]["dvd.o"]["lifted_percent"] == 50.0


def test_instant_failure_on_mid_function_offset() -> None:
    with tempfile.TemporaryDirectory() as td:
        tmp = pathlib.Path(td)
        syms_path, sdk_path, a1, a2, _ = _write_synthetic_symbols(tmp)
        mid_offset = a2 + 0x0010  # Inside DVDReadPrio (size 64) -> mid-function!

        decomp = tmp / "src" / "decompiled"
        decomp.mkdir(parents=True, exist_ok=True)
        (decomp / "vj_lift_bad_inject.cpp").write_text(
            f"""
void register_bad_hooks(auto& interp) {{
    interp.register_hook(0x{a1:08X}u, fn_ok);
    interp.register_hook(0x{mid_offset:08X}u, fn_illegal_mid_func);
}}
""",
            encoding="utf-8",
        )

        json_out = tmp / "audit_fail.json"
        rc = mod.main([
            "--repo-root", str(tmp),
            "--symbols", str(syms_path),
            "--sdk-matches", str(sdk_path),
            "--json-out", str(json_out),
        ])
        assert rc == 1, "Mid-function offset injection MUST fail audit immediately"

        rep = json.loads(json_out.read_text(encoding="utf-8"))
        assert rep["ok"] is False
        assert rep["zero_non_entry_compliant"] is False
        assert rep["non_entry_violation_count"] == 1
        v = rep["non_entry_violations"][0]
        assert v["address"] == f"0x{mid_offset:08X}"
        assert v["reason"] == "mid_function_offset"
        assert v["enclosing_symbol"] == "DVDReadPrio"
        assert v["offset_into_function"] == 0x10


def main() -> int:
    test_pass_on_verified_entries()
    test_instant_failure_on_mid_function_offset()
    print("test_ppc_lifted_audit: ALL TESTS PASSED (verified pass + mid-function instant fail).")
    return 0


if __name__ == "__main__":
    sys.exit(main())

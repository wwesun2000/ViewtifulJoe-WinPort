#!/usr/bin/env python3
"""Unit tests for tools/vj_dolphin_sdk_stub_gen.py (work75)."""

import importlib.util
import json
import pathlib
import sys
import tempfile

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
TOOL_PATH = REPO_ROOT / "tools" / "vj_dolphin_sdk_stub_gen.py"

spec = importlib.util.spec_from_file_location("vj_dolphin_sdk_stub_gen", TOOL_PATH)
assert spec is not None and spec.loader is not None
mod = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mod)


def test_synthetic_and_zero_non_entry_guard() -> None:
    base = (1 << 31) + 0x00003100
    a1 = base + 0x0000
    a2 = base + 0x0040
    a3 = base + 0x0080
    mid_func = a2 + 0x0004      # Synthetic mid-function non-entry offset
    unaligned = a1 + 0x0002     # Synthetic unaligned address
    out_of_text = base + 0x5000 # Outside text_range

    with tempfile.TemporaryDirectory() as td:
        tmp = pathlib.Path(td)
        syms_path = tmp / "vj_text_symbols.json"
        sdk_path = tmp / "vj_sdk_matches.json"
        json_out = tmp / "out_table.json"
        cpp_out = tmp / "out_table.hpp"

        syms_path.write_text(
            json.dumps({
                "game_id": "GVFJ08",
                "text_range": [f"0x{base:08X}", f"0x{base + 0x1000:08X}"],
                "symbols": [
                    {"address": f"0x{a1:08X}", "address_int": a1, "name": "OSInit", "size": 64},
                    {"address": f"0x{a2:08X}", "address_int": a2, "name": "DVDReadPrio", "size": 64},
                    {"address": f"0x{a3:08X}", "address_int": a3, "name": "CARDMount", "size": 48},
                ],
            }),
            encoding="utf-8",
        )
        sdk_path.write_text(
            json.dumps({
                "matches": [
                    {"address": f"0x{a3:08X}", "size": 48, "name": "CARDMount", "unit": "CARDBios.o"},
                    {"address": f"0x{a1:08X}", "size": 64, "name": "OSInit", "unit": "OS.o"},
                    {"address": f"0x{a2:08X}", "size": 64, "name": "DVDReadPrio", "unit": "dvd.o"},
                    {"address": f"0x{mid_func:08X}", "size": 16, "name": "BadMid", "unit": "dvd.o"},
                    {"address": f"0x{unaligned:08X}", "size": 8, "name": "BadUnaligned", "unit": "OS.o"},
                    {"address": f"0x{out_of_text:08X}", "size": 16, "name": "BadOob", "unit": "OS.o"},
                ]
            }),
            encoding="utf-8",
        )

        # Strict mode must fail when non-entries are present
        rc_strict = mod.main([
            "--sdk-matches", str(sdk_path),
            "--text-symbols", str(syms_path),
            "--json-out", str(json_out),
            "--cpp-out", str(cpp_out),
            "--strict",
        ])
        assert rc_strict == 1, "Strict mode must reject non-entry offsets"

        manifest = json.loads(json_out.read_text(encoding="utf-8"))
        assert manifest["verified_entry_count"] == 3
        assert manifest["filtered_non_entry_count"] == 3
        assert manifest["zero_non_entry_compliant"] is False
        assert list(manifest["units"].keys()) == ["CARDBios.o", "OS.o", "dvd.o"]

        cpp_text_1 = cpp_out.read_text(encoding="utf-8")
        assert f"0x{a1:08X}u" in cpp_text_1
        assert f"0x{a2:08X}u" in cpp_text_1
        assert f"0x{a3:08X}u" in cpp_text_1
        assert f"0x{mid_func:08X}" not in cpp_text_1
        assert f"0x{unaligned:08X}" not in cpp_text_1
        assert f"0x{out_of_text:08X}" not in cpp_text_1
        assert "kVerifiedSdkStubEntryCount = 3u" in cpp_text_1
        assert "kVerifiedSdkUnitGroupCount = 3u" in cpp_text_1

        # Determinism check: second run yields byte-identical C++ header
        cpp_text_2 = mod.render_cpp_header(manifest)
        assert cpp_text_1 == cpp_text_2


def test_live_repo_generation_if_present() -> None:
    live_sdk = REPO_ROOT / "re_data" / "vj_sdk_matches.json"
    live_syms = REPO_ROOT / "re_data" / "vj_text_symbols.json"
    if not (live_sdk.is_file() and live_syms.is_file()):
        print("test_dolphin_sdk_stub_gen: live re_data not present in this checkout, synthetic tests passed.")
        return

    manifest = mod.build_verified_sdk_tables(live_sdk, live_syms)
    assert manifest["game_id"] == "GVFJ08"
    assert manifest["verified_entry_count"] > 0
    assert manifest["unit_count"] > 0
    assert manifest["filtered_non_entry_count"] == 0, (
        f"Unexpected non-entries in live repo: {manifest['filtered_non_entries'][:5]}"
    )
    assert manifest["zero_non_entry_compliant"] is True

    cpp_header = mod.render_cpp_header(manifest)
    assert f"kVerifiedSdkStubEntryCount = {manifest['verified_entry_count']}u" in cpp_header
    assert f"kVerifiedSdkUnitGroupCount = {manifest['unit_count']}u" in cpp_header
    print(
        f"test_dolphin_sdk_stub_gen: LIVE PASS ({manifest['verified_entry_count']} verified entries "
        f"across {manifest['unit_count']} SDK units, 0 non-entries)."
    )


def main() -> int:
    test_synthetic_and_zero_non_entry_guard()
    test_live_repo_generation_if_present()
    print("test_dolphin_sdk_stub_gen: ALL TESTS PASSED.")
    return 0


if __name__ == "__main__":
    sys.exit(main())

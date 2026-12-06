#!/usr/bin/env python3
"""Local Zero-Copyright AOT Static Recompilation Build Pipeline (Wave 11 / VjV15).

Reads the user's legally dumped GameCube ISO strictly in memory (never writing
any .dol or copyrighted machine-code binary to disk), decodes selected .text
functions, emits sharded C++20 into gitignored build/generated_aot/, and creates
MSVC /O2 /MP build scripts and JSON/Markdown reports. Pure Python 3.11+ stdlib.
"""

from __future__ import annotations

import argparse
import json
import os
import struct
import subprocess
import sys
import tempfile
import time
from dataclasses import dataclass
from pathlib import Path
from typing import Any, Sequence

_THIS_DIR = Path(__file__).resolve().parent
if str(_THIS_DIR) not in sys.path:
    sys.path.insert(0, str(_THIS_DIR))

import vj_v15_ppc_isa_decoder as dec  # noqa: E402
import vj_v15_ppc_to_cpp20_emitter as em  # noqa: E402

FORBIDDEN_DIR_NAMES = frozenset({"src", "include", "assets"})


@dataclass(frozen=True, slots=True)
class DolTextSegment:
    file_offset: int
    vaddr: int
    data: bytes

    @property
    def end_vaddr(self) -> int:
        return self.vaddr + len(self.data)


@dataclass(slots=True)
class InMemoryGcDol:
    game_id: str
    revision: int
    dol_offset: int
    entry_point: int
    text_segments: list[DolTextSegment]

    def read_words(self, start_pc: int, end_pc: int) -> tuple[int, ...] | None:
        if end_pc <= start_pc or ((start_pc | end_pc) & 3) != 0:
            return None
        for seg in self.text_segments:
            if seg.vaddr <= start_pc and end_pc <= seg.end_vaddr:
                off = start_pc - seg.vaddr
                byte_len = end_pc - start_pc
                return struct.unpack(f">{byte_len // 4}I", seg.data[off : off + byte_len])
        return None


def validate_pipeline_out_dir(out_dir: Path | str) -> Path:
    """Enforce that AOT output stays in build/ or a temporary directory, never src/include/assets."""
    p = Path(out_dir)
    lower_parts = {part.lower() for part in p.parts}
    blocked = lower_parts.intersection(FORBIDDEN_DIR_NAMES)
    if blocked:
        raise ValueError(f"Refusing to write AOT output into protected directory {sorted(blocked)}: {p}")
    resolved = p.resolve()
    tmp_root = Path(tempfile.gettempdir()).resolve()
    in_tmp = (resolved == tmp_root) or (tmp_root in resolved.parents)
    has_build = "build" in lower_parts
    if not (has_build or in_tmp):
        raise ValueError(f"Output directory must reside under build/ or system temp dir: {p}")
    return p


def parse_gc_iso_in_memory(iso_path: Path | str) -> InMemoryGcDol:
    """Parse GameCube ISO header and DOL .text segments strictly in memory."""
    with Path(iso_path).open("rb") as f:
        disc_hdr = f.read(0x440)
        if len(disc_hdr) < 0x440:
            raise ValueError("Invalid GameCube ISO: file smaller than 0x440-byte disc header")
        game_id = disc_hdr[0:6].decode("ascii", errors="replace").rstrip("\x00")
        revision = disc_hdr[7]
        dol_offset = struct.unpack(">I", disc_hdr[0x420:0x424])[0]
        if dol_offset == 0:
            raise ValueError("Invalid GameCube ISO: DOL offset at 0x420 is zero")

        f.seek(dol_offset)
        dol_hdr = f.read(0x100)
        if len(dol_hdr) < 0x100:
            raise ValueError("Invalid DOL header: truncated")

        text_offsets = struct.unpack(">7I", dol_hdr[0x00:0x1C])
        text_vaddrs = struct.unpack(">7I", dol_hdr[0x48:0x64])
        text_sizes = struct.unpack(">7I", dol_hdr[0x90:0xAC])
        entry_point = struct.unpack(">I", dol_hdr[0xE0:0xE4])[0]

        segments: list[DolTextSegment] = []
        for off, vaddr, sz in zip(text_offsets, text_vaddrs, text_sizes):
            if sz == 0 or vaddr == 0:
                continue
            f.seek(dol_offset + off)
            raw = f.read(sz)
            if len(raw) != sz:
                raise ValueError(f"Truncated DOL .text segment at vaddr 0x{vaddr:08X}")
            segments.append(DolTextSegment(file_offset=off, vaddr=vaddr, data=raw))

    if not segments:
        raise ValueError("No non-empty .text segments found in DOL")

    return InMemoryGcDol(
        game_id=game_id,
        revision=revision,
        dol_offset=dol_offset,
        entry_point=entry_point,
        text_segments=segments,
    )


def _parse_pc(val: Any) -> int | None:
    if isinstance(val, int):
        return val & 0xFFFFFFFF
    if isinstance(val, str):
        s = val.strip()
        try:
            return int(s, 16) if s.lower().startswith("0x") else int(s, 10)
        except ValueError:
            return None
    return None


def load_sdk_hle_pcs(sdk_matches_path: Path | str | None) -> set[int]:
    """Load verified Dolphin SDK HLE entry PCs to skip during AOT emission."""
    if not sdk_matches_path:
        return set()
    p = Path(sdk_matches_path)
    if not p.is_file():
        return set()
    data = json.loads(p.read_text(encoding="utf-8"))
    items: list[Any] = []
    if isinstance(data, list):
        items = data
    elif isinstance(data, dict):
        for key in ("matches", "sdk_matches", "entries", "symbols"):
            if key in data and isinstance(data[key], list):
                items = data[key]
                break
        if not items:
            items = list(data.keys())

    pcs: set[int] = set()
    for item in items:
        pc: int | None = None
        if isinstance(item, dict):
            for key in ("entry_pc", "pc", "addr", "address", "vaddr"):
                if key in item:
                    pc = _parse_pc(item[key])
                    break
        else:
            pc = _parse_pc(item)
        if pc is not None:
            pcs.add(pc)
    return pcs


def load_hotspot_pcs(hotspots_path: Path | str, top_n: int) -> list[int]:
    """Load top-N hot function entry PCs (compatible with work0085 VjV15PcHotspotProfiler JSON)."""
    data = json.loads(Path(hotspots_path).read_text(encoding="utf-8"))
    items: list[Any] = []
    if isinstance(data, list):
        items = data
    elif isinstance(data, dict):
        for key in ("hot_functions", "functions", "entries"):
            if key in data and isinstance(data[key], list):
                items = data[key]
                break
    pcs: list[int] = []
    for item in items:
        pc = _parse_pc(item.get("entry_pc") if isinstance(item, dict) else item)
        if pc is not None and pc not in pcs:
            pcs.append(pc)
        if len(pcs) >= top_n:
            break
    return pcs


def load_allowlist_pcs(allowlist_path: Path | str) -> set[int]:
    """Load verified allowlist PCs (compatible with work0082 aot_verified_allowlist.json)."""
    data = json.loads(Path(allowlist_path).read_text(encoding="utf-8"))
    raw = data.get("verified_entries", []) if isinstance(data, dict) else data
    pcs: set[int] = set()
    for item in raw:
        pc = _parse_pc(item)
        if pc is not None:
            pcs.add(pc)
    return pcs


def select_target_entries(
    all_entries: Sequence[int],
    hle_pcs: set[int],
    mode: str,
    hotspots_path: Path | str | None = None,
    top_n: int = 200,
    allowlist_path: Path | str | None = None,
) -> tuple[list[int], int]:
    """Select functions to compile according to mode while skipping HLE-hooked SDK entries."""
    non_hle = [pc for pc in all_entries if pc not in hle_pcs]
    skipped_hle = len(all_entries) - len(non_hle)
    non_hle_set = set(non_hle)

    if mode == "all":
        return non_hle, skipped_hle
    if mode == "top-n":
        if not hotspots_path:
            raise ValueError("--hotspots is required when --mode top-n")
        hot = load_hotspot_pcs(hotspots_path, top_n)
        selected = [pc for pc in hot if pc in non_hle_set]
        return selected, skipped_hle
    if mode == "allowlist":
        if not allowlist_path:
            raise ValueError("--allowlist is required when --mode allowlist")
        allowed = load_allowlist_pcs(allowlist_path)
        selected = [pc for pc in non_hle if pc in allowed]
        return selected, skipped_hle
    raise ValueError(f"Unsupported compilation mode: {mode}")


def write_msvc_build_scripts(out_dir: Path, manifest: dict[str, Any]) -> None:
    """Emit aot_shards.rsp and build_aot_lib.bat with vswhere-based VS 2022 detection."""
    sources = [s["file"] for s in manifest["shards"]] + [manifest["registry_file"]]
    try:
        runtime_inc = os.path.relpath(_THIS_DIR.parent / "src/runtime", out_dir)
    except ValueError:
        runtime_inc = os.path.join("..", "..", "src", "runtime")
    rsp_lines = [
        "/nologo",
        "/std:c++20",
        "/O2",
        "/W4",
        "/WX",
        "/bigobj",
        "/MD",
        "/utf-8",
        "/MP",
        "/EHsc",
        "/c",
        f'/I"{runtime_inc}"',
        *sources,
    ]
    (out_dir / "aot_shards.rsp").write_text("\n".join(rsp_lines) + "\n", encoding="utf-8")

    bat_lines = [
        "@echo off",
        "setlocal enabledelayedexpansion",
        'set "VSWHERE=%ProgramFiles(x86)%\\Microsoft Visual Studio\\Installer\\vswhere.exe"',
        'if not exist "%VSWHERE%" (',
        "  echo [ERROR] vswhere.exe not found. Please run inside VS 2022 x64 Native Tools Command Prompt.",
        "  exit /b 1",
        ")",
        'for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"',
        'call "%VSDIR%\\VC\\Auxiliary\\Build\\vcvars64.bat" >nul',
        "pushd \"%~dp0\"",
        'if not exist "compiler-temp" mkdir "compiler-temp"',
        'set "TMP=%CD%\\compiler-temp"',
        'set "TEMP=%TMP%"',
        "cl.exe @aot_shards.rsp",
        "if errorlevel 1 exit /b 1",
        "lib.exe /nologo /OUT:vj_aot_new.lib " + " ".join(str(Path(src).with_suffix(".obj")) for src in sources),
        "if errorlevel 1 exit /b 1",
        "move /Y vj_aot_new.lib vj_aot_generated.lib >nul",
        "if errorlevel 1 exit /b 1",
        "echo [OK] Built vj_aot_generated.lib successfully.",
        "popd",
        "endlocal",
    ]
    (out_dir / "build_aot_lib.bat").write_text("\n".join(bat_lines) + "\n", encoding="utf-8", newline="\r\n")


def run_pipeline(
    iso_path: Path | str,
    symbols_path: Path | str,
    out_dir: Path | str = Path("build/generated_aot"),
    mode: str = "all",
    shard_count: int = 16,
    sdk_matches_path: Path | str | None = None,
    hotspots_path: Path | str | None = None,
    top_n: int = 200,
    allowlist_path: Path | str | None = None,
    compile_lib: bool = False,
    include_unhooked_sdk: bool = False,
) -> dict[str, Any]:
    """Run full zero-copyright local AOT static recompilation pipeline."""
    t0 = time.perf_counter()
    validated_out = validate_pipeline_out_dir(out_dir)
    repo = _THIS_DIR.parent
    output = validated_out.resolve()
    if not output.is_relative_to(repo / "build/generated_aot"):
        # The in-process synthetic tests create both their disc and output in temp.
        temp = Path(tempfile.gettempdir()).resolve()
        if (output.is_relative_to(repo) or not output.is_relative_to(temp)
                or not Path(iso_path).resolve().is_relative_to(temp)):
            raise ValueError("Local disc builds must write beneath build/generated_aot")
    if include_unhooked_sdk and sdk_matches_path is not None:
        raise ValueError("Choose either explicit SDK filtering or --include-unhooked-sdk")
    dol = parse_gc_iso_in_memory(iso_path)
    all_entries = dec.load_text_symbols(symbols_path)
    if sdk_matches_path is None:
        sdk_matches_path = Path(symbols_path).with_name("vj_sdk_matches.json")
    elif not Path(sdk_matches_path).is_file():
        raise FileNotFoundError(sdk_matches_path)
    for metadata_path in (Path(symbols_path), Path(sdk_matches_path)):
        if metadata_path.is_file():
            metadata = json.loads(metadata_path.read_text(encoding="utf-8"))
            if isinstance(metadata, dict) and (metadata.get("game_id", dol.game_id) != dol.game_id
                    or metadata.get("revision", dol.revision) != dol.revision):
                raise ValueError(f"Disc identity differs from {metadata_path}")
    sdk_pcs = load_sdk_hle_pcs(sdk_matches_path)

    selected_entries, skipped_hle = select_target_entries(
        all_entries=all_entries,
        hle_pcs=set() if include_unhooked_sdk else sdk_pcs,
        mode=mode,
        hotspots_path=hotspots_path,
        top_n=top_n,
        allowlist_path=allowlist_path,
    )

    known_set = set(all_entries) | sdk_pcs
    next_pc_map = {}
    for seg in dol.text_segments:
        starts = sorted(pc for pc in known_set if seg.vaddr <= pc < seg.end_vaddr)
        next_pc_map.update(zip(starts, starts[1:] + [seg.end_vaddr]))

    deny_paths = [validated_out / "aot_verified_allowlist.json",
                  validated_out.parent / "aot_verified_allowlist.json"]
    if allowlist_path:
        deny_paths.append(Path(allowlist_path))
    denied = set()
    for path in deny_paths:
        if path.is_file():
            verified = json.loads(path.read_text(encoding="utf-8"))
            if isinstance(verified, dict):
                denied.update(_parse_pc(pc) for pc in verified.get("denylist_pcs", []))
    selected_entries = [pc for pc in selected_entries if pc not in denied]

    cfgs: list[dec.PpcFunctionCfg] = []
    total_insns = 0
    supported_insns = 0
    for pc in selected_entries:
        end_pc = next_pc_map.get(pc, pc)
        words = dol.read_words(pc, end_pc)
        if not words:
            continue
        cfg = dec.analyze_function(pc, words, known_set)
        cfgs.append(cfg)
        total_insns += cfg.insn_count
        supported_insns += cfg.insn_count - cfg.unknown_count

    manifest = em.emit_sharded_project(cfgs, out_dir=validated_out, shard_count=shard_count)
    write_msvc_build_scripts(validated_out, manifest)

    compile_status = "SKIPPED_DRY_RUN"
    if compile_lib:
        if os.name == "nt":
            subprocess.run(["cmd.exe", "/c", str(validated_out / "build_aot_lib.bat")], check=True)
            compile_status = "COMPILED"
        else:
            compile_status = "SKIPPED_NON_WINDOWS"

    supported_insns = total_insns - manifest["total_fallbacks"]
    elapsed_ms = round((time.perf_counter() - t0) * 1000.0, 2)
    coverage_pct = round((supported_insns * 100.0 / total_insns), 2) if total_insns else 100.0

    report = {
        "schema_version": 1,
        "game_id": dol.game_id,
        "revision": dol.revision,
        "mode": mode,
        "include_unhooked_sdk": include_unhooked_sdk,
        "total_symbol_entries": len(all_entries),
        "skipped_hle_functions": skipped_hle,
        "denied_functions": len(set(all_entries) & denied),
        "emitted_functions": len(cfgs),
        "total_instructions": total_insns,
        "supported_instructions": supported_insns,
        "insn_coverage_pct": coverage_pct,
        "shard_count": manifest["shard_count"],
        "compile_status": compile_status,
        "elapsed_ms": elapsed_ms,
        "output_dir": str(validated_out),
    }

    (validated_out / "v15_aot_pipeline_report.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    md = "\n".join(
        [
            "# Wave 11 (VjV15) Local AOT Static Recompilation Pipeline Report",
            "",
            f"- GameID / Revision: `{dol.game_id}` (rev {dol.revision})",
            f"- Compilation Mode: `{mode}`",
            f"- Total Symbol Entries: **{len(all_entries)}**",
            f"- Skipped SDK Matches: **{skipped_hle}**",
            f"- Emitted Native C++20 Functions: **{len(cfgs)}**",
            f"- Instruction Coverage: **{coverage_pct}%** ({supported_insns}/{total_insns})",
            f"- Shards Generated: **{manifest['shard_count']}**",
            f"- Compile Status: `{compile_status}`",
            f"- Elapsed: **{elapsed_ms} ms**",
        ]
    ) + "\n"
    (validated_out / "v15_aot_pipeline_report.md").write_text(md, encoding="utf-8")
    return report


def build_synthetic_gc_iso(iso_path: Path) -> tuple[list[int], list[int]]:
    """Construct a minimal valid zero-copyright synthetic GC ISO with 4 PPC functions."""
    text_vaddr = 0x80003100
    dol_offset = 0x1000
    text_file_off = 0x100

    # 4 synthetic functions (each 4 words = 16 bytes)
    funcs = [
        [dec.enc_d(14, 3, 3, 1), dec.enc_d(14, 4, 4, 2), dec.enc_x(31, 3, 3, 4, 266), dec.enc_x(19, 20, 0, 0, 16)],
        [dec.enc_d(14, 3, 0, 7), dec.enc_d(24, 0, 0, 0), dec.enc_d(14, 3, 3, 3), dec.enc_x(19, 20, 0, 0, 16)],
        [dec.enc_psq(56, 1, 3, 0, 0, 0), dec.enc_a(4, 1, 1, 1, 0, 21), dec.enc_psq(60, 1, 3, 0, 0, 8), dec.enc_x(19, 20, 0, 0, 16)],
        [dec.enc_d(14, 3, 0, 99), dec.enc_d(24, 0, 0, 0), dec.enc_d(24, 0, 0, 0), dec.enc_x(19, 20, 0, 0, 16)],
    ]
    all_words = [w for fn in funcs for w in fn]
    text_bytes = struct.pack(f">{len(all_words)}I", *all_words)

    disc_hdr = bytearray(dol_offset)
    disc_hdr[0:6] = b"SYNTH0"
    disc_hdr[7] = 0
    struct.pack_into(">I", disc_hdr, 0x420, dol_offset)

    dol_hdr = bytearray(0x100)
    struct.pack_into(">I", dol_hdr, 0x00, text_file_off)
    struct.pack_into(">I", dol_hdr, 0x48, text_vaddr)
    struct.pack_into(">I", dol_hdr, 0x90, len(text_bytes))
    struct.pack_into(">I", dol_hdr, 0xE0, text_vaddr)

    iso_path.write_bytes(bytes(disc_hdr) + bytes(dol_hdr) + text_bytes)
    entries = [text_vaddr + i * 16 for i in range(4)]
    hle_entries = [entries[3]]  # Mark 4th function as HLE-handled
    return entries, hle_entries


def run_mock_self_test() -> dict[str, Any]:
    """End-to-end offline self-test with synthetic GC ISO, DOL parse, HLE skip, and sharded emit."""
    with tempfile.TemporaryDirectory() as td:
        root = Path(td)
        iso_path = root / "synthetic.iso"
        entries, hle_entries = build_synthetic_gc_iso(iso_path)

        sym_path = root / "vj_text_symbols.json"
        sym_path.write_text(json.dumps({"entries": [f"0x{pc:08X}" for pc in entries]}), encoding="utf-8")

        sdk_path = root / "vj_sdk_matches.json"
        sdk_path.write_text(json.dumps({"matches": [{"entry_pc": f"0x{hle_entries[0]:08X}", "name": "PSVECAdd"}]}), encoding="utf-8")

        out_dir = root / "build" / "generated_aot"
        report = run_pipeline(
            iso_path=iso_path,
            symbols_path=sym_path,
            out_dir=out_dir,
            mode="all",
            shard_count=2,
            sdk_matches_path=sdk_path,
            compile_lib=False,
        )
        assert report["total_symbol_entries"] == 4
        assert report["skipped_hle_functions"] == 1
        assert report["emitted_functions"] == 3
        assert report["insn_coverage_pct"] == 100.0
        assert (out_dir / "build_aot_lib.bat").is_file()
        assert (out_dir / "aot_shards.rsp").is_file()
        assert (out_dir / "v15_aot_pipeline_report.json").is_file()
        assert (out_dir / "v15_aot_pipeline_report.md").is_file()
        # Verify zero .dol files written to output directory
        assert not list(out_dir.glob("*.dol"))

    return {"status": "PASS", "report": report}


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Local Zero-Copyright AOT Static Recompilation Build Pipeline (Wave 11 / VjV15)"
    )
    parser.add_argument("--mock-self-test", action="store_true", help="Run end-to-end synthetic ISO self-test")
    parser.add_argument("--iso", type=Path, help="Path to user's local legally dumped GameCube ISO")
    parser.add_argument("--symbols", type=Path, default=Path("re_data/vj_text_symbols.json"))
    sdk = parser.add_mutually_exclusive_group()
    sdk.add_argument("--sdk-matches", type=Path, help="Exclude entries from this SDK match table")
    sdk.add_argument("--include-unhooked-sdk", action="store_true",
                     help="Emit SDK matches too. Active hooks take precedence at runtime.")
    parser.add_argument("--mode", choices=("all", "top-n", "allowlist"), default="all")
    parser.add_argument("--hotspots", type=Path, default=None)
    parser.add_argument("--top-n", type=int, default=200)
    parser.add_argument("--allowlist", type=Path, default=None)
    parser.add_argument("--shards", type=int, default=16)
    parser.add_argument("--out-dir", type=Path, default=Path("build/generated_aot"))
    parser.add_argument("--dry-run", action="store_true", help="Emit C++20 and scripts without invoking cl.exe")
    parser.add_argument("--compile", action="store_true", help="Invoke MSVC 2022 to compile vj_aot_generated.lib")
    args = parser.parse_args(argv)

    if args.mock_self_test:
        print(json.dumps(run_mock_self_test(), indent=2))
        return 0

    if not args.iso:
        parser.print_help()
        return 0

    if not args.out_dir.resolve().is_relative_to((_THIS_DIR.parent / "build/generated_aot").resolve()):
        parser.error("ISO-derived output must be inside build/generated_aot")
    rep = run_pipeline(
        iso_path=args.iso,
        symbols_path=args.symbols,
        out_dir=args.out_dir,
        mode=args.mode,
        shard_count=args.shards,
        sdk_matches_path=args.sdk_matches,
        include_unhooked_sdk=args.include_unhooked_sdk,
        hotspots_path=args.hotspots,
        top_n=args.top_n,
        allowlist_path=args.allowlist,
        compile_lib=(args.compile and not args.dry_run),
    )
    print(json.dumps(rep, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

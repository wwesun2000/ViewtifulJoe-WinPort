#!/usr/bin/env python3
"""
Pure-Python PE32+ Import Table & Portable Binary Verifier for Viewtiful Joe WinPort.

Parses Windows PE32+ (and PE32) headers, section tables, and Import Directory
DLL names using only Python's standard library `struct` module (zero `pefile`
or third-party dependencies). Verifies that portable Windows `.exe` binaries
depend solely on standard Windows system DLLs + optional Vulkan loader.
"""
from __future__ import annotations

import argparse
import json
import struct
import sys
from dataclasses import asdict, dataclass, field
from pathlib import Path
from typing import Iterable

IMAGE_DOS_SIGNATURE = b"MZ"
IMAGE_NT_SIGNATURE = b"PE\x00\x00"
PE32_MAGIC = 0x010B
PE32PLUS_MAGIC = 0x020B
IMAGE_FILE_MACHINE_AMD64 = 0x8664

STANDARD_SYSTEM_DLLS: frozenset[str] = frozenset({
    "kernel32.dll",
    "kernelbase.dll",
    "ntdll.dll",
    "user32.dll",
    "gdi32.dll",
    "shell32.dll",
    "ole32.dll",
    "oleaut32.dll",
    "advapi32.dll",
    "comdlg32.dll",
    "comctl32.dll",
    "winmm.dll",
    "d3d11.dll",
    "dxgi.dll",
    "d3dcompiler_47.dll",
    "xinput1_4.dll",
    "xinput1_3.dll",
    "xinput9_1_0.dll",
    "dwmapi.dll",
    "shcore.dll",
    "shlwapi.dll",
    "uxtheme.dll",
    "imm32.dll",
    "ws2_32.dll",
    "bcrypt.dll",
    "crypt32.dll",
    "dbghelp.dll",
    "version.dll",
    "setupapi.dll",
    "hid.dll",
    "avrt.dll",
    "mmdevapi.dll",
    "rpcrt4.dll",
    "secur32.dll",
    "ucrtbase.dll",
    "msvcrt.dll",
    "vcruntime140.dll",
    "vcruntime140_1.dll",
    "msvcp140.dll",
    "msvcp140_1.dll",
    "msvcp140_2.dll",
    "concrt140.dll",
    "vulkan-1.dll",
})

BANNED_DEBUG_OR_NONPORTABLE_DLLS: frozenset[str] = frozenset({
    "vcruntime140d.dll",
    "vcruntime140_1d.dll",
    "msvcp140d.dll",
    "msvcp140_1d.dll",
    "ucrtbased.dll",
    "mfc140ud.dll",
    "libgcc_s_seh-1.dll",
    "libstdc++-6.dll",
    "libwinpthread-1.dll",
    "cygwin1.dll",
    "msys-2.0.dll",
})

API_SET_PREFIXES: tuple[str, ...] = (
    "api-ms-win-",
    "ext-ms-win-",
)


@dataclass
class PeSection:
    name: str
    virtual_size: int
    virtual_address: int
    raw_size: int
    raw_ptr: int


@dataclass
class PeImportAuditResult:
    ok: bool
    path: str
    pe_format: str = "UNKNOWN"
    machine: int = 0
    section_count: int = 0
    imported_dlls: list[str] = field(default_factory=list)
    allowed_dlls: list[str] = field(default_factory=list)
    disallowed_dlls: list[str] = field(default_factory=list)
    banned_dlls: list[str] = field(default_factory=list)
    errors: list[str] = field(default_factory=list)


def _rva_to_offset(rva: int, sections: list[PeSection]) -> int | None:
    for sec in sections:
        span = max(sec.virtual_size, sec.raw_size)
        if sec.virtual_address <= rva < sec.virtual_address + span:
            delta = rva - sec.virtual_address
            if delta < sec.raw_size:
                return sec.raw_ptr + delta
            return None
    return None


def _read_c_string(data: bytes, offset: int, max_len: int = 260) -> str | None:
    if offset < 0 or offset >= len(data):
        return None
    end = data.find(b"\x00", offset, min(len(data), offset + max_len))
    if end == -1:
        return None
    try:
        return data[offset:end].decode("ascii")
    except UnicodeDecodeError:
        return None


def is_dll_portable_allowed(
    dll_name: str,
    extra_allowed: frozenset[str] = frozenset(),
) -> tuple[bool, bool]:
    """Returns (is_allowed, is_explicitly_banned)."""
    low = dll_name.strip().lower()
    if low in BANNED_DEBUG_OR_NONPORTABLE_DLLS:
        return (False, True)
    if low.endswith("d.dll") and (
        low.startswith("vcruntime") or low.startswith("msvcp") or low.startswith("ucrtbase")
    ):
        return (False, True)
    if low in STANDARD_SYSTEM_DLLS or low in extra_allowed:
        return (True, False)
    if any(low.startswith(prefix) for prefix in API_SET_PREFIXES) and low.endswith(".dll"):
        return (True, False)
    return (False, False)


def parse_pe_imports_bytes(
    data: bytes,
    label: str = "<memory>",
    extra_allowed_dlls: Iterable[str] = (),
    require_pe32plus: bool = True,
) -> PeImportAuditResult:
    result = PeImportAuditResult(ok=False, path=label)
    if len(data) < 0x40 or data[:2] != IMAGE_DOS_SIGNATURE:
        result.errors.append("invalid_dos_mz_header")
        return result

    (e_lfanew,) = struct.unpack_from("<I", data, 0x3C)
    if e_lfanew + 24 > len(data):
        result.errors.append("truncated_nt_header")
        return result

    if data[e_lfanew : e_lfanew + 4] != IMAGE_NT_SIGNATURE:
        result.errors.append("invalid_pe_signature")
        return result

    coff_off = e_lfanew + 4
    machine, num_sections, _ts, _sym_ptr, _sym_cnt, opt_size, _chars = struct.unpack_from(
        "<HHIIIHH", data, coff_off
    )
    result.machine = machine
    result.section_count = num_sections

    opt_off = coff_off + 20
    if opt_size < 2 or opt_off + opt_size > len(data):
        result.errors.append("truncated_optional_header")
        return result

    (magic,) = struct.unpack_from("<H", data, opt_off)
    if magic == PE32PLUS_MAGIC:
        result.pe_format = "PE32+"
        dd_off = opt_off + 112
        num_rva_off = opt_off + 108
    elif magic == PE32_MAGIC:
        result.pe_format = "PE32"
        dd_off = opt_off + 96
        num_rva_off = opt_off + 92
        if require_pe32plus:
            result.errors.append("expected_pe32plus_x64_binary")
    else:
        result.errors.append(f"unsupported_optional_magic:0x{magic:04x}")
        return result

    if num_rva_off + 4 > opt_off + opt_size:
        result.errors.append("optional_header_missing_data_directories")
        return result

    (num_rva_and_sizes,) = struct.unpack_from("<I", data, num_rva_off)
    import_rva = 0
    import_size = 0
    if num_rva_and_sizes >= 2 and dd_off + 16 <= opt_off + opt_size:
        import_rva, import_size = struct.unpack_from("<II", data, dd_off + 8)

    sec_table_off = opt_off + opt_size
    if sec_table_off + num_sections * 40 > len(data):
        result.errors.append("truncated_section_table")
        return result

    sections: list[PeSection] = []
    for i in range(num_sections):
        off = sec_table_off + i * 40
        raw_name = data[off : off + 8].split(b"\x00", 1)[0].decode("ascii", errors="replace")
        vsize, vaddr, raw_sz, raw_ptr = struct.unpack_from("<IIII", data, off + 8)
        sections.append(PeSection(raw_name, vsize, vaddr, raw_sz, raw_ptr))

    extra_set = frozenset(d.strip().lower() for d in extra_allowed_dlls if d.strip())

    if import_rva != 0 and import_size != 0:
        imp_off = _rva_to_offset(import_rva, sections)
        if imp_off is None:
            result.errors.append(f"unmapped_import_directory_rva:0x{import_rva:08x}")
            return result

        seen: set[str] = set()
        cursor = imp_off
        max_descriptors = 1024
        for _ in range(max_descriptors):
            if cursor + 20 > len(data):
                result.errors.append("truncated_import_descriptor")
                return result
            orig_first_thunk, _td, _fwd, name_rva, first_thunk = struct.unpack_from(
                "<IIIII", data, cursor
            )
            if orig_first_thunk == 0 and name_rva == 0 and first_thunk == 0:
                break
            name_off = _rva_to_offset(name_rva, sections)
            if name_off is None:
                result.errors.append(f"unmapped_import_dll_name_rva:0x{name_rva:08x}")
                return result
            dll_name = _read_c_string(data, name_off)
            if not dll_name:
                result.errors.append(f"invalid_import_dll_name_at:0x{name_off:x}")
                return result
            low = dll_name.lower()
            if low not in seen:
                seen.add(low)
                result.imported_dlls.append(dll_name)
                allowed, banned = is_dll_portable_allowed(dll_name, extra_set)
                if banned:
                    result.banned_dlls.append(dll_name)
                    result.disallowed_dlls.append(dll_name)
                elif allowed:
                    result.allowed_dlls.append(dll_name)
                else:
                    result.disallowed_dlls.append(dll_name)
            cursor += 20

    if result.banned_dlls:
        result.errors.append("banned_dll_imports:" + ",".join(result.banned_dlls))
    if result.disallowed_dlls:
        non_banned = [d for d in result.disallowed_dlls if d not in result.banned_dlls]
        if non_banned:
            result.errors.append("non_portable_dll_imports:" + ",".join(non_banned))

    result.ok = len(result.errors) == 0
    return result


def audit_pe_file(
    exe_path: Path,
    extra_allowed_dlls: Iterable[str] = (),
    require_pe32plus: bool = True,
) -> PeImportAuditResult:
    p = exe_path.resolve()
    if not p.is_file():
        return PeImportAuditResult(ok=False, path=str(p), errors=["file_not_found"])
    return parse_pe_imports_bytes(
        p.read_bytes(),
        label=str(p),
        extra_allowed_dlls=extra_allowed_dlls,
        require_pe32plus=require_pe32plus,
    )


def main(argv: Iterable[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Pure-Python PE32+ Import Table & Portable Binary Verifier"
    )
    parser.add_argument("--exe", type=Path, default=None, help="Path to a single .exe binary")
    parser.add_argument("--dir", type=Path, default=None, help="Directory to scan for .exe binaries")
    parser.add_argument("--allow-dll", action="append", default=[], help="Extra allowed DLL name")
    parser.add_argument("--allow-pe32", action="store_true", help="Permit 32-bit PE32 binaries")
    args = parser.parse_args(list(argv) if argv is not None else None)

    targets: list[Path] = []
    if args.exe is not None:
        targets.append(args.exe)
    if args.dir is not None:
        targets.extend(sorted(args.dir.rglob("*.exe")))
    if not targets:
        parser.error("Provide --exe or --dir")

    reports = [
        asdict(audit_pe_file(t, extra_allowed_dlls=args.allow_dll, require_pe32plus=not args.allow_pe32))
        for t in targets
    ]
    all_ok = all(r["ok"] for r in reports)
    print(json.dumps({"ok": all_ok, "checked_count": len(reports), "results": reports}, indent=2))
    return 0 if all_ok else 1


if __name__ == "__main__":
    sys.exit(main())

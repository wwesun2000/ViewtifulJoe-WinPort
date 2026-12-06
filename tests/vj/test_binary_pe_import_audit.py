#!/usr/bin/env python3
"""Unit tests for tools/vj_binary_pe_import_audit.py."""
from __future__ import annotations

import struct
import sys
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
TOOLS_DIR = REPO_ROOT / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import vj_binary_pe_import_audit as audit  # noqa: E402


def build_synthetic_pe32plus(dll_names: list[str], pe32plus: bool = True) -> bytes:
    """Builds a minimal valid PE32+ (or PE32) binary with an .idata Import Directory."""
    e_lfanew = 0x80
    dos_hdr = bytearray(e_lfanew)
    dos_hdr[0:2] = b"MZ"
    struct.pack_into("<I", dos_hdr, 0x3C, e_lfanew)

    # .idata section layout
    idata_rva = 0x2000
    idata_raw_ptr = 0x200

    # Descriptor table: (N + 1) * 20 bytes, followed by NUL-terminated DLL names
    desc_bytes_len = (len(dll_names) + 1) * 20
    str_cursor = desc_bytes_len
    descriptors = bytearray()
    strings = bytearray()
    for name in dll_names:
        name_rva = idata_rva + str_cursor
        descriptors += struct.pack("<IIIII", 0, 0, 0, name_rva, 0)
        encoded = name.encode("ascii") + b"\x00"
        strings += encoded
        str_cursor += len(encoded)
    descriptors += b"\x00" * 20  # Null terminator descriptor

    idata_content = bytes(descriptors + strings)
    idata_raw_size = ((len(idata_content) + 0x1FF) // 0x200) * 0x200
    idata_padded = idata_content + b"\x00" * (idata_raw_size - len(idata_content))

    opt_size = 240 if pe32plus else 224
    opt = bytearray(opt_size)
    if pe32plus:
        struct.pack_into("<H", opt, 0, audit.PE32PLUS_MAGIC)
        struct.pack_into("<I", opt, 108, 16)  # NumberOfRvaAndSizes
        struct.pack_into("<II", opt, 112 + 8, idata_rva, len(descriptors))
    else:
        struct.pack_into("<H", opt, 0, audit.PE32_MAGIC)
        struct.pack_into("<I", opt, 92, 16)
        struct.pack_into("<II", opt, 96 + 8, idata_rva, len(descriptors))

    pe_sig = b"PE\x00\x00"
    coff = struct.pack("<HHIIIHH", audit.IMAGE_FILE_MACHINE_AMD64, 1, 0, 0, 0, opt_size, 0x0022)

    sec_hdr = bytearray(40)
    sec_hdr[0:6] = b".idata"
    struct.pack_into("<IIII", sec_hdr, 8, len(idata_content), idata_rva, idata_raw_size, idata_raw_ptr)

    headers = bytes(dos_hdr) + pe_sig + coff + bytes(opt) + bytes(sec_hdr)
    assert len(headers) <= idata_raw_ptr
    headers_padded = headers + b"\x00" * (idata_raw_ptr - len(headers))
    return headers_padded + idata_padded


class TestBinaryPeImportAudit(unittest.TestCase):
    def test_portable_system_and_vulkan_imports_pass(self) -> None:
        pe_bytes = build_synthetic_pe32plus([
            "KERNEL32.dll",
            "USER32.dll",
            "GDI32.dll",
            "d3d11.dll",
            "dxgi.dll",
            "vulkan-1.dll",
            "XINPUT1_4.dll",
            "api-ms-win-crt-runtime-l1-1-0.dll",
        ])
        res = audit.parse_pe_imports_bytes(pe_bytes, label="vj_port.exe")
        self.assertTrue(res.ok, res.errors)
        self.assertEqual(res.pe_format, "PE32+")
        self.assertEqual(res.section_count, 1)
        self.assertEqual(len(res.imported_dlls), 8)
        self.assertEqual(res.banned_dlls, [])
        self.assertEqual(res.disallowed_dlls, [])

    def test_banned_debug_crt_detected(self) -> None:
        pe_bytes = build_synthetic_pe32plus([
            "KERNEL32.dll",
            "VCRUNTIME140D.dll",
            "ucrtbased.dll",
        ])
        res = audit.parse_pe_imports_bytes(pe_bytes, label="vj_debug.exe")
        self.assertFalse(res.ok)
        self.assertIn("VCRUNTIME140D.dll", res.banned_dlls)
        self.assertIn("ucrtbased.dll", res.banned_dlls)

    def test_non_portable_third_party_dll_rejected(self) -> None:
        pe_bytes = build_synthetic_pe32plus([
            "KERNEL32.dll",
            "Qt6Core.dll",
            "libstdc++-6.dll",
        ])
        res = audit.parse_pe_imports_bytes(pe_bytes, label="nonportable.exe")
        self.assertFalse(res.ok)
        self.assertIn("Qt6Core.dll", res.disallowed_dlls)
        self.assertIn("libstdc++-6.dll", res.banned_dlls)

    def test_extra_allowlist_and_cli_execution(self) -> None:
        pe_bytes = build_synthetic_pe32plus(["KERNEL32.dll", "custom_helper.dll"])
        with tempfile.TemporaryDirectory() as tmp:
            exe_path = Path(tmp) / "vj_port.exe"
            exe_path.write_bytes(pe_bytes)

            fail_rc = audit.main(["--exe", str(exe_path)])
            self.assertEqual(fail_rc, 1)

            pass_rc = audit.main(["--exe", str(exe_path), "--allow-dll", "custom_helper.dll"])
            self.assertEqual(pass_rc, 0)

    def test_invalid_headers_and_pe32_rejection(self) -> None:
        bad = audit.parse_pe_imports_bytes(b"NOT_A_PE_FILE")
        self.assertFalse(bad.ok)
        self.assertIn("invalid_dos_mz_header", bad.errors)

        pe32 = build_synthetic_pe32plus(["KERNEL32.dll"], pe32plus=False)
        res32 = audit.parse_pe_imports_bytes(pe32, require_pe32plus=True)
        self.assertFalse(res32.ok)
        self.assertIn("expected_pe32plus_x64_binary", res32.errors)


if __name__ == "__main__":
    unittest.main()

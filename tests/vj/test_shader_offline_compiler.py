#!/usr/bin/env python3
"""Unit tests for tools/vj_shader_offline_compiler.py (pure-Python SPIR-V validator)."""

from __future__ import annotations

import pathlib
import struct
import sys
import tempfile
import unittest
from typing import List

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools"))

import vj_shader_offline_compiler as spv_val  # noqa: E402


def encode_inst(opcode: int, *operands: int) -> List[int]:
    wc = 1 + len(operands)
    return [((wc & 0xFFFF) << 16) | (opcode & 0xFFFF), *operands]


def encode_string_words(text: str) -> List[int]:
    raw = text.encode("utf-8") + b"\x00"
    while len(raw) % 4 != 0:
        raw += b"\x00"
    return [struct.unpack("<I", raw[i : i + 4])[0] for i in range(0, len(raw), 4)]


def build_minimal_valid_spv(stage_model: int = 0, include_push_const: bool = False) -> List[int]:
    """Constructs a minimal valid SPIR-V 1.0 module with Shader capability, main entry, binding (0,0)."""
    words: List[int] = [
        spv_val.SPIRV_MAGIC,
        0x00010000,  # SPIR-V 1.0
        0x00000000,  # generator
        16,          # bound
        0,           # schema
    ]
    words += encode_inst(spv_val.OP_CAPABILITY, 1)  # Shader
    words += encode_inst(spv_val.OP_MEMORY_MODEL, 0, 1)  # Logical, GLSL450
    words += encode_inst(spv_val.OP_ENTRY_POINT, stage_model, 2, *encode_string_words("main"))
    # Decorate UBO var %5 with set=0, binding=0
    words += encode_inst(spv_val.OP_DECORATE, 5, spv_val.DECORATION_DESCRIPTOR_SET, 0)
    words += encode_inst(spv_val.OP_DECORATE, 5, spv_val.DECORATION_BINDING, 0)
    words += encode_inst(spv_val.OP_MEMBER_DECORATE, 3, 0, spv_val.DECORATION_OFFSET, 0)
    words += encode_inst(spv_val.OP_MEMBER_DECORATE, 3, 1, spv_val.DECORATION_OFFSET, 64)
    words += encode_inst(spv_val.OP_TYPE_POINTER, 4, 2, 3)  # Uniform -> struct %3
    words += encode_inst(spv_val.OP_VARIABLE, 4, 5, 2)      # %5 Uniform

    if include_push_const:
        words += encode_inst(spv_val.OP_MEMBER_DECORATE, 6, 0, spv_val.DECORATION_OFFSET, 0)
        words += encode_inst(spv_val.OP_TYPE_POINTER, 7, 9, 6)  # PushConstant -> struct %6
        words += encode_inst(spv_val.OP_VARIABLE, 7, 8, 9)      # %8 PushConstant
    return words


class TestShaderOfflineCompiler(unittest.TestCase):
    def test_valid_vertex_and_push_constant_contract(self) -> None:
        words = build_minimal_valid_spv(stage_model=0, include_push_const=True)
        contract = {
            "stage": "Vertex",
            "entry": "main",
            "required_bindings": [(0, 0)],
            "require_push_constant": True,
        }
        rep = spv_val.validate_spv_words("kTestVertSpv", words, len(words), contract)
        self.assertTrue(rep.valid, rep.errors)
        self.assertEqual(rep.version, "1.0")
        self.assertIn("Shader", rep.capabilities)
        self.assertEqual(rep.entry_points, [{"stage": "Vertex", "name": "main"}])
        self.assertEqual(len(rep.bindings), 1)
        self.assertEqual(rep.bindings[0].descriptor_set, 0)
        self.assertEqual(rep.bindings[0].binding, 0)
        self.assertEqual(rep.bindings[0].struct_max_offset, 64)
        self.assertEqual(len(rep.push_constant_vars), 1)

    def test_rejects_bad_magic_and_nonzero_schema(self) -> None:
        bad_magic = build_minimal_valid_spv()
        bad_magic[0] = 0xDEADBEEF
        rep1 = spv_val.validate_spv_words("kBadMagicSpv", bad_magic)
        self.assertFalse(rep1.valid)
        self.assertTrue(any("magic" in e for e in rep1.errors))

        bad_schema = build_minimal_valid_spv()
        bad_schema[4] = 1
        rep2 = spv_val.validate_spv_words("kBadSchemaSpv", bad_schema)
        self.assertFalse(rep2.valid)
        self.assertTrue(any("schema" in e for e in rep2.errors))

    def test_rejects_truncated_stream_and_missing_binding(self) -> None:
        trunc = build_minimal_valid_spv()[:-1]
        rep_trunc = spv_val.validate_spv_words("kTruncSpv", trunc)
        self.assertFalse(rep_trunc.valid)
        self.assertTrue(any("truncated" in e for e in rep_trunc.errors))

        valid_frag = build_minimal_valid_spv(stage_model=4)
        strict_contract = {"stage": "Fragment", "entry": "main", "required_bindings": [(0, 0), (0, 1)]}
        rep_missing = spv_val.validate_spv_words("kMissingBindSpv", valid_frag, len(valid_frag), strict_contract)
        self.assertFalse(rep_missing.valid)
        self.assertTrue(any("binding=1" in e for e in rep_missing.errors))

    def test_header_parser_and_length_mismatch(self) -> None:
        words = build_minimal_valid_spv(stage_model=4)
        hex_body = ", ".join(f"0x{w:08X}u" for w in words)
        good_hdr = f"namespace test {{\ninline constexpr uint32_t kBlitFragSpv[{len(words)}] = {{ {hex_body} }};\n}}\n"
        bad_hdr = f"namespace test {{\ninline constexpr uint32_t kBlitFragSpv[{len(words) + 1}] = {{ {hex_body} }};\n}}\n"

        with tempfile.TemporaryDirectory() as tmpdir:
            tmp = pathlib.Path(tmpdir)
            p_good = tmp / "good.hpp"
            p_bad = tmp / "bad.hpp"
            p_good.write_text(good_hdr, encoding="utf-8")
            p_bad.write_text(bad_hdr, encoding="utf-8")

            res_good = spv_val.validate_header_file(p_good)
            self.assertTrue(res_good["all_valid"])
            self.assertEqual(res_good["shader_count"], 1)

            res_bad = spv_val.validate_header_file(p_bad)
            self.assertFalse(res_bad["all_valid"])


if __name__ == "__main__":
    unittest.main()

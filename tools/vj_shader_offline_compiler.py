#!/usr/bin/env python3
"""Pure-Python SPIR-V 1.0+ shader header validator and Vulkan host binding cross-checker.

Parses C++ SPIR-V uint32_t arrays (such as include/ngc_vulkan_shaders.hpp) and validates:
  - SPIR-V magic (0x07230203), version, bound, schema == 0
  - Instruction stream framing and result-ID bounds
  - Required OpCapability (Shader), OpMemoryModel, and OpEntryPoint
  - Descriptor set/binding and PushConstant/UBO layout cross-check against Vulkan host contracts
"""

from __future__ import annotations

import argparse
import json
import pathlib
import re
import struct
import sys
from dataclasses import asdict, dataclass, field
from typing import Any, Dict, List, Optional, Sequence, Set, Tuple

SPIRV_MAGIC = 0x07230203

# Core SPIR-V opcodes
OP_MEMORY_MODEL = 14
OP_ENTRY_POINT = 15
OP_EXECUTION_MODE = 16
OP_CAPABILITY = 17
OP_TYPE_STRUCT = 30
OP_TYPE_POINTER = 32
OP_VARIABLE = 59
OP_DECORATE = 71
OP_MEMBER_DECORATE = 72

# Core SPIR-V capabilities
CAPABILITY_NAMES: Dict[int, str] = {
    0: "Matrix",
    1: "Shader",
    2: "Geometry",
    3: "Tessellation",
    17: "Image1D",
    44: "Sampled1D",
}

# Core SPIR-V execution models
EXECUTION_MODEL_NAMES: Dict[int, str] = {
    0: "Vertex",
    1: "TessellationControl",
    2: "TessellationEvaluation",
    3: "Geometry",
    4: "Fragment",
    5: "GLCompute",
    6: "Kernel",
}

# Core SPIR-V storage classes
STORAGE_CLASS_NAMES: Dict[int, str] = {
    0: "UniformConstant",
    1: "Input",
    2: "Uniform",
    3: "Output",
    7: "Function",
    9: "PushConstant",
    12: "StorageBuffer",
}

# Core SPIR-V decorations
DECORATION_BLOCK = 2
DECORATION_LOCATION = 30
DECORATION_BINDING = 33
DECORATION_DESCRIPTOR_SET = 34
DECORATION_OFFSET = 35

ARRAY_HEADER_RE = re.compile(
    r"inline\s+constexpr\s+uint32_t\s+(k[A-Za-z0-9_]+)\s*\[\s*(\d+)\s*\]\s*=\s*\{([^}]*)\}\s*;",
    re.DOTALL,
)
WORD_LITERAL_RE = re.compile(r"0x[0-9A-Fa-f]+u?|\b\d+u?\b")


@dataclass
class DescriptorBindingInfo:
    var_id: int
    storage_class: str
    descriptor_set: Optional[int] = None
    binding: Optional[int] = None
    struct_max_offset: Optional[int] = None


@dataclass
class SpvShaderReport:
    name: str
    word_count: int
    declared_length: Optional[int] = None
    valid: bool = True
    version: str = ""
    bound: int = 0
    schema: int = 0
    capabilities: List[str] = field(default_factory=list)
    entry_points: List[Dict[str, str]] = field(default_factory=list)
    bindings: List[DescriptorBindingInfo] = field(default_factory=list)
    push_constant_vars: List[DescriptorBindingInfo] = field(default_factory=list)
    errors: List[str] = field(default_factory=list)
    warnings: List[str] = field(default_factory=list)


# Expected binding contract for ngc_vulkan_shaders.hpp paired with src/gfx/vj_vulkan_host.hpp
DEFAULT_HOST_SHADER_CONTRACT: Dict[str, Dict[str, Any]] = {
    "kGxTevVertSpv": {"stage": "Vertex", "entry": "main", "required_bindings": [(0, 0)]},
    "kGxTevFragSpv": {"stage": "Fragment", "entry": "main", "required_bindings": [(0, 0), (0, 1)]},
    "kFxaaVertSpv": {"stage": "Vertex", "entry": "main", "required_bindings": []},
    "kBlitFragSpv": {"stage": "Fragment", "entry": "main", "required_bindings": [(0, 0)]},
    "kFxaaFragSpv": {"stage": "Fragment", "entry": "main", "required_bindings": [(0, 0)]},
}


def decode_spv_string(words: Sequence[int]) -> Tuple[str, int]:
    """Decode a null-terminated little-endian SPIR-V literal string."""
    raw = bytearray()
    consumed = 0
    for w in words:
        consumed += 1
        chunk = struct.pack("<I", w & 0xFFFFFFFF)
        nul = chunk.find(0)
        if nul != -1:
            raw.extend(chunk[:nul])
            return raw.decode("utf-8", errors="replace"), consumed
        raw.extend(chunk)
    return raw.decode("utf-8", errors="replace"), consumed


def parse_spv_header_text(header_text: str) -> List[Tuple[str, int, List[int]]]:
    """Extract (array_name, declared_len, words) tuples from a C++ SPIR-V header."""
    results: List[Tuple[str, int, List[int]]] = []
    for match in ARRAY_HEADER_RE.finditer(header_text):
        name = match.group(1)
        declared_len = int(match.group(2))
        body = match.group(3)
        words: List[int] = []
        for tok in WORD_LITERAL_RE.findall(body):
            clean = tok.rstrip("uU")
            words.append(int(clean, 0) & 0xFFFFFFFF)
        results.append((name, declared_len, words))
    return results


def parse_vulkan_host_constants(host_header_text: str) -> Dict[str, Any]:
    """Extract key static constexpr rendering invariants from src/gfx/vj_vulkan_host.hpp."""
    constants: Dict[str, Any] = {}
    for m in re.finditer(
        r"static\s+constexpr\s+(?:float|bool|uint32_t|int32_t)\s+(\w+)\s*\(\s*\)\s*noexcept\s*\{\s*return\s+([^;]+);\s*\}",
        host_header_text,
    ):
        constants[m.group(1)] = m.group(2).strip()
    return constants


def validate_spv_words(
    name: str,
    words: Sequence[int],
    declared_length: Optional[int] = None,
    contract: Optional[Dict[str, Any]] = None,
) -> SpvShaderReport:
    report = SpvShaderReport(name=name, word_count=len(words), declared_length=declared_length)

    if declared_length is not None and declared_length != len(words):
        report.errors.append(
            f"declared array length {declared_length} does not match actual word count {len(words)}"
        )

    if len(words) < 5:
        report.errors.append(f"SPIR-V binary too short ({len(words)} words < 5-word header)")
        report.valid = False
        return report

    magic, version_word, _gen_magic, bound, schema = words[0], words[1], words[2], words[3], words[4]
    if magic != SPIRV_MAGIC:
        report.errors.append(f"invalid SPIR-V magic 0x{magic:08X} (expected 0x{SPIRV_MAGIC:08X})")

    major = (version_word >> 16) & 0xFF
    minor = (version_word >> 8) & 0xFF
    hi_pad = (version_word >> 24) & 0xFF
    lo_pad = version_word & 0xFF
    report.version = f"{major}.{minor}"
    if hi_pad != 0 or lo_pad != 0 or major != 1 or minor > 6:
        report.errors.append(f"unsupported or malformed SPIR-V version word 0x{version_word:08X}")

    report.bound = bound
    report.schema = schema
    if bound == 0:
        report.errors.append("SPIR-V ID bound must be > 0")
    if schema != 0:
        report.errors.append(f"SPIR-V reserved schema must be 0 (got {schema})")

    if report.errors:
        report.valid = False
        return report

    has_memory_model = False
    decorations: Dict[int, Dict[int, int]] = {}
    member_offsets: Dict[int, List[int]] = {}
    ptr_types: Dict[int, Tuple[int, int]] = {}  # type_id -> (storage_class, pointee_type_id)
    variables: List[Tuple[int, int, int]] = []  # (var_id, ptr_type_id, storage_class)

    idx = 5
    n = len(words)
    while idx < n:
        inst = words[idx]
        wc = (inst >> 16) & 0xFFFF
        op = inst & 0xFFFF
        if wc == 0:
            report.errors.append(f"zero word-count instruction at word {idx}")
            break
        if idx + wc > n:
            report.errors.append(
                f"truncated instruction (opcode={op}, word_count={wc}) at word {idx} of {n}"
            )
            break

        operands = words[idx + 1 : idx + wc]

        if op == OP_CAPABILITY and len(operands) >= 1:
            cap_id = operands[0]
            cap_name = CAPABILITY_NAMES.get(cap_id, f"Cap_{cap_id}")
            if cap_name not in report.capabilities:
                report.capabilities.append(cap_name)
        elif op == OP_MEMORY_MODEL and len(operands) >= 2:
            has_memory_model = True
        elif op == OP_ENTRY_POINT and len(operands) >= 3:
            exec_model = EXECUTION_MODEL_NAMES.get(operands[0], f"Model_{operands[0]}")
            func_id = operands[1]
            if func_id == 0 or func_id >= bound:
                report.errors.append(f"OpEntryPoint function id {func_id} out of bound {bound}")
            entry_name, _ = decode_spv_string(operands[2:])
            report.entry_points.append({"stage": exec_model, "name": entry_name})
        elif op == OP_DECORATE and len(operands) >= 2:
            target_id, dec = operands[0], operands[1]
            if target_id >= bound:
                report.errors.append(f"OpDecorate target id {target_id} >= bound {bound}")
            val = operands[2] if len(operands) >= 3 else 1
            decorations.setdefault(target_id, {})[dec] = val
        elif op == OP_MEMBER_DECORATE and len(operands) >= 4:
            struct_id, _member, dec, val = operands[0], operands[1], operands[2], operands[3]
            if dec == DECORATION_OFFSET:
                member_offsets.setdefault(struct_id, []).append(val)
        elif op == OP_TYPE_POINTER and len(operands) >= 3:
            res_id, storage_class, pointee = operands[0], operands[1], operands[2]
            if res_id >= bound:
                report.errors.append(f"OpTypePointer result id {res_id} >= bound {bound}")
            ptr_types[res_id] = (storage_class, pointee)
        elif op == OP_VARIABLE and len(operands) >= 3:
            ptr_type_id, res_id, storage_class = operands[0], operands[1], operands[2]
            if res_id >= bound:
                report.errors.append(f"OpVariable result id {res_id} >= bound {bound}")
            variables.append((res_id, ptr_type_id, storage_class))

        idx += wc

    if "Shader" not in report.capabilities:
        report.errors.append("missing required OpCapability Shader")
    if not has_memory_model:
        report.errors.append("missing required OpMemoryModel")
    if not report.entry_points:
        report.errors.append("missing required OpEntryPoint")

    # Resolve descriptor bindings & push constant blocks
    observed_bindings: Set[Tuple[int, int]] = set()
    for var_id, ptr_type_id, storage_class in variables:
        sc_name = STORAGE_CLASS_NAMES.get(storage_class, f"SC_{storage_class}")
        dec_map = decorations.get(var_id, {})
        pointee_id = ptr_types.get(ptr_type_id, (storage_class, 0))[1]
        offsets = member_offsets.get(pointee_id, [])
        max_off = max(offsets) if offsets else None

        if storage_class == 9:  # PushConstant
            report.push_constant_vars.append(
                DescriptorBindingInfo(
                    var_id=var_id,
                    storage_class=sc_name,
                    struct_max_offset=max_off,
                )
            )
        elif DECORATION_BINDING in dec_map or DECORATION_DESCRIPTOR_SET in dec_map:
            dset = dec_map.get(DECORATION_DESCRIPTOR_SET, 0)
            bind = dec_map.get(DECORATION_BINDING, 0)
            observed_bindings.add((dset, bind))
            report.bindings.append(
                DescriptorBindingInfo(
                    var_id=var_id,
                    storage_class=sc_name,
                    descriptor_set=dset,
                    binding=bind,
                    struct_max_offset=max_off,
                )
            )

    # Cross-check against host contract if provided
    if contract is not None:
        exp_stage = contract.get("stage")
        exp_entry = contract.get("entry")
        if exp_stage and exp_entry:
            matched = any(
                ep["stage"] == exp_stage and ep["name"] == exp_entry
                for ep in report.entry_points
            )
            if not matched:
                report.errors.append(
                    f"entry point mismatch: expected ({exp_stage}, '{exp_entry}'), "
                    f"observed {report.entry_points}"
                )
        for req_pair in contract.get("required_bindings", []):
            pair = (int(req_pair[0]), int(req_pair[1]))
            if pair not in observed_bindings:
                report.errors.append(
                    f"missing required descriptor binding (set={pair[0]}, binding={pair[1]})"
                )
        if contract.get("require_push_constant") and not report.push_constant_vars:
            report.errors.append("missing required PushConstant block")

    report.valid = len(report.errors) == 0
    return report


def validate_header_file(
    header_path: pathlib.Path,
    host_header_path: Optional[pathlib.Path] = None,
    contracts: Optional[Dict[str, Dict[str, Any]]] = None,
) -> Dict[str, Any]:
    text = header_path.read_text(encoding="utf-8")
    parsed_arrays = parse_spv_header_text(text)
    active_contracts = contracts if contracts is not None else DEFAULT_HOST_SHADER_CONTRACT

    shader_reports: List[SpvShaderReport] = []
    for name, declared_len, words in parsed_arrays:
        shader_reports.append(
            validate_spv_words(
                name=name,
                words=words,
                declared_length=declared_len,
                contract=active_contracts.get(name),
            )
        )

    host_constants: Dict[str, Any] = {}
    if host_header_path is not None and host_header_path.exists():
        host_constants = parse_vulkan_host_constants(host_header_path.read_text(encoding="utf-8"))

    all_valid = bool(shader_reports) and all(r.valid for r in shader_reports)
    return {
        "header": header_path.name,
        "shader_count": len(shader_reports),
        "all_valid": all_valid,
        "host_constants": host_constants,
        "shaders": [asdict(r) for r in shader_reports],
    }


def parse_args(argv: Optional[Sequence[str]] = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Pure-Python SPIR-V 1.0 shader header validator and Vulkan binding cross-checker."
    )
    parser.add_argument("--header", required=True, type=pathlib.Path, help="Path to ngc_vulkan_shaders.hpp.")
    parser.add_argument("--host-header", type=pathlib.Path, default=None, help="Optional path to vj_vulkan_host.hpp.")
    parser.add_argument("--format", choices=("json", "text"), default="json", help="Output format.")
    return parser.parse_args(argv)


def main(argv: Optional[Sequence[str]] = None) -> int:
    args = parse_args(argv)
    result = validate_header_file(args.header, args.host_header)
    if args.format == "json":
        sys.stdout.write(json.dumps(result, indent=2, ensure_ascii=False) + "\n")
    else:
        for s in result["shaders"]:
            status = "PASS" if s["valid"] else "FAIL"
            sys.stdout.write(
                f"[{status}] {s['name']}: v{s['version']}, words={s['word_count']}, "
                f"entries={s['entry_points']}, bindings={len(s['bindings'])}, errors={len(s['errors'])}\n"
            )
    return 0 if result["all_valid"] else 1


if __name__ == "__main__":
    raise SystemExit(main())

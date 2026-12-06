#!/usr/bin/env python3
"""Unit tests for tools/vj_gfx_hlsl_spirv_compiler.py."""

from __future__ import annotations

import json
import pathlib
import sys
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
TOOLS_DIR = REPO_ROOT / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import vj_gfx_hlsl_spirv_compiler as verifier  # noqa: E402


VALID_HLSL = """
cbuffer SceneCB : register(b0) {
    float4 tint;
};
Texture2D g_tex0 : register(t0);
SamplerState g_smp0 : register(s0);

struct PsInput {
    float4 pos : SV_POSITION;
    float2 uv  : TEXCOORD0;
};

float4 PSMain(PsInput vtx_data) : SV_TARGET {
    float4 tex_col = g_tex0.Sample(g_smp0, vtx_data.uv);
    return tex_col * tint;
}
"""

VALID_GLSL = """
#version 450
layout(set = 0, binding = 0, std140) uniform SceneUBO {
    vec4 tint;
};
layout(set = 0, binding = 1) uniform sampler2D g_tex0;
layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 frag_color;

void main() {
    frag_color = texture(g_tex0, v_uv) * tint;
}
"""


class TestGfxHlslSpirvCompiler(unittest.TestCase):
    def test_valid_hlsl_and_glsl_parity_pass(self) -> None:
        lang_h, issues_h = verifier.verify_shader_source("valid.hlsl", VALID_HLSL, file_suffix=".hlsl")
        self.assertEqual(lang_h, "hlsl")
        self.assertEqual(issues_h, [])

        lang_g, issues_g = verifier.verify_shader_source("valid.glsl", VALID_GLSL, file_suffix=".glsl")
        self.assertEqual(lang_g, "glsl")
        self.assertEqual(issues_g, [])

    def test_unbalanced_braces_detected(self) -> None:
        bad = "float4 PSMain() : SV_TARGET { return float4(1,1,1,1);"
        _, issues = verifier.verify_shader_source("bad_brace.hlsl", bad, file_suffix=".hlsl")
        codes = {i.code for i in issues}
        self.assertIn("UNBALANCED_BRACES", codes)

    def test_missing_entrypoint_detected(self) -> None:
        bad = "cbuffer B : register(b0) { float4 x; }; float4 helper_only() { return x; }"
        _, issues = verifier.verify_shader_source("no_entry.hlsl", bad, file_suffix=".hlsl")
        codes = {i.code for i in issues}
        self.assertIn("MISSING_ENTRYPOINT", codes)

    def test_duplicate_hlsl_register_detected(self) -> None:
        bad = """
        cbuffer A : register(b0) { float4 a; };
        cbuffer B : register(b0) { float4 b; };
        float4 VSMain() : SV_POSITION { return a + b; }
        """
        _, issues = verifier.verify_shader_source("dup_reg.hlsl", bad, file_suffix=".hlsl")
        codes = {i.code for i in issues}
        self.assertIn("DUPLICATE_REGISTER_BINDING", codes)

    def test_duplicate_glsl_binding_detected(self) -> None:
        bad = """
        #version 450
        layout(set = 0, binding = 1, std140) uniform A { vec4 a; };
        layout(set = 0, binding = 1) uniform sampler2D tex0;
        void main() {}
        """
        _, issues = verifier.verify_shader_source("dup_bind.glsl", bad, file_suffix=".glsl")
        codes = {i.code for i in issues}
        self.assertIn("DUPLICATE_DESCRIPTOR_BINDING", codes)

    def test_hlsl_reserved_keywords_detected(self) -> None:
        bad = """
        float4 PSMain(in float4 uv) : SV_TARGET {
            float4 sample = uv;
            float pass = 1.0;
            return sample * pass;
        }
        """
        _, issues = verifier.verify_shader_source("reserved.hlsl", bad, file_suffix=".hlsl")
        codes = {i.code for i in issues}
        self.assertIn("HLSL_RESERVED_KEYWORD", codes)
        msgs = " ".join(i.message for i in issues)
        self.assertIn("sample", msgs)
        self.assertIn("pass", msgs)
        self.assertIn("in", msgs)

    def test_cpp_raw_string_directory_scan_and_cli_json(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            gfx_dir = root / "src" / "gfx"
            gfx_dir.mkdir(parents=True)
            hpp = gfx_dir / "sample_gen.hpp"
            hpp.write_text(
                'static const char* kHlsl = R"HLSL(\n'
                + VALID_HLSL
                + '\n)HLSL";\n'
                + 'static const char* kGlsl = R"GLSL(\n'
                + VALID_GLSL
                + '\n)GLSL";\n',
                encoding="utf-8",
            )
            out_json = root / "report.json"
            rc = verifier.main([str(gfx_dir), "--probe-compilers", "--json-out", str(out_json)])
            self.assertEqual(rc, 0)
            data = json.loads(out_json.read_text(encoding="utf-8"))
            self.assertTrue(data["ok"])
            self.assertEqual(data["hlsl_shaders_checked"], 1)
            self.assertEqual(data["glsl_shaders_checked"], 1)
            self.assertIn("compilers", data)


if __name__ == "__main__":
    unittest.main()

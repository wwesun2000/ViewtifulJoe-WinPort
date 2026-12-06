import json
import pathlib
import sys
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from tools import vj_shader_parity_checker as checker


class TestShaderParityChecker(unittest.TestCase):
    def test_compliant_shader_and_align16_ubo_pass(self):
        compliant_cpp = r'''
#pragma once
#include <cstdint>

struct alignas(16) GoodConstants {
    float uProjection[4][4];
    float uTint[4];
    uint32_t uMode;
    float uPad[3];
};

inline constexpr const char* kGoodPs = R"HLSL(
Texture2D gTex : register(t0);
SamplerState gSamp : register(s0);
struct PSInput {
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
};
float4 ps_main(PSInput pin) : SV_Target {
    float4 texel = gTex.Sample(gSamp, pin.uv);
    return texel;
}
)HLSL";
'''
        with tempfile.TemporaryDirectory() as td:
            fp = pathlib.Path(td) / "good_shader.hpp"
            fp.write_text(compliant_cpp, encoding="utf-8")
            rc = checker.main([str(fp)])
            self.assertEqual(rc, 0)

    def test_detects_forbidden_hlsl_sample_and_pass_and_unbalanced_braces(self):
        bad_cpp = r'''
inline constexpr const char* kBadPs = R"HLSL(
Texture2D gTex : register(t0);
SamplerState gSamp : register(s0);
float4 ps_main(float2 uv : TEXCOORD0) : SV_Target {
    float4 sample = gTex.Sample(gSamp, uv);
    float pass = sample.r;
    return float4(pass, pass, pass, 1.0);
)HLSL";
'''
        with tempfile.TemporaryDirectory() as td:
            fp = pathlib.Path(td) / "bad_shader.hpp"
            out_json = pathlib.Path(td) / "report.json"
            fp.write_text(bad_cpp, encoding="utf-8")

            rc = checker.main([str(fp), "--json-out", str(out_json)])
            self.assertNotEqual(rc, 0)
            rep = json.loads(out_json.read_text(encoding="utf-8"))
            self.assertFalse(rep["ok"])
            codes = {i["code"] for i in rep["issues"]}
            self.assertIn("HLSL_RESERVED_IDENT", codes)
            self.assertIn("UNBALANCED_BRACES", codes)
            messages = " ".join(i["message"] for i in rep["issues"])
            self.assertIn("sample", messages)
            self.assertIn("pass", messages)

    def test_detects_unaligned_16byte_ubo_struct(self):
        bad_ubo = r'''
#include <cstdint>
struct alignas(16) UnpaddedConstants {
    float uColor[3];
    uint32_t uMode;
    float uExtra;
};
'''
        with tempfile.TemporaryDirectory() as td:
            fp = pathlib.Path(td) / "bad_ubo.hpp"
            fp.write_text(bad_ubo, encoding="utf-8")
            rep = checker.audit_paths([fp])
            self.assertFalse(rep["ok"])
            self.assertEqual(rep["issues"][0]["code"], "UBO_ALIGNMENT_PADDING")


if __name__ == "__main__":
    unittest.main()

#include "vj_gx_tev_hlsl_gen.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace vj::gfx {

namespace {

inline uint64_t fnv1a_byte(uint64_t h, uint8_t b) noexcept {
    h ^= static_cast<uint64_t>(b);
    return h * 1099511628211ull;
}

const char* tev_reg_name(TevRegId id) noexcept {
    switch (id) {
        case TevRegId::Prev: return "vj_prev";
        case TevRegId::Reg0: return "vj_reg0";
        case TevRegId::Reg1: return "vj_reg1";
        case TevRegId::Reg2: return "vj_reg2";
    }
    return "vj_prev";
}

const char* color_arg_expr(TevColorArg arg) noexcept {
    switch (arg) {
        case TevColorArg::CPrev: return "vj_prev.rgb";
        case TevColorArg::APrev: return "vj_prev.aaa";
        case TevColorArg::C0:    return "vj_reg0.rgb";
        case TevColorArg::A0:    return "vj_reg0.aaa";
        case TevColorArg::C1:    return "vj_reg1.rgb";
        case TevColorArg::A1:    return "vj_reg1.aaa";
        case TevColorArg::C2:    return "vj_reg2.rgb";
        case TevColorArg::A2:    return "vj_reg2.aaa";
        case TevColorArg::TexC:  return "vj_texel.rgb";
        case TevColorArg::TexA:  return "vj_texel.aaa";
        case TevColorArg::RasC:  return "vj_ras.rgb";
        case TevColorArg::RasA:  return "vj_ras.aaa";
        case TevColorArg::One:   return "float3(1.0, 1.0, 1.0)";
        case TevColorArg::Half:  return "float3(0.5, 0.5, 0.5)";
        case TevColorArg::Konst: return "vj_kc";
        case TevColorArg::Zero:  return "float3(0.0, 0.0, 0.0)";
    }
    return "float3(0.0, 0.0, 0.0)";
}

const char* alpha_arg_expr(TevAlphaArg arg) noexcept {
    switch (arg) {
        case TevAlphaArg::APrev: return "vj_prev.a";
        case TevAlphaArg::A0:    return "vj_reg0.a";
        case TevAlphaArg::A1:    return "vj_reg1.a";
        case TevAlphaArg::A2:    return "vj_reg2.a";
        case TevAlphaArg::TexA:  return "vj_texel.a";
        case TevAlphaArg::RasA:  return "vj_ras.a";
        case TevAlphaArg::Konst: return "vj_ka";
        case TevAlphaArg::Zero:  return "0.0";
    }
    return "0.0";
}

const char* kcolor_sel_expr(TevKColorSel sel) noexcept {
    switch (sel) {
        case TevKColorSel::Const8_8: return "float3(1.0, 1.0, 1.0)";
        case TevKColorSel::Const7_8: return "float3(0.875, 0.875, 0.875)";
        case TevKColorSel::Const6_8: return "float3(0.75, 0.75, 0.75)";
        case TevKColorSel::Const5_8: return "float3(0.625, 0.625, 0.625)";
        case TevKColorSel::Const4_8: return "float3(0.5, 0.5, 0.5)";
        case TevKColorSel::Const3_8: return "float3(0.375, 0.375, 0.375)";
        case TevKColorSel::Const2_8: return "float3(0.25, 0.25, 0.25)";
        case TevKColorSel::Const1_8: return "float3(0.125, 0.125, 0.125)";
        case TevKColorSel::K0:       return "cb_kcolor[0].rgb";
        case TevKColorSel::K1:       return "cb_kcolor[1].rgb";
        case TevKColorSel::K2:       return "cb_kcolor[2].rgb";
        case TevKColorSel::K3:       return "cb_kcolor[3].rgb";
        case TevKColorSel::K0_R:     return "cb_kcolor[0].rrr";
        case TevKColorSel::K1_R:     return "cb_kcolor[1].rrr";
        case TevKColorSel::K2_R:     return "cb_kcolor[2].rrr";
        case TevKColorSel::K3_R:     return "cb_kcolor[3].rrr";
        case TevKColorSel::K0_G:     return "cb_kcolor[0].ggg";
        case TevKColorSel::K1_G:     return "cb_kcolor[1].ggg";
        case TevKColorSel::K2_G:     return "cb_kcolor[2].ggg";
        case TevKColorSel::K3_G:     return "cb_kcolor[3].ggg";
        case TevKColorSel::K0_B:     return "cb_kcolor[0].bbb";
        case TevKColorSel::K1_B:     return "cb_kcolor[1].bbb";
        case TevKColorSel::K2_B:     return "cb_kcolor[2].bbb";
        case TevKColorSel::K3_B:     return "cb_kcolor[3].bbb";
        case TevKColorSel::K0_A:     return "cb_kcolor[0].aaa";
        case TevKColorSel::K1_A:     return "cb_kcolor[1].aaa";
        case TevKColorSel::K2_A:     return "cb_kcolor[2].aaa";
        case TevKColorSel::K3_A:     return "cb_kcolor[3].aaa";
    }
    return "float3(1.0, 1.0, 1.0)";
}

const char* kalpha_sel_expr(TevKAlphaSel sel) noexcept {
    switch (sel) {
        case TevKAlphaSel::Const8_8: return "1.0";
        case TevKAlphaSel::Const7_8: return "0.875";
        case TevKAlphaSel::Const6_8: return "0.75";
        case TevKAlphaSel::Const5_8: return "0.625";
        case TevKAlphaSel::Const4_8: return "0.5";
        case TevKAlphaSel::Const3_8: return "0.375";
        case TevKAlphaSel::Const2_8: return "0.25";
        case TevKAlphaSel::Const1_8: return "0.125";
        case TevKAlphaSel::K0_R:     return "cb_kcolor[0].r";
        case TevKAlphaSel::K1_R:     return "cb_kcolor[1].r";
        case TevKAlphaSel::K2_R:     return "cb_kcolor[2].r";
        case TevKAlphaSel::K3_R:     return "cb_kcolor[3].r";
        case TevKAlphaSel::K0_G:     return "cb_kcolor[0].g";
        case TevKAlphaSel::K1_G:     return "cb_kcolor[1].g";
        case TevKAlphaSel::K2_G:     return "cb_kcolor[2].g";
        case TevKAlphaSel::K3_G:     return "cb_kcolor[3].g";
        case TevKAlphaSel::K0_B:     return "cb_kcolor[0].b";
        case TevKAlphaSel::K1_B:     return "cb_kcolor[1].b";
        case TevKAlphaSel::K2_B:     return "cb_kcolor[2].b";
        case TevKAlphaSel::K3_B:     return "cb_kcolor[3].b";
        case TevKAlphaSel::K0_A:     return "cb_kcolor[0].a";
        case TevKAlphaSel::K1_A:     return "cb_kcolor[1].a";
        case TevKAlphaSel::K2_A:     return "cb_kcolor[2].a";
        case TevKAlphaSel::K3_A:     return "cb_kcolor[3].a";
    }
    return "1.0";
}

const char* bias_suffix(TevBias b) noexcept {
    switch (b) {
        case TevBias::Zero:    return "";
        case TevBias::AddHalf: return " + 0.5";
        case TevBias::SubHalf: return " - 0.5";
    }
    return "";
}

const char* scale_factor(TevScale s) noexcept {
    switch (s) {
        case TevScale::Scale1:  return "1.0";
        case TevScale::Scale2:  return "2.0";
        case TevScale::Scale4:  return "4.0";
        case TevScale::Divide2: return "0.5";
    }
    return "1.0";
}

std::string alpha_cmp_expr(AlphaCompareFunc fn, const char* ref_expr) {
    switch (fn) {
        case AlphaCompareFunc::Never:   return "false";
        case AlphaCompareFunc::Less:    return std::string("(vj_prev.a < ") + ref_expr + ")";
        case AlphaCompareFunc::Equal:   return std::string("(abs(vj_prev.a - ") + ref_expr + ") < 0.002)";
        case AlphaCompareFunc::LEqual:  return std::string("(vj_prev.a <= ") + ref_expr + ")";
        case AlphaCompareFunc::Greater: return std::string("(vj_prev.a > ") + ref_expr + ")";
        case AlphaCompareFunc::NEqual:  return std::string("(abs(vj_prev.a - ") + ref_expr + ") >= 0.002)";
        case AlphaCompareFunc::GEqual:  return std::string("(vj_prev.a >= ") + ref_expr + ")";
        case AlphaCompareFunc::Always:  return "true";
    }
    return "true";
}

void emit_color_op(std::ostringstream& oss, const TevStageDesc& st) {
    const char* op_sign = (st.color_op == TevOp::Sub) ? " - " : " + ";
    if (st.color_op == TevOp::Add || st.color_op == TevOp::Sub) {
        oss << "        vj_cres = ((vj_cd" << op_sign
            << "lerp(vj_ca, vj_cb, vj_cc))" << bias_suffix(st.color_bias)
            << ") * " << scale_factor(st.color_scale) << ";\n";
    } else if (st.color_op == TevOp::CompR8Gt || st.color_op == TevOp::CompR8Eq) {
        const char* cmp = (st.color_op == TevOp::CompR8Gt) ? ">" : "==";
        oss << "        vj_cres = vj_cd + ((vj_ca.r " << cmp << " vj_cb.r) ? vj_cc : float3(0.0, 0.0, 0.0));\n";
    } else if (st.color_op == TevOp::CompGr16Gt || st.color_op == TevOp::CompGr16Eq) {
        const char* cmp = (st.color_op == TevOp::CompGr16Gt) ? ">" : "==";
        oss << "        vj_cres = vj_cd + (((vj_ca.g * 256.0 + vj_ca.r) " << cmp
            << " (vj_cb.g * 256.0 + vj_cb.r)) ? vj_cc : float3(0.0, 0.0, 0.0));\n";
    } else if (st.color_op == TevOp::CompBgr24Gt || st.color_op == TevOp::CompBgr24Eq) {
        const char* cmp = (st.color_op == TevOp::CompBgr24Gt) ? ">" : "==";
        oss << "        vj_cres = vj_cd + (((vj_ca.b * 65536.0 + vj_ca.g * 256.0 + vj_ca.r) " << cmp
            << " (vj_cb.b * 65536.0 + vj_cb.g * 256.0 + vj_cb.r)) ? vj_cc : float3(0.0, 0.0, 0.0));\n";
    } else {
        const char* cmp = (st.color_op == TevOp::CompRgb8Gt) ? ">" : "==";
        oss << "        vj_cres = vj_cd + float3((vj_ca.r " << cmp << " vj_cb.r) ? vj_cc.r : 0.0, "
            << "(vj_ca.g " << cmp << " vj_cb.g) ? vj_cc.g : 0.0, "
            << "(vj_ca.b " << cmp << " vj_cb.b) ? vj_cc.b : 0.0);\n";
    }
    if (st.color_clamp) {
        oss << "        " << tev_reg_name(st.color_dest) << ".rgb = saturate(vj_cres);\n";
    } else {
        oss << "        " << tev_reg_name(st.color_dest) << ".rgb = clamp(vj_cres, -4.0, 4.0);\n";
    }
}

void emit_alpha_op(std::ostringstream& oss, const TevStageDesc& st) {
    const char* op_sign = (st.alpha_op == TevOp::Sub) ? " - " : " + ";
    if (st.alpha_op == TevOp::Add || st.alpha_op == TevOp::Sub) {
        oss << "        vj_ares = ((vj_ad" << op_sign
            << "lerp(vj_aa, vj_ab, vj_ac))" << bias_suffix(st.alpha_bias)
            << ") * " << scale_factor(st.alpha_scale) << ";\n";
    } else {
        const bool is_gt = (st.alpha_op == TevOp::CompR8Gt || st.alpha_op == TevOp::CompGr16Gt ||
                            st.alpha_op == TevOp::CompBgr24Gt || st.alpha_op == TevOp::CompRgb8Gt);
        const char* cmp  = is_gt ? ">" : "==";
        oss << "        vj_ares = vj_ad + ((vj_aa " << cmp << " vj_ab) ? vj_ac : 0.0);\n";
    }
    if (st.alpha_clamp) {
        oss << "        " << tev_reg_name(st.alpha_dest) << ".a = saturate(vj_ares);\n";
    } else {
        oss << "        " << tev_reg_name(st.alpha_dest) << ".a = clamp(vj_ares, -4.0, 4.0);\n";
    }
}

} // namespace

uint64_t GxTevShaderGenerator::compute_pipeline_hash(const TevPipelineKey& key) noexcept {
    uint64_t h = 14695981039346656037ull;
    const uint8_t count = std::clamp<uint8_t>(key.num_stages, 1u, kMaxGxTevStages);
    h = fnv1a_byte(h, count);
    h = fnv1a_byte(h, static_cast<uint8_t>(key.alpha_cmp.func0));
    h = fnv1a_byte(h, static_cast<uint8_t>(key.alpha_cmp.func1));
    h = fnv1a_byte(h, static_cast<uint8_t>(key.alpha_cmp.logic));
    h = fnv1a_byte(h, static_cast<uint8_t>(key.fog_mode));
    h = fnv1a_byte(h, static_cast<uint8_t>(key.cel_mode));

    for (uint8_t i = 0u; i < count; ++i) {
        const auto& st = key.stages[i];
        h = fnv1a_byte(h, static_cast<uint8_t>(st.color_a));
        h = fnv1a_byte(h, static_cast<uint8_t>(st.color_b));
        h = fnv1a_byte(h, static_cast<uint8_t>(st.color_c));
        h = fnv1a_byte(h, static_cast<uint8_t>(st.color_d));
        h = fnv1a_byte(h, static_cast<uint8_t>(st.color_op));
        h = fnv1a_byte(h, static_cast<uint8_t>(st.color_bias));
        h = fnv1a_byte(h, static_cast<uint8_t>(st.color_scale));
        h = fnv1a_byte(h, st.color_clamp ? 1u : 0u);
        h = fnv1a_byte(h, static_cast<uint8_t>(st.color_dest));
        h = fnv1a_byte(h, static_cast<uint8_t>(st.alpha_a));
        h = fnv1a_byte(h, static_cast<uint8_t>(st.alpha_b));
        h = fnv1a_byte(h, static_cast<uint8_t>(st.alpha_c));
        h = fnv1a_byte(h, static_cast<uint8_t>(st.alpha_d));
        h = fnv1a_byte(h, static_cast<uint8_t>(st.alpha_op));
        h = fnv1a_byte(h, static_cast<uint8_t>(st.alpha_bias));
        h = fnv1a_byte(h, static_cast<uint8_t>(st.alpha_scale));
        h = fnv1a_byte(h, st.alpha_clamp ? 1u : 0u);
        h = fnv1a_byte(h, static_cast<uint8_t>(st.alpha_dest));
        h = fnv1a_byte(h, static_cast<uint8_t>(st.kcolor_sel));
        h = fnv1a_byte(h, static_cast<uint8_t>(st.kalpha_sel));
        h = fnv1a_byte(h, st.tex_map_slot);
        h = fnv1a_byte(h, st.tex_coord_slot);
        h = fnv1a_byte(h, st.ras_channel);
    }
    return h;
}

GeneratedHlslShader GxTevShaderGenerator::generate_ps50(const TevPipelineKey& key) {
    GeneratedHlslShader gen{};
    const uint8_t stage_count = std::clamp<uint8_t>(key.num_stages, 1u, kMaxGxTevStages);
    gen.key_hash      = compute_pipeline_hash(key);
    gen.active_stages = stage_count;

    uint8_t tex_mask = 0u;
    for (uint8_t i = 0u; i < stage_count; ++i) {
        if (key.stages[i].tex_map_slot < 8u) {
            tex_mask = static_cast<uint8_t>(tex_mask | (1u << key.stages[i].tex_map_slot));
        }
    }
    gen.texture_mask = tex_mask;

    std::ostringstream oss;
    oss << "// Auto-generated clean-room GX TEV HLSL PS_5_0 shader (hash=0x"
        << std::hex << gen.key_hash << std::dec << ")\n";
    oss << "cbuffer VjTevUniforms : register(b0) {\n";
    oss << "    float4 cb_tev_reg[4];\n";
    oss << "    float4 cb_kcolor[4];\n";
    oss << "    float4 cb_alpha_ref;\n";
    oss << "    float4 cb_fog_color;\n";
    oss << "    float4 cb_fog_params;\n";
    oss << "    float4 cb_cel_params;\n";
    oss << "};\n\n";

    for (uint8_t t = 0u; t < 8u; ++t) {
        if ((tex_mask & (1u << t)) != 0u) {
            oss << "Texture2D vj_tex" << static_cast<unsigned>(t) << " : register(t" << static_cast<unsigned>(t) << ");\n";
            oss << "SamplerState vj_smp" << static_cast<unsigned>(t) << " : register(s" << static_cast<unsigned>(t) << ");\n";
        }
    }
    if (tex_mask != 0u) {
        oss << "\n";
    }

    oss << "struct VjPsInput {\n";
    oss << "    float4 vj_pos  : SV_Position;\n";
    oss << "    float4 vj_col0 : COLOR0;\n";
    oss << "    float4 vj_col1 : COLOR1;\n";
    oss << "    float2 vj_uv0  : TEXCOORD0;\n";
    oss << "    float2 vj_uv1  : TEXCOORD1;\n";
    oss << "    float2 vj_uv2  : TEXCOORD2;\n";
    oss << "    float2 vj_uv3  : TEXCOORD3;\n";
    oss << "    float  vj_zeye : TEXCOORD4;\n";
    oss << "};\n\n";

    oss << "float4 ps_main(VjPsInput vj_in) : SV_Target {\n";
    oss << "    float4 vj_prev = cb_tev_reg[0];\n";
    oss << "    float4 vj_reg0 = cb_tev_reg[1];\n";
    oss << "    float4 vj_reg1 = cb_tev_reg[2];\n";
    oss << "    float4 vj_reg2 = cb_tev_reg[3];\n";
    oss << "    float4 vj_texel = float4(1.0, 1.0, 1.0, 1.0);\n";
    oss << "    float4 vj_ras = vj_in.vj_col0;\n";
    oss << "    float3 vj_kc = float3(1.0, 1.0, 1.0);\n";
    oss << "    float  vj_ka = 1.0;\n";
    oss << "    float3 vj_ca; float3 vj_cb; float3 vj_cc; float3 vj_cd; float3 vj_cres;\n";
    oss << "    float  vj_aa; float  vj_ab; float  vj_ac; float  vj_ad; float  vj_ares;\n\n";

    for (uint8_t i = 0u; i < stage_count; ++i) {
        const auto& st = key.stages[i];
        oss << "    // TEV Stage " << static_cast<unsigned>(i) << "\n";
        oss << "    {\n";
        if (st.tex_map_slot < 8u) {
            const unsigned uv_slot = static_cast<unsigned>(st.tex_coord_slot & 3u);
            oss << "        vj_texel = vj_tex" << static_cast<unsigned>(st.tex_map_slot)
                << ".Sample(vj_smp" << static_cast<unsigned>(st.tex_map_slot)
                << ", vj_in.vj_uv" << uv_slot << ");\n";
        } else {
            oss << "        vj_texel = float4(1.0, 1.0, 1.0, 1.0);\n";
        }
        oss << "        vj_ras = " << ((st.ras_channel == 1u) ? "vj_in.vj_col1" : "vj_in.vj_col0") << ";\n";
        oss << "        vj_kc = " << kcolor_sel_expr(st.kcolor_sel) << ";\n";
        oss << "        vj_ka = " << kalpha_sel_expr(st.kalpha_sel) << ";\n";
        oss << "        vj_ca = " << color_arg_expr(st.color_a) << ";\n";
        oss << "        vj_cb = " << color_arg_expr(st.color_b) << ";\n";
        oss << "        vj_cc = " << color_arg_expr(st.color_c) << ";\n";
        oss << "        vj_cd = " << color_arg_expr(st.color_d) << ";\n";
        emit_color_op(oss, st);
        oss << "        vj_aa = " << alpha_arg_expr(st.alpha_a) << ";\n";
        oss << "        vj_ab = " << alpha_arg_expr(st.alpha_b) << ";\n";
        oss << "        vj_ac = " << alpha_arg_expr(st.alpha_c) << ";\n";
        oss << "        vj_ad = " << alpha_arg_expr(st.alpha_d) << ";\n";
        emit_alpha_op(oss, st);
        oss << "    }\n";
    }

    // Alpha Compare
    const bool needs_alpha_test = !(key.alpha_cmp.func0 == AlphaCompareFunc::Always &&
                                    key.alpha_cmp.func1 == AlphaCompareFunc::Always &&
                                    (key.alpha_cmp.logic == AlphaCompareLogic::And ||
                                     key.alpha_cmp.logic == AlphaCompareLogic::Or));
    if (needs_alpha_test) {
        oss << "\n    bool vj_acmp0 = " << alpha_cmp_expr(key.alpha_cmp.func0, "cb_alpha_ref.x") << ";\n";
        oss << "    bool vj_acmp1 = " << alpha_cmp_expr(key.alpha_cmp.func1, "cb_alpha_ref.y") << ";\n";
        const char* combine = "vj_acmp0 && vj_acmp1";
        if (key.alpha_cmp.logic == AlphaCompareLogic::Or)   { combine = "vj_acmp0 || vj_acmp1"; }
        if (key.alpha_cmp.logic == AlphaCompareLogic::Xor)  { combine = "(vj_acmp0 != vj_acmp1)"; }
        if (key.alpha_cmp.logic == AlphaCompareLogic::Xnor) { combine = "(vj_acmp0 == vj_acmp1)"; }
        oss << "    if (!(" << combine << ")) { discard; }\n";
    }

    // Clover Cel Shading / Ink Outline / VFX Film Tint
    if (key.cel_mode == CloverCelMode::ToonRamp3Band) {
        oss << "\n    float vj_luma = dot(vj_prev.rgb, float3(0.299, 0.587, 0.114));\n";
        oss << "    float vj_band = (vj_luma > cb_cel_params.y) ? 1.0 : ((vj_luma > cb_cel_params.x) ? 0.65 : 0.30);\n";
        oss << "    vj_prev.rgb = saturate(vj_prev.rgb * (vj_band / max(vj_luma, 0.001)));\n";
    } else if (key.cel_mode == CloverCelMode::BackfaceInkOutline) {
        oss << "\n    vj_prev.rgb = cb_cel_params.rgb;\n";
    } else if (key.cel_mode == CloverCelMode::VfxFilmTint) {
        oss << "\n    vj_prev.rgb = saturate(lerp(vj_prev.rgb, vj_prev.rgb * cb_cel_params.rgb, cb_cel_params.a));\n";
    }

    // GX Fog
    if (key.fog_mode != FogMode::None) {
        oss << "\n    float vj_fog_a = saturate((vj_in.vj_zeye - cb_fog_params.x) * cb_fog_params.y);\n";
        if (key.fog_mode == FogMode::Linear) {
            oss << "    float vj_fog_f = vj_fog_a;\n";
        } else if (key.fog_mode == FogMode::Exp) {
            oss << "    float vj_fog_f = 1.0 - exp2(-8.0 * vj_fog_a);\n";
        } else if (key.fog_mode == FogMode::Exp2) {
            oss << "    float vj_fog_f = 1.0 - exp2(-8.0 * vj_fog_a * vj_fog_a);\n";
        } else if (key.fog_mode == FogMode::RevExp) {
            oss << "    float vj_fog_f = exp2(-8.0 * (1.0 - vj_fog_a));\n";
        } else {
            oss << "    float vj_fog_f = exp2(-8.0 * (1.0 - vj_fog_a) * (1.0 - vj_fog_a));\n";
        }
        oss << "    vj_prev.rgb = lerp(vj_prev.rgb, cb_fog_color.rgb, saturate(vj_fog_f));\n";
    }

    oss << "\n    return float4(vj_prev.rgb, vj_prev.a);\n";
    oss << "}\n";

    gen.hlsl_source = oss.str();
    return gen;
}

bool GxTevShaderGenerator::find_forbidden_hlsl_identifier(std::string_view hlsl_src, std::string& out_token) {
    out_token.clear();
    static constexpr std::array<std::string_view, 7u> kForbidden = {
        "pass", "in", "out", "sample", "technique", "pixelshader", "vertexshader"
    };

    size_t i = 0u;
    const size_t n = hlsl_src.size();
    while (i < n) {
        // Skip single-line comments
        if (i + 1u < n && hlsl_src[i] == '/' && hlsl_src[i + 1u] == '/') {
            while (i < n && hlsl_src[i] != '\n') {
                ++i;
            }
            continue;
        }
        const unsigned char c = static_cast<unsigned char>(hlsl_src[i]);
        if (std::isalpha(c) || c == '_') {
            const size_t start = i;
            while (i < n && (std::isalnum(static_cast<unsigned char>(hlsl_src[i])) || hlsl_src[i] == '_')) {
                ++i;
            }
            const std::string_view ident = hlsl_src.substr(start, i - start);
            for (const auto bad : kForbidden) {
                if (ident == bad) {
                    out_token.assign(ident);
                    return true;
                }
            }
        } else {
            ++i;
        }
    }
    return false;
}

// ============================================================================
// GxTevShaderCache
// ============================================================================

GxTevShaderCache::GxTevShaderCache(size_t max_entries)
    : capacity_(std::max<size_t>(1u, max_entries)) {}

const GeneratedHlslShader& GxTevShaderCache::get_or_generate(const TevPipelineKey& key) {
    const uint64_t hash = GxTevShaderGenerator::compute_pipeline_hash(key);
    const auto it = table_.find(hash);
    if (it != table_.end()) {
        ++hits_;
        lru_order_.splice(lru_order_.begin(), lru_order_, it->second.lru_it);
        return it->second.shader;
    }

    ++misses_;
    if (table_.size() >= capacity_) {
        const uint64_t oldest = lru_order_.back();
        lru_order_.pop_back();
        table_.erase(oldest);
        ++evictions_;
    }

    lru_order_.push_front(hash);
    CacheNode node{};
    node.shader = GxTevShaderGenerator::generate_ps50(key);
    node.lru_it = lru_order_.begin();
    auto [inserted, ok] = table_.emplace(hash, std::move(node));
    (void)ok;
    return inserted->second.shader;
}

void GxTevShaderCache::clear() noexcept {
    lru_order_.clear();
    table_.clear();
    hits_      = 0u;
    misses_    = 0u;
    evictions_ = 0u;
}

TevCacheStats GxTevShaderCache::stats() const noexcept {
    return TevCacheStats{ table_.size(), capacity_, hits_, misses_, evictions_ };
}

} // namespace vj::gfx

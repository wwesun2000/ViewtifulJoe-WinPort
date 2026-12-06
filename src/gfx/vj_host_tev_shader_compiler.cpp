#include "gfx/vj_host_tev_shader_compiler.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <sstream>

namespace vj::gfx {

namespace {

constexpr uint64_t kFnv1aOffset = 14695981039346656037ull;
constexpr uint64_t kFnv1aPrime  = 1099511628211ull;

void fnv1a_byte(uint64_t& h, uint8_t b) noexcept {
    h ^= static_cast<uint64_t>(b);
    h *= kFnv1aPrime;
}

void fnv1a_u32(uint64_t& h, uint32_t v) noexcept {
    fnv1a_byte(h, static_cast<uint8_t>(v & 0xFFu));
    fnv1a_byte(h, static_cast<uint8_t>((v >> 8u) & 0xFFu));
    fnv1a_byte(h, static_cast<uint8_t>((v >> 16u) & 0xFFu));
    fnv1a_byte(h, static_cast<uint8_t>((v >> 24u) & 0xFFu));
}

void fnv1a_f32(uint64_t& h, float f) noexcept {
    uint32_t bits = 0u;
    std::memcpy(&bits, &f, sizeof(bits));
    fnv1a_u32(h, bits);
}

uint8_t clamp_stage_count(uint8_t raw) noexcept {
    if (raw == 0u) return 1u;
    return raw > kTevCacheMaxStages ? kTevCacheMaxStages : raw;
}

std::string format_hex64(uint64_t v) {
    char buf[24]{};
    std::snprintf(buf, sizeof(buf), "0x%016llx", static_cast<unsigned long long>(v));
    return std::string(buf);
}

std::string format_f32(float v) {
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%.6f", static_cast<double>(v));
    return std::string(buf);
}

const char* hlsl_color_arg_expr(uint8_t arg_id) noexcept {
    switch (arg_id & 0x0Fu) {
        case 0u:  return "reg_prev.rgb";
        case 1u:  return "reg_prev.aaa";
        case 2u:  return "reg_c0.rgb";
        case 3u:  return "reg_c0.aaa";
        case 4u:  return "reg_c1.rgb";
        case 5u:  return "reg_c1.aaa";
        case 6u:  return "reg_c2.rgb";
        case 7u:  return "reg_c2.aaa";
        case 8u:  return "tex_rgba.rgb";
        case 9u:  return "tex_rgba.aaa";
        case 10u: return "ras_rgba.rgb";
        case 11u: return "ras_rgba.aaa";
        case 12u: return "float3(1.0, 1.0, 1.0)";
        case 13u: return "float3(0.5, 0.5, 0.5)";
        case 14u: return "konst_rgba.rgb";
        default:  return "float3(0.0, 0.0, 0.0)";
    }
}

const char* glsl_color_arg_expr(uint8_t arg_id) noexcept {
    switch (arg_id & 0x0Fu) {
        case 0u:  return "reg_prev.rgb";
        case 1u:  return "reg_prev.aaa";
        case 2u:  return "reg_c0.rgb";
        case 3u:  return "reg_c0.aaa";
        case 4u:  return "reg_c1.rgb";
        case 5u:  return "reg_c1.aaa";
        case 6u:  return "reg_c2.rgb";
        case 7u:  return "reg_c2.aaa";
        case 8u:  return "tex_rgba.rgb";
        case 9u:  return "tex_rgba.aaa";
        case 10u: return "ras_rgba.rgb";
        case 11u: return "ras_rgba.aaa";
        case 12u: return "vec3(1.0, 1.0, 1.0)";
        case 13u: return "vec3(0.5, 0.5, 0.5)";
        case 14u: return "konst_rgba.rgb";
        default:  return "vec3(0.0, 0.0, 0.0)";
    }
}

const char* alpha_arg_expr(uint8_t arg_id) noexcept {
    switch (arg_id & 0x07u) {
        case 0u: return "reg_prev.a";
        case 1u: return "reg_c0.a";
        case 2u: return "reg_c1.a";
        case 3u: return "reg_c2.a";
        case 4u: return "tex_rgba.a";
        case 5u: return "ras_rgba.a";
        case 6u: return "konst_rgba.a";
        default: return "0.0";
    }
}

std::string cmp_expr(EfbFogCompareOp op, const char* lhs, uint8_t ref_u8) {
    const float ref_norm = static_cast<float>(ref_u8) / 255.0f;
    const std::string rhs = format_f32(ref_norm);
    switch (op) {
        case EfbFogCompareOp::Never:   return "false";
        case EfbFogCompareOp::Less:    return std::string("(") + lhs + " < " + rhs + ")";
        case EfbFogCompareOp::Equal:   return std::string("(abs(") + lhs + " - " + rhs + ") < 0.002)";
        case EfbFogCompareOp::LEqual:  return std::string("(") + lhs + " <= " + rhs + ")";
        case EfbFogCompareOp::Greater: return std::string("(") + lhs + " > " + rhs + ")";
        case EfbFogCompareOp::NEqual:  return std::string("(abs(") + lhs + " - " + rhs + ") >= 0.002)";
        case EfbFogCompareOp::GEqual:  return std::string("(") + lhs + " >= " + rhs + ")";
        case EfbFogCompareOp::Always:
        default:                       return "true";
    }
}

std::string combine_alpha_cmp_expr(const EfbFogAlphaCompareState& cmp, const char* lhs) {
    const std::string c0 = cmp_expr(cmp.comp0, lhs, cmp.ref0);
    const std::string c1 = cmp_expr(cmp.comp1, lhs, cmp.ref1);
    switch (cmp.op) {
        case EfbFogAlphaLogicOp::And:  return "(" + c0 + " && " + c1 + ")";
        case EfbFogAlphaLogicOp::Or:   return "(" + c0 + " || " + c1 + ")";
        case EfbFogAlphaLogicOp::Xor:  return "((" + c0 + ") != (" + c1 + "))";
        case EfbFogAlphaLogicOp::Xnor: return "((" + c0 + ") == (" + c1 + "))";
        default:                       return "true";
    }
}

EfbFogCompareOp map_gx_cmp(uint8_t gx_cmp) noexcept {
    switch (gx_cmp) {
        case vj::GX_CMP_NEVER:   return EfbFogCompareOp::Never;
        case vj::GX_CMP_LESS:    return EfbFogCompareOp::Less;
        case vj::GX_CMP_EQUAL:   return EfbFogCompareOp::Equal;
        case vj::GX_CMP_LEQUAL:  return EfbFogCompareOp::LEqual;
        case vj::GX_CMP_GREATER: return EfbFogCompareOp::Greater;
        case vj::GX_CMP_NEQUAL:  return EfbFogCompareOp::NEqual;
        case vj::GX_CMP_GEQUAL:  return EfbFogCompareOp::GEqual;
        case vj::GX_CMP_ALWAYS:
        default:                 return EfbFogCompareOp::Always;
    }
}

EfbFogAlphaLogicOp map_gx_aop(uint8_t gx_aop) noexcept {
    switch (gx_aop) {
        case vj::GX_AOP_AND:  return EfbFogAlphaLogicOp::And;
        case vj::GX_AOP_OR:   return EfbFogAlphaLogicOp::Or;
        case vj::GX_AOP_XOR:  return EfbFogAlphaLogicOp::Xor;
        case vj::GX_AOP_XNOR: return EfbFogAlphaLogicOp::Xnor;
        default:              return EfbFogAlphaLogicOp::And;
    }
}

bool is_ident_char(char ch) noexcept {
    const unsigned char u = static_cast<unsigned char>(ch);
    return (std::isalnum(u) != 0) || (ch == '_');
}

} // namespace

VjHostTevShaderCompiler::VjHostTevShaderCompiler(size_t max_cache_entries) noexcept
    : capacity_(max_cache_entries == 0u ? 1u : max_cache_entries),
      tev_cache_(max_cache_entries == 0u ? 1u : max_cache_entries) {}

void VjHostTevShaderCompiler::reset(size_t max_cache_entries) {
    capacity_ = max_cache_entries == 0u ? 1u : max_cache_entries;
    tev_cache_.reset(capacity_);
    program_lru_.clear();
    program_index_.clear();
    total_compiles_ = 0ull;
    cache_hits_ = 0ull;
    cache_misses_ = 0ull;
    evictions_ = 0ull;
}

bool VjHostTevShaderCompiler::is_alpha_compare_active(const EfbFogAlphaCompareState& cmp) noexcept {
    if (cmp.op == EfbFogAlphaLogicOp::And &&
        cmp.comp0 == EfbFogCompareOp::Always &&
        cmp.comp1 == EfbFogCompareOp::Always) {
        return false;
    }
    if (cmp.op == EfbFogAlphaLogicOp::Or &&
        (cmp.comp0 == EfbFogCompareOp::Always || cmp.comp1 == EfbFogCompareOp::Always)) {
        return false;
    }
    return true;
}

uint64_t VjHostTevShaderCompiler::compute_descriptor_hash(const HostTevShaderDesc& desc) noexcept {
    uint64_t h = kFnv1aOffset;
    const uint8_t stages = clamp_stage_count(desc.tev_key.num_stages);

    fnv1a_byte(h, stages);
    fnv1a_byte(h, desc.tev_key.vtx_format_mask);
    fnv1a_byte(h, desc.tev_key.alpha_comp_op);
    fnv1a_byte(h, desc.tev_key.blend_mode);
    fnv1a_byte(h, desc.tev_key.fog_mode);
    fnv1a_byte(h, static_cast<uint8_t>(desc.cel_mode));

    for (uint8_t i = 0u; i < stages; ++i) {
        const TevCacheStageDesc& st = desc.tev_key.stages[i];
        fnv1a_byte(h, st.color_in_a);
        fnv1a_byte(h, st.color_in_b);
        fnv1a_byte(h, st.color_in_c);
        fnv1a_byte(h, st.color_in_d);
        fnv1a_byte(h, st.color_op);
        fnv1a_byte(h, st.alpha_in_a);
        fnv1a_byte(h, st.alpha_in_b);
        fnv1a_byte(h, st.alpha_in_c);
        fnv1a_byte(h, st.alpha_in_d);
        fnv1a_byte(h, st.alpha_op);
        fnv1a_byte(h, st.tex_map);
        fnv1a_byte(h, st.tex_coord);
        fnv1a_byte(h, st.clamp_out ? 1u : 0u);

        const IndTexTevBinding& ib = desc.indirect_bindings[i];
        fnv1a_byte(h, ib.enabled ? 1u : 0u);
        if (ib.enabled) {
            fnv1a_byte(h, ib.ind_stage);
            fnv1a_byte(h, static_cast<uint8_t>(ib.format));
            fnv1a_byte(h, static_cast<uint8_t>(ib.bias_sel));
            fnv1a_byte(h, ib.mtx_id);
            fnv1a_byte(h, static_cast<uint8_t>(ib.wrap_s));
            fnv1a_byte(h, static_cast<uint8_t>(ib.wrap_t));
            fnv1a_byte(h, ib.add_prev ? 1u : 0u);
            fnv1a_byte(h, ib.utc_lod ? 1u : 0u);
            const IndTexOrderEntry& ord = desc.indirect_orders[ib.ind_stage % kIndTexStageCount];
            fnv1a_byte(h, ord.tex_coord);
            fnv1a_byte(h, ord.tex_map);
            fnv1a_byte(h, static_cast<uint8_t>(ord.scale_s));
            fnv1a_byte(h, static_cast<uint8_t>(ord.scale_t));
        }
    }

    fnv1a_byte(h, static_cast<uint8_t>(desc.alpha_compare.comp0));
    fnv1a_byte(h, desc.alpha_compare.ref0);
    fnv1a_byte(h, static_cast<uint8_t>(desc.alpha_compare.op));
    fnv1a_byte(h, static_cast<uint8_t>(desc.alpha_compare.comp1));
    fnv1a_byte(h, desc.alpha_compare.ref1);

    fnv1a_byte(h, static_cast<uint8_t>(desc.fog.mode));
    if (desc.fog.mode != EfbFogMode::None) {
        fnv1a_f32(h, desc.fog.start_z);
        fnv1a_f32(h, desc.fog.end_z);
        fnv1a_f32(h, desc.fog.z_near);
        fnv1a_f32(h, desc.fog.z_far);
        fnv1a_u32(h, desc.fog.color_rgba8);
    }

    return h;
}

HostTevShaderDesc VjHostTevShaderCompiler::build_cel_toon_preset(uint8_t num_stages) noexcept {
    HostTevShaderDesc desc{};
    const uint8_t stages = clamp_stage_count(num_stages < 2u ? 2u : num_stages);
    desc.tev_key.num_stages = stages;
    desc.tev_key.vtx_format_mask = 0x07u;
    desc.tev_key.blend_mode = 1u;
    desc.cel_mode = HostTevCelMode::ToonRamp3Band;

    // Stage 0: Modulate albedo texture with vertex diffuse lighting
    desc.tev_key.stages[0].color_in_a = 15u; // Zero
    desc.tev_key.stages[0].color_in_b = 8u;  // TexC
    desc.tev_key.stages[0].color_in_c = 10u; // RasC
    desc.tev_key.stages[0].color_in_d = 15u; // Zero
    desc.tev_key.stages[0].alpha_in_a = 7u;
    desc.tev_key.stages[0].alpha_in_b = 4u;  // TexA
    desc.tev_key.stages[0].alpha_in_c = 5u;  // RasA
    desc.tev_key.stages[0].alpha_in_d = 7u;
    desc.tev_key.stages[0].tex_map = 0u;
    desc.tev_key.stages[0].tex_coord = 0u;

    // Stage 1: Comic toon ramp LUT modulation on slot 1
    desc.tev_key.stages[1].color_in_a = 15u;
    desc.tev_key.stages[1].color_in_b = 0u;  // CPrev
    desc.tev_key.stages[1].color_in_c = 8u;  // TexC (toon ramp)
    desc.tev_key.stages[1].color_in_d = 15u;
    desc.tev_key.stages[1].alpha_in_d = 0u;  // APrev
    desc.tev_key.stages[1].tex_map = 1u;
    desc.tev_key.stages[1].tex_coord = 1u;

    for (uint8_t s = 2u; s < stages; ++s) {
        desc.tev_key.stages[s].color_in_a = 0u;  // CPrev
        desc.tev_key.stages[s].color_in_b = 14u; // Konst rim highlight
        desc.tev_key.stages[s].color_in_c = 13u; // Half
        desc.tev_key.stages[s].color_in_d = 15u;
        desc.tev_key.stages[s].alpha_in_d = 0u;
        desc.tev_key.stages[s].tex_map = 0xFFu;
        desc.tev_key.stages[s].tex_coord = 0xFFu;
    }

    desc.alpha_compare.comp0 = EfbFogCompareOp::Greater;
    desc.alpha_compare.ref0 = 16u;
    desc.alpha_compare.op = EfbFogAlphaLogicOp::And;
    desc.alpha_compare.comp1 = EfbFogCompareOp::Always;
    desc.alpha_compare.ref1 = 0u;
    return desc;
}

HostTevShaderDesc VjHostTevShaderCompiler::build_undersea_water_preset() noexcept {
    HostTevShaderDesc desc{};
    desc.tev_key.num_stages = 3u;
    desc.tev_key.vtx_format_mask = 0x0Fu;
    desc.tev_key.blend_mode = 1u;
    desc.tev_key.fog_mode = static_cast<uint8_t>(EfbFogMode::PerspExp);
    desc.cel_mode = HostTevCelMode::VfxFilmTint;

    // Stage 0: Refracted water surface texture perturbed by Indirect Stage 0
    desc.tev_key.stages[0].color_in_a = 15u;
    desc.tev_key.stages[0].color_in_b = 8u;
    desc.tev_key.stages[0].color_in_c = 10u;
    desc.tev_key.stages[0].color_in_d = 15u;
    desc.tev_key.stages[0].alpha_in_d = 4u;
    desc.tev_key.stages[0].tex_map = 0u;
    desc.tev_key.stages[0].tex_coord = 0u;

    // Stage 1: Caustic overlay blended via Konst
    desc.tev_key.stages[1].color_in_a = 0u;
    desc.tev_key.stages[1].color_in_b = 8u;
    desc.tev_key.stages[1].color_in_c = 14u;
    desc.tev_key.stages[1].color_in_d = 15u;
    desc.tev_key.stages[1].alpha_in_d = 0u;
    desc.tev_key.stages[1].tex_map = 2u;
    desc.tev_key.stages[1].tex_coord = 1u;

    // Stage 2: Specular crest add
    desc.tev_key.stages[2].color_in_a = 15u;
    desc.tev_key.stages[2].color_in_b = 14u;
    desc.tev_key.stages[2].color_in_c = 11u;
    desc.tev_key.stages[2].color_in_d = 0u;
    desc.tev_key.stages[2].alpha_in_d = 0u;
    desc.tev_key.stages[2].tex_map = 0xFFu;

    desc.indirect_orders[0].tex_coord = 2u;
    desc.indirect_orders[0].tex_map = 3u;
    desc.indirect_orders[0].scale_s = IndTexScale::Div2;
    desc.indirect_orders[0].scale_t = IndTexScale::Div2;

    desc.indirect_bindings[0].enabled = true;
    desc.indirect_bindings[0].ind_stage = 0u;
    desc.indirect_bindings[0].format = IndTexFormat::Bits8;
    desc.indirect_bindings[0].bias_sel = IndTexBiasSel::ST;
    desc.indirect_bindings[0].mtx_id = 1u;
    desc.indirect_bindings[0].wrap_s = IndTexWrap::Wrap256;
    desc.indirect_bindings[0].wrap_t = IndTexWrap::Wrap256;

    desc.fog.mode = EfbFogMode::PerspExp;
    desc.fog.start_z = 8.0f;
    desc.fog.end_z = 120.0f;
    desc.fog.z_near = 1.0f;
    desc.fog.z_far = 500.0f;
    desc.fog.color_rgba8 = 0x104878FFu;
    return desc;
}

HostTevShaderDesc VjHostTevShaderCompiler::build_fire_leo_heat_preset() noexcept {
    HostTevShaderDesc desc{};
    desc.tev_key.num_stages = 4u;
    desc.tev_key.vtx_format_mask = 0x0Fu;
    desc.tev_key.blend_mode = 2u;
    desc.tev_key.fog_mode = static_cast<uint8_t>(EfbFogMode::PerspLin);
    desc.cel_mode = HostTevCelMode::VfxFilmTint;

    for (uint8_t s = 0u; s < 4u; ++s) {
        desc.tev_key.stages[s].color_in_a = (s == 0u) ? 15u : 0u;
        desc.tev_key.stages[s].color_in_b = 8u;
        desc.tev_key.stages[s].color_in_c = (s % 2u == 0u) ? 10u : 14u;
        desc.tev_key.stages[s].color_in_d = (s == 3u) ? 2u : 15u;
        desc.tev_key.stages[s].alpha_in_d = (s == 0u) ? 4u : 0u;
        desc.tev_key.stages[s].tex_map = s;
        desc.tev_key.stages[s].tex_coord = s;
    }

    desc.indirect_orders[1].tex_coord = 4u;
    desc.indirect_orders[1].tex_map = 5u;
    desc.indirect_orders[1].scale_s = IndTexScale::Div4;
    desc.indirect_orders[1].scale_t = IndTexScale::Div4;

    desc.indirect_bindings[1].enabled = true;
    desc.indirect_bindings[1].ind_stage = 1u;
    desc.indirect_bindings[1].format = IndTexFormat::Bits8;
    desc.indirect_bindings[1].bias_sel = IndTexBiasSel::STU;
    desc.indirect_bindings[1].mtx_id = 2u;
    desc.indirect_bindings[1].wrap_s = IndTexWrap::Wrap128;
    desc.indirect_bindings[1].wrap_t = IndTexWrap::Wrap128;
    desc.indirect_bindings[1].add_prev = true;

    desc.alpha_compare.comp0 = EfbFogCompareOp::GEqual;
    desc.alpha_compare.ref0 = 32u;
    desc.alpha_compare.op = EfbFogAlphaLogicOp::And;
    desc.alpha_compare.comp1 = EfbFogCompareOp::LEqual;
    desc.alpha_compare.ref1 = 250u;

    desc.fog.mode = EfbFogMode::PerspLin;
    desc.fog.start_z = 20.0f;
    desc.fog.end_z = 200.0f;
    desc.fog.z_near = 1.0f;
    desc.fog.z_far = 600.0f;
    desc.fog.color_rgba8 = 0xD04010FFu;
    return desc;
}

HostTevShaderDesc VjHostTevShaderCompiler::from_gx_draw_batch(
    const vj::GXDrawBatch& batch,
    const VjGxIndirectTexPass* ind_pass,
    const VjGxEfbFogState* efb_fog
) noexcept {
    HostTevShaderDesc desc{};
    desc.tev_key.num_stages = batch.has_stage1_tex ? 2u : 1u;
    desc.tev_key.blend_mode = static_cast<uint8_t>(batch.blend_type & 0xFFu);
    desc.tev_key.alpha_comp_op = batch.alpha_compare.op;

    // Stage 0 mapping from GXDrawBatch::tev_mode
    TevCacheStageDesc& s0 = desc.tev_key.stages[0];
    s0.tex_map = batch.has_texture ? 0u : 0xFFu;
    s0.tex_coord = batch.has_texture ? 0u : 0xFFu;
    switch (batch.tev_mode) {
        case 3u: // Replace
            s0.color_in_d = 8u;
            s0.alpha_in_d = 4u;
            break;
        case 4u: // PassClr
            s0.color_in_d = 10u;
            s0.alpha_in_d = 5u;
            break;
        default: // Modulate
            s0.color_in_a = 15u;
            s0.color_in_b = batch.has_texture ? 8u : 12u;
            s0.color_in_c = 10u;
            s0.color_in_d = 15u;
            s0.alpha_in_a = 7u;
            s0.alpha_in_b = batch.has_texture ? 4u : 5u;
            s0.alpha_in_c = 5u;
            s0.alpha_in_d = 7u;
            break;
    }

    if (batch.has_stage1_tex) {
        TevCacheStageDesc& s1 = desc.tev_key.stages[1];
        s1.tex_map = 1u;
        s1.tex_coord = 1u;
        s1.color_in_a = 15u;
        s1.color_in_b = 0u;
        s1.color_in_c = 8u;
        s1.color_in_d = 15u;
        s1.alpha_in_d = 0u;
    }

    desc.alpha_compare.comp0 = map_gx_cmp(batch.alpha_compare.comp0);
    desc.alpha_compare.ref0 = batch.alpha_compare.ref0;
    desc.alpha_compare.op = map_gx_aop(batch.alpha_compare.op);
    desc.alpha_compare.comp1 = map_gx_cmp(batch.alpha_compare.comp1);
    desc.alpha_compare.ref1 = batch.alpha_compare.ref1;

    if (ind_pass != nullptr) {
        for (uint8_t i = 0u; i < kIndTexStageCount; ++i) {
            desc.indirect_orders[i] = ind_pass->order_entry(i);
        }
        for (uint8_t s = 0u; s < kIndTexTevStages; ++s) {
            desc.indirect_bindings[s] = ind_pass->tev_binding(s);
        }
    }

    if (efb_fog != nullptr) {
        desc.fog = efb_fog->fog_params();
        desc.tev_key.fog_mode = static_cast<uint8_t>(desc.fog.mode);
    }

    return desc;
}

bool VjHostTevShaderCompiler::find_forbidden_hlsl_keyword(
    std::string_view hlsl_src,
    std::string& found_token
) {
    static constexpr std::array<std::string_view, 4u> kForbidden = {
        "pass", "in", "out", "sample"
    };

    const size_t n = hlsl_src.size();
    size_t pos = 0u;
    while (pos < n) {
        if (!is_ident_char(hlsl_src[pos])) {
            ++pos;
            continue;
        }
        const size_t start = pos;
        while (pos < n && is_ident_char(hlsl_src[pos])) {
            ++pos;
        }
        const std::string_view tok = hlsl_src.substr(start, pos - start);
        for (const std::string_view bad : kForbidden) {
            if (tok == bad) {
                found_token.assign(tok);
                return true;
            }
        }
    }
    found_token.clear();
    return false;
}

TevCachePipelineKey VjHostTevShaderCompiler::make_backing_cache_key(
    const HostTevShaderDesc& desc,
    uint64_t desc_hash
) noexcept {
    TevCachePipelineKey key = desc.tev_key;
    key.num_stages = clamp_stage_count(desc.tev_key.num_stages);
    // Fold descriptor salt into unused high bits so distinct indirect/fog/cel variants
    // never collide inside VjTevShaderCache.
    key.vtx_format_mask = static_cast<uint8_t>(desc_hash & 0xFFu);
    key.alpha_comp_op = static_cast<uint8_t>((desc_hash >> 8u) & 0xFFu);
    key.blend_mode = static_cast<uint8_t>((desc_hash >> 16u) & 0xFFu);
    key.fog_mode = static_cast<uint8_t>((desc_hash >> 24u) & 0xFFu);
    return key;
}

std::string VjHostTevShaderCompiler::generate_hlsl_ps50(
    const HostTevShaderDesc& desc,
    uint64_t desc_hash,
    uint8_t active_stages,
    uint8_t active_ind_count,
    uint8_t tex_mask,
    bool has_alpha_cmp,
    bool has_fog
) {
    std::ostringstream ss;
    ss << "// Viewtiful Joe Parity HLSL PS_5_0 | hash=" << format_hex64(desc_hash)
       << " | stages=" << static_cast<unsigned>(active_stages)
       << " | ind=" << static_cast<unsigned>(active_ind_count) << "\n";

    ss << "cbuffer VjTevUniforms : register(b0) {\n"
       << "    float4 u_tev_reg0;\n"
       << "    float4 u_tev_reg1;\n"
       << "    float4 u_tev_reg2;\n"
       << "    float4 u_konst_rgba[4];\n"
       << "    float4 u_ind_mtx_row0[3];\n"
       << "    float4 u_ind_mtx_row1[3];\n"
       << "    float4 u_fog_coeffs;\n"
       << "    float4 u_fog_color;\n"
       << "    float4 u_cel_tint;\n"
       << "};\n\n";

    for (uint8_t slot = 0u; slot < 8u; ++slot) {
        if ((tex_mask & static_cast<uint8_t>(1u << slot)) != 0u) {
            ss << "Texture2D g_tex" << static_cast<unsigned>(slot)
               << " : register(t" << static_cast<unsigned>(slot) << ");\n"
               << "SamplerState g_smp" << static_cast<unsigned>(slot)
               << " : register(s" << static_cast<unsigned>(slot) << ");\n";
        }
    }
    ss << "\n";

    ss << "struct VjPsVertexData {\n"
       << "    float4 clip_pos : SV_POSITION;\n"
       << "    float4 ras_col0 : COLOR0;\n"
       << "    float4 ras_col1 : COLOR1;\n"
       << "    float2 uv_set[8] : TEXCOORD0;\n"
       << "};\n\n";

    ss << "float4 ps_main(VjPsVertexData vtx_data) : SV_TARGET {\n"
       << "    float4 reg_prev = vtx_data.ras_col0;\n"
       << "    float4 reg_c0 = u_tev_reg0;\n"
       << "    float4 reg_c1 = u_tev_reg1;\n"
       << "    float4 reg_c2 = u_tev_reg2;\n"
       << "    float2 ind_accum_uv = float2(0.0, 0.0);\n\n";

    for (uint8_t s = 0u; s < active_stages; ++s) {
        const TevCacheStageDesc& st = desc.tev_key.stages[s];
        const IndTexTevBinding& ib = desc.indirect_bindings[s];
        const unsigned su = static_cast<unsigned>(s);
        ss << "    // TEV Stage " << su << "\n"
           << "    {\n"
           << "        float4 ras_rgba = vtx_data.ras_col0;\n"
           << "        float4 konst_rgba = u_konst_rgba[" << (su % 4u) << "];\n"
           << "        float4 tex_rgba = float4(1.0, 1.0, 1.0, 1.0);\n";

        if (st.tex_map < 8u) {
            const unsigned tc = static_cast<unsigned>(st.tex_coord < 8u ? st.tex_coord : 0u);
            ss << "        float2 stage_uv = vtx_data.uv_set[" << tc << "];\n";
            if (ib.enabled) {
                const IndTexOrderEntry& ord = desc.indirect_orders[ib.ind_stage % kIndTexStageCount];
                const unsigned ind_map = static_cast<unsigned>(ord.tex_map < 8u ? ord.tex_map : 0u);
                const unsigned ind_tc = static_cast<unsigned>(ord.tex_coord < 8u ? ord.tex_coord : 0u);
                const unsigned mtx_idx = static_cast<unsigned>(ib.mtx_id > 0u ? ((ib.mtx_id - 1u) % 3u) : 0u);
                const uint32_t div_s = VjGxIndirectTexPass::scale_divisor(ord.scale_s);
                const uint32_t div_t = VjGxIndirectTexPass::scale_divisor(ord.scale_t);
                ss << "        float2 ind_coord = vtx_data.uv_set[" << ind_tc << "] / float2("
                   << div_s << ".0, " << div_t << ".0);\n"
                   << "        float4 ind_texel = g_tex" << ind_map << ".Sample(g_smp" << ind_map << ", ind_coord);\n"
                   << "        float3 ind_vec = float3(ind_texel.a, ind_texel.b, ind_texel.g) - float3(0.5, 0.5, 0.5);\n"
                   << "        float2 ind_delta = float2(dot(u_ind_mtx_row0[" << mtx_idx << "].xyz, ind_vec), "
                   << "dot(u_ind_mtx_row1[" << mtx_idx << "].xyz, ind_vec)) * u_ind_mtx_row0[" << mtx_idx << "].w;\n";
                if (ib.add_prev) {
                    ss << "        ind_delta += ind_accum_uv;\n";
                }
                ss << "        ind_accum_uv = ind_delta;\n"
                   << "        stage_uv += ind_delta;\n";
            }
            ss << "        tex_rgba = g_tex" << static_cast<unsigned>(st.tex_map)
               << ".Sample(g_smp" << static_cast<unsigned>(st.tex_map) << ", stage_uv);\n";
        }

        const char* ca = hlsl_color_arg_expr(st.color_in_a);
        const char* cb = hlsl_color_arg_expr(st.color_in_b);
        const char* cc = hlsl_color_arg_expr(st.color_in_c);
        const char* cd = hlsl_color_arg_expr(st.color_in_d);
        const char* aa = alpha_arg_expr(st.alpha_in_a);
        const char* ab = alpha_arg_expr(st.alpha_in_b);
        const char* ac = alpha_arg_expr(st.alpha_in_c);
        const char* ad = alpha_arg_expr(st.alpha_in_d);

        if ((st.color_op & 1u) == 0u) {
            ss << "        float3 col_res = " << cd << " + lerp(" << ca << ", " << cb << ", " << cc << ");\n";
        } else {
            ss << "        float3 col_res = " << cd << " - lerp(" << ca << ", " << cb << ", " << cc << ");\n";
        }
        if ((st.alpha_op & 1u) == 0u) {
            ss << "        float alp_res = " << ad << " + lerp(" << aa << ", " << ab << ", " << ac << ");\n";
        } else {
            ss << "        float alp_res = " << ad << " - lerp(" << aa << ", " << ab << ", " << ac << ");\n";
        }

        if (st.clamp_out) {
            ss << "        reg_prev = float4(saturate(col_res), saturate(alp_res));\n";
        } else {
            ss << "        reg_prev = float4(col_res, alp_res);\n";
        }
        ss << "    }\n";
    }

    if (desc.cel_mode == HostTevCelMode::ToonRamp3Band) {
        ss << "\n    // Clover 3-Band Comic Toon Quantization\n"
           << "    {\n"
           << "        float luma_val = dot(reg_prev.rgb, float3(0.299, 0.587, 0.114));\n"
           << "        float band_gain = (luma_val > 0.66) ? 1.08 : ((luma_val > 0.33) ? 0.85 : 0.52);\n"
           << "        reg_prev.rgb = saturate(reg_prev.rgb * band_gain);\n"
           << "    }\n";
    } else if (desc.cel_mode == HostTevCelMode::BackfaceInkOutline) {
        ss << "\n    // Clover Ink Silhouette\n"
           << "    reg_prev.rgb = float3(0.02, 0.02, 0.03);\n";
    } else if (desc.cel_mode == HostTevCelMode::VfxFilmTint) {
        ss << "\n    // Clover VFX Film Tint\n"
           << "    reg_prev.rgb = saturate(lerp(reg_prev.rgb, reg_prev.rgb * u_cel_tint.rgb, u_cel_tint.a));\n";
    }

    if (has_alpha_cmp) {
        ss << "\n    // GX Alpha Compare\n"
           << "    if (!" << combine_alpha_cmp_expr(desc.alpha_compare, "reg_prev.a") << ") {\n"
           << "        clip(-1.0);\n"
           << "    }\n";
    }

    if (has_fog) {
        ss << "\n    // GX EFB Fog Blend\n"
           << "    {\n"
           << "        float z_depth = saturate(vtx_data.clip_pos.z);\n"
           << "        float fog_f = saturate(z_depth * u_fog_coeffs.x - u_fog_coeffs.y);\n";
        if (desc.fog.mode == EfbFogMode::PerspExp) {
            ss << "        fog_f = saturate(1.0 - exp2(-8.0 * fog_f));\n";
        } else if (desc.fog.mode == EfbFogMode::PerspExp2) {
            ss << "        fog_f = saturate(1.0 - exp2(-8.0 * fog_f * fog_f));\n";
        }
        ss << "        reg_prev.rgb = lerp(reg_prev.rgb, u_fog_color.rgb, fog_f);\n"
           << "    }\n";
    }

    ss << "    return reg_prev;\n"
       << "}\n";
    return ss.str();
}

std::string VjHostTevShaderCompiler::generate_glsl_vk450(
    const HostTevShaderDesc& desc,
    uint64_t desc_hash,
    uint8_t active_stages,
    uint8_t active_ind_count,
    uint8_t tex_mask,
    bool has_alpha_cmp,
    bool has_fog
) {
    std::ostringstream ss;
    ss << "#version 450\n"
       << "// Viewtiful Joe Parity Vulkan GLSL 450 | hash=" << format_hex64(desc_hash)
       << " | stages=" << static_cast<unsigned>(active_stages)
       << " | ind=" << static_cast<unsigned>(active_ind_count) << "\n\n";

    ss << "layout(set = 0, binding = 0, std140) uniform VjTevUniforms {\n"
       << "    vec4 u_tev_reg0;\n"
       << "    vec4 u_tev_reg1;\n"
       << "    vec4 u_tev_reg2;\n"
       << "    vec4 u_konst_rgba[4];\n"
       << "    vec4 u_ind_mtx_row0[3];\n"
       << "    vec4 u_ind_mtx_row1[3];\n"
       << "    vec4 u_fog_coeffs;\n"
       << "    vec4 u_fog_color;\n"
       << "    vec4 u_cel_tint;\n"
       << "};\n\n";

    for (uint8_t slot = 0u; slot < 8u; ++slot) {
        if ((tex_mask & static_cast<uint8_t>(1u << slot)) != 0u) {
            ss << "layout(set = 0, binding = " << static_cast<unsigned>(slot + 1u)
               << ") uniform sampler2D g_tex" << static_cast<unsigned>(slot) << ";\n";
        }
    }
    ss << "\n"
       << "layout(location = 0) in vec4 v_ras_col0;\n"
       << "layout(location = 1) in vec4 v_ras_col1;\n"
       << "layout(location = 2) in vec2 v_uv_set[8];\n"
       << "layout(location = 0) out vec4 frag_color;\n\n";

    ss << "void main() {\n"
       << "    vec4 reg_prev = v_ras_col0;\n"
       << "    vec4 reg_c0 = u_tev_reg0;\n"
       << "    vec4 reg_c1 = u_tev_reg1;\n"
       << "    vec4 reg_c2 = u_tev_reg2;\n"
       << "    vec2 ind_accum_uv = vec2(0.0, 0.0);\n\n";

    for (uint8_t s = 0u; s < active_stages; ++s) {
        const TevCacheStageDesc& st = desc.tev_key.stages[s];
        const IndTexTevBinding& ib = desc.indirect_bindings[s];
        const unsigned su = static_cast<unsigned>(s);
        ss << "    // TEV Stage " << su << "\n"
           << "    {\n"
           << "        vec4 ras_rgba = v_ras_col0;\n"
           << "        vec4 konst_rgba = u_konst_rgba[" << (su % 4u) << "];\n"
           << "        vec4 tex_rgba = vec4(1.0, 1.0, 1.0, 1.0);\n";

        if (st.tex_map < 8u) {
            const unsigned tc = static_cast<unsigned>(st.tex_coord < 8u ? st.tex_coord : 0u);
            ss << "        vec2 stage_uv = v_uv_set[" << tc << "];\n";
            if (ib.enabled) {
                const IndTexOrderEntry& ord = desc.indirect_orders[ib.ind_stage % kIndTexStageCount];
                const unsigned ind_map = static_cast<unsigned>(ord.tex_map < 8u ? ord.tex_map : 0u);
                const unsigned ind_tc = static_cast<unsigned>(ord.tex_coord < 8u ? ord.tex_coord : 0u);
                const unsigned mtx_idx = static_cast<unsigned>(ib.mtx_id > 0u ? ((ib.mtx_id - 1u) % 3u) : 0u);
                const uint32_t div_s = VjGxIndirectTexPass::scale_divisor(ord.scale_s);
                const uint32_t div_t = VjGxIndirectTexPass::scale_divisor(ord.scale_t);
                ss << "        vec2 ind_coord = v_uv_set[" << ind_tc << "] / vec2("
                   << div_s << ".0, " << div_t << ".0);\n"
                   << "        vec4 ind_texel = texture(g_tex" << ind_map << ", ind_coord);\n"
                   << "        vec3 ind_vec = vec3(ind_texel.a, ind_texel.b, ind_texel.g) - vec3(0.5, 0.5, 0.5);\n"
                   << "        vec2 ind_delta = vec2(dot(u_ind_mtx_row0[" << mtx_idx << "].xyz, ind_vec), "
                   << "dot(u_ind_mtx_row1[" << mtx_idx << "].xyz, ind_vec)) * u_ind_mtx_row0[" << mtx_idx << "].w;\n";
                if (ib.add_prev) {
                    ss << "        ind_delta += ind_accum_uv;\n";
                }
                ss << "        ind_accum_uv = ind_delta;\n"
                   << "        stage_uv += ind_delta;\n";
            }
            ss << "        tex_rgba = texture(g_tex" << static_cast<unsigned>(st.tex_map) << ", stage_uv);\n";
        }

        const char* ca = glsl_color_arg_expr(st.color_in_a);
        const char* cb = glsl_color_arg_expr(st.color_in_b);
        const char* cc = glsl_color_arg_expr(st.color_in_c);
        const char* cd = glsl_color_arg_expr(st.color_in_d);
        const char* aa = alpha_arg_expr(st.alpha_in_a);
        const char* ab = alpha_arg_expr(st.alpha_in_b);
        const char* ac = alpha_arg_expr(st.alpha_in_c);
        const char* ad = alpha_arg_expr(st.alpha_in_d);

        if ((st.color_op & 1u) == 0u) {
            ss << "        vec3 col_res = " << cd << " + mix(" << ca << ", " << cb << ", " << cc << ");\n";
        } else {
            ss << "        vec3 col_res = " << cd << " - mix(" << ca << ", " << cb << ", " << cc << ");\n";
        }
        if ((st.alpha_op & 1u) == 0u) {
            ss << "        float alp_res = " << ad << " + mix(" << aa << ", " << ab << ", " << ac << ");\n";
        } else {
            ss << "        float alp_res = " << ad << " - mix(" << aa << ", " << ab << ", " << ac << ");\n";
        }

        if (st.clamp_out) {
            ss << "        reg_prev = vec4(clamp(col_res, 0.0, 1.0), clamp(alp_res, 0.0, 1.0));\n";
        } else {
            ss << "        reg_prev = vec4(col_res, alp_res);\n";
        }
        ss << "    }\n";
    }

    if (desc.cel_mode == HostTevCelMode::ToonRamp3Band) {
        ss << "\n    // Clover 3-Band Comic Toon Quantization\n"
           << "    {\n"
           << "        float luma_val = dot(reg_prev.rgb, vec3(0.299, 0.587, 0.114));\n"
           << "        float band_gain = (luma_val > 0.66) ? 1.08 : ((luma_val > 0.33) ? 0.85 : 0.52);\n"
           << "        reg_prev.rgb = clamp(reg_prev.rgb * band_gain, 0.0, 1.0);\n"
           << "    }\n";
    } else if (desc.cel_mode == HostTevCelMode::BackfaceInkOutline) {
        ss << "\n    // Clover Ink Silhouette\n"
           << "    reg_prev.rgb = vec3(0.02, 0.02, 0.03);\n";
    } else if (desc.cel_mode == HostTevCelMode::VfxFilmTint) {
        ss << "\n    // Clover VFX Film Tint\n"
           << "    reg_prev.rgb = clamp(mix(reg_prev.rgb, reg_prev.rgb * u_cel_tint.rgb, u_cel_tint.a), 0.0, 1.0);\n";
    }

    if (has_alpha_cmp) {
        ss << "\n    // GX Alpha Compare\n"
           << "    if (!" << combine_alpha_cmp_expr(desc.alpha_compare, "reg_prev.a") << ") {\n"
           << "        discard;\n"
           << "    }\n";
    }

    if (has_fog) {
        ss << "\n    // GX EFB Fog Blend\n"
           << "    {\n"
           << "        float z_depth = clamp(gl_FragCoord.z, 0.0, 1.0);\n"
           << "        float fog_f = clamp(z_depth * u_fog_coeffs.x - u_fog_coeffs.y, 0.0, 1.0);\n";
        if (desc.fog.mode == EfbFogMode::PerspExp) {
            ss << "        fog_f = clamp(1.0 - exp2(-8.0 * fog_f), 0.0, 1.0);\n";
        } else if (desc.fog.mode == EfbFogMode::PerspExp2) {
            ss << "        fog_f = clamp(1.0 - exp2(-8.0 * fog_f * fog_f), 0.0, 1.0);\n";
        }
        ss << "        reg_prev.rgb = mix(reg_prev.rgb, u_fog_color.rgb, fog_f);\n"
           << "    }\n";
    }

    ss << "    frag_color = reg_prev;\n"
       << "}\n";
    return ss.str();
}

const HostTevCompiledProgram& VjHostTevShaderCompiler::compile(
    const HostTevShaderDesc& desc,
    bool* was_cache_hit
) {
    ++total_compiles_;
    const uint64_t desc_hash = compute_descriptor_hash(desc);
    const TevCachePipelineKey backing_key = make_backing_cache_key(desc, desc_hash);

    bool backing_hit = false;
    const TevCacheEntry& backing_entry = tev_cache_.get_or_compile(backing_key, &backing_hit);

    auto it = program_index_.find(desc_hash);
    if (it != program_index_.end()) {
        ++cache_hits_;
        program_lru_.splice(program_lru_.begin(), program_lru_, it->second);
        it->second->program.from_cache = true;
        if (was_cache_hit != nullptr) {
            *was_cache_hit = true;
        }
        return it->second->program;
    }

    ++cache_misses_;
    const uint8_t active_stages = clamp_stage_count(desc.tev_key.num_stages);
    uint8_t active_ind_count = 0u;
    uint8_t tex_mask = 0u;

    for (uint8_t s = 0u; s < active_stages; ++s) {
        const TevCacheStageDesc& st = desc.tev_key.stages[s];
        if (st.tex_map < 8u) {
            tex_mask = static_cast<uint8_t>(tex_mask | static_cast<uint8_t>(1u << st.tex_map));
        }
        const IndTexTevBinding& ib = desc.indirect_bindings[s];
        if (ib.enabled) {
            ++active_ind_count;
            const IndTexOrderEntry& ord = desc.indirect_orders[ib.ind_stage % kIndTexStageCount];
            if (ord.tex_map < 8u) {
                tex_mask = static_cast<uint8_t>(tex_mask | static_cast<uint8_t>(1u << ord.tex_map));
            }
        }
    }

    const bool has_alpha_cmp = is_alpha_compare_active(desc.alpha_compare);
    const bool has_fog = (desc.fog.mode != EfbFogMode::None);

    HostTevCompiledProgram prog{};
    prog.descriptor_hash = desc_hash;
    prog.backing_cache_key = backing_entry.key_hash;
    prog.active_tev_stages = active_stages;
    prog.active_ind_stages = active_ind_count;
    prog.texture_slot_mask = tex_mask;
    prog.has_alpha_compare = has_alpha_cmp;
    prog.has_fog = has_fog;
    prog.from_cache = false;
    prog.hlsl_source = generate_hlsl_ps50(
        desc, desc_hash, active_stages, active_ind_count, tex_mask, has_alpha_cmp, has_fog
    );
    prog.glsl_source = generate_glsl_vk450(
        desc, desc_hash, active_stages, active_ind_count, tex_mask, has_alpha_cmp, has_fog
    );

    if (program_lru_.size() >= capacity_ && !program_lru_.empty()) {
        const uint64_t victim_hash = program_lru_.back().descriptor_hash;
        program_index_.erase(victim_hash);
        program_lru_.pop_back();
        ++evictions_;
    }

    program_lru_.push_front(LruProgramNode{desc_hash, std::move(prog)});
    program_index_[desc_hash] = program_lru_.begin();

    if (was_cache_hit != nullptr) {
        *was_cache_hit = false;
    }
    return program_lru_.front().program;
}

bool VjHostTevShaderCompiler::contains_hash(uint64_t descriptor_hash) const noexcept {
    return program_index_.find(descriptor_hash) != program_index_.end();
}

std::vector<uint64_t> VjHostTevShaderCompiler::lru_order_mru_to_lru() const {
    std::vector<uint64_t> order;
    order.reserve(program_lru_.size());
    for (const auto& node : program_lru_) {
        order.push_back(node.descriptor_hash);
    }
    return order;
}

bool VjHostTevShaderCompiler::save_cache_manifest(const std::filesystem::path& manifest_path) const {
    return tev_cache_.save_manifest(manifest_path);
}

size_t VjHostTevShaderCompiler::prewarm_cache_manifest(const std::filesystem::path& manifest_path) {
    return tev_cache_.prewarm_from_manifest(manifest_path);
}

HostTevCompilerStats VjHostTevShaderCompiler::stats() const noexcept {
    HostTevCompilerStats out_stats{};
    const VjTevShaderCacheStats backing = tev_cache_.stats();
    out_stats.capacity = capacity_;
    out_stats.current_entries = program_lru_.size();
    out_stats.total_compiles = total_compiles_;
    out_stats.cache_hits = cache_hits_;
    out_stats.cache_misses = cache_misses_;
    out_stats.evictions = evictions_;
    out_stats.prewarmed_loaded = backing.prewarmed_loaded;
    out_stats.hit_ratio = (total_compiles_ > 0ull)
        ? (static_cast<double>(cache_hits_) / static_cast<double>(total_compiles_))
        : 0.0;
    return out_stats;
}

} // namespace vj::gfx

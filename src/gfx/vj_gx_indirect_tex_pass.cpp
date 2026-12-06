#include "vj_gx_indirect_tex_pass.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace vj::gfx {

void VjGxIndirectTexPass::reset() noexcept {
    orders_.fill(IndTexOrderEntry{});
    matrices_.fill(IndTexMtx2x3{});
    tev_bindings_.fill(IndTexTevBinding{});
}

bool VjGxIndirectTexPass::gx_set_ind_tex_order(uint8_t ind_stage, uint8_t tex_coord, uint8_t tex_map) noexcept {
    if (ind_stage >= kIndTexStageCount) {
        return false;
    }
    orders_[ind_stage].tex_coord = tex_coord;
    orders_[ind_stage].tex_map   = tex_map;
    return true;
}

bool VjGxIndirectTexPass::gx_set_ind_tex_coord_scale(
    uint8_t ind_stage,
    IndTexScale scale_s,
    IndTexScale scale_t
) noexcept {
    if (ind_stage >= kIndTexStageCount) {
        return false;
    }
    orders_[ind_stage].scale_s = scale_s;
    orders_[ind_stage].scale_t = scale_t;
    return true;
}

bool VjGxIndirectTexPass::gx_set_ind_tex_mtx(uint8_t mtx_slot, const IndTexMtx2x3& mtx) noexcept {
    if (mtx_slot >= kIndTexMtxCount) {
        return false;
    }
    IndTexMtx2x3 clamped = mtx;
    clamped.scale_exp = static_cast<int8_t>(std::clamp<int32_t>(static_cast<int32_t>(mtx.scale_exp), -17, 46));
    matrices_[mtx_slot] = clamped;
    return true;
}

bool VjGxIndirectTexPass::gx_set_tev_indirect(uint8_t tev_stage, const IndTexTevBinding& binding) noexcept {
    if (tev_stage >= kIndTexTevStages || binding.ind_stage >= kIndTexStageCount || binding.mtx_id > kIndTexMtxCount) {
        return false;
    }
    tev_bindings_[tev_stage] = binding;
    return true;
}

void VjGxIndirectTexPass::apply_effect_preset(IndTexEffectPreset preset, float intensity) noexcept {
    const float k = std::clamp<float>(intensity, 0.0f, 2.0f);
    IndTexMtx2x3 mtx{};
    IndTexTevBinding bind{};
    bind.enabled   = true;
    bind.ind_stage = 0u;
    bind.format    = IndTexFormat::Bits8;
    bind.bias_sel  = IndTexBiasSel::STU;
    bind.mtx_id    = 1u; // ITM_0

    if (preset == IndTexEffectPreset::UnderseaRefraction) {
        mtx.m[0][0]   = 0.25f * k;
        mtx.m[1][1]   = 0.25f * k;
        mtx.scale_exp = -2;
        bind.wrap_s   = IndTexWrap::Wrap256;
        bind.wrap_t   = IndTexWrap::Wrap256;
    } else if (preset == IndTexEffectPreset::FireLeoHeatHaze) {
        mtx.m[0][0]   = 0.18f * k;
        mtx.m[1][1]   = 0.35f * k;
        mtx.scale_exp = -3;
        bind.wrap_s   = IndTexWrap::Wrap128;
        bind.wrap_t   = IndTexWrap::Wrap128;
    } else {
        // Mach Speed horizontal warp
        mtx.m[0][0]   = 0.45f * k;
        mtx.m[1][1]   = 0.08f * k;
        mtx.scale_exp = -2;
        bind.wrap_s   = IndTexWrap::Off;
        bind.wrap_t   = IndTexWrap::Off;
    }

    (void)gx_set_ind_tex_order(0u, 0u, 0u);
    (void)gx_set_ind_tex_coord_scale(0u, IndTexScale::Div2, IndTexScale::Div2);
    (void)gx_set_ind_tex_mtx(0u, mtx);
    (void)gx_set_tev_indirect(0u, bind);
}

IndTexPackedMtx2x3 VjGxIndirectTexPass::pack_ind_mtx_fixed(const IndTexMtx2x3& mtx) noexcept {
    IndTexPackedMtx2x3 packed{};
    packed.scale_exp = static_cast<int8_t>(std::clamp<int32_t>(static_cast<int32_t>(mtx.scale_exp), -17, 46));
    for (size_t r = 0u; r < 2u; ++r) {
        for (size_t c = 0u; c < 3u; ++c) {
            const float clamped_f = std::clamp<float>(mtx.m[r][c], -1.0f, 1.0f);
            const int32_t q       = static_cast<int32_t>(std::lround(clamped_f * 1024.0f));
            packed.q10[r][c]      = static_cast<int16_t>(std::clamp<int32_t>(q, -1024, 1023));
        }
    }
    return packed;
}

uint32_t VjGxIndirectTexPass::scale_divisor(IndTexScale s) noexcept {
    const uint32_t shift = static_cast<uint32_t>(s);
    return (shift <= 8u) ? (uint32_t{1u} << shift) : 256u;
}

uint32_t VjGxIndirectTexPass::wrap_modulus(IndTexWrap w) noexcept {
    switch (w) {
        case IndTexWrap::Wrap256: return 256u;
        case IndTexWrap::Wrap128: return 128u;
        case IndTexWrap::Wrap64:  return 64u;
        case IndTexWrap::Wrap32:  return 32u;
        case IndTexWrap::Wrap16:  return 16u;
        case IndTexWrap::Wrap0:   return 0u;
        case IndTexWrap::Off:
        default:                  return 0u;
    }
}

float VjGxIndirectTexPass::apply_format_and_bias(uint8_t raw_u8, IndTexFormat fmt, bool biased) noexcept {
    uint32_t val = raw_u8;
    int32_t bias = 0;
    switch (fmt) {
        case IndTexFormat::Bits8: bias = biased ? -128 : 0; break;
        case IndTexFormat::Bits5: val >>= 3u; bias = biased ? 1 : 0; break;
        case IndTexFormat::Bits4: val >>= 4u; bias = biased ? 1 : 0; break;
        case IndTexFormat::Bits3: val >>= 5u; bias = biased ? 1 : 0; break;
    }
    return static_cast<float>(static_cast<int32_t>(val) + bias) / 256.0f;
}

float VjGxIndirectTexPass::apply_wrap(float coord, IndTexWrap w) noexcept {
    if (w == IndTexWrap::Off) {
        return coord;
    }
    if (w == IndTexWrap::Wrap0) {
        return 0.0f;
    }
    const float mod = static_cast<float>(wrap_modulus(w));
    float wrapped   = std::fmod(coord, mod);
    if (wrapped < 0.0f) {
        wrapped += mod;
    }
    return wrapped;
}

IndTexUvDelta VjGxIndirectTexPass::evaluate_tev_indirect_uv(
    uint8_t tev_stage,
    float base_u,
    float base_v,
    uint8_t ind_s_u8,
    uint8_t ind_t_u8,
    uint8_t ind_u_u8
) const noexcept {
    IndTexUvDelta res{};
    res.wrapped_u = base_u;
    res.wrapped_v = base_v;
    if (tev_stage >= kIndTexTevStages) {
        return res;
    }

    const auto& bind = tev_bindings_[tev_stage];
    res.wrapped_u = apply_wrap(base_u, bind.wrap_s);
    res.wrapped_v = apply_wrap(base_v, bind.wrap_t);

    if (!bind.enabled || bind.mtx_id == 0u || bind.mtx_id > kIndTexMtxCount) {
        return res;
    }

    const uint8_t bmask = static_cast<uint8_t>(bind.bias_sel);
    const float s = apply_format_and_bias(ind_s_u8, bind.format, (bmask & 1u) != 0u);
    const float t = apply_format_and_bias(ind_t_u8, bind.format, (bmask & 2u) != 0u);
    const float u = apply_format_and_bias(ind_u_u8, bind.format, (bmask & 4u) != 0u);

    const auto& mtx     = matrices_[bind.mtx_id - 1u];
    const float scale_f = std::ldexp(1.0f, static_cast<int>(mtx.scale_exp));

    res.du = (mtx.m[0][0] * s + mtx.m[0][1] * t + mtx.m[0][2] * u) * scale_f;
    res.dv = (mtx.m[1][0] * s + mtx.m[1][1] * t + mtx.m[1][2] * u) * scale_f;
    res.wrapped_u += res.du;
    res.wrapped_v += res.dv;
    return res;
}

IndTexUniformPayload VjGxIndirectTexPass::build_uniform_payload(uint8_t tev_stage) const noexcept {
    IndTexUniformPayload ubo{};
    if (tev_stage >= kIndTexTevStages) {
        return ubo;
    }
    const auto& bind = tev_bindings_[tev_stage];
    ubo.bias_mask    = static_cast<uint32_t>(bind.bias_sel);
    ubo.wrap_s_mod   = wrap_modulus(bind.wrap_s);
    ubo.wrap_t_mod   = wrap_modulus(bind.wrap_t);
    ubo.format_id    = static_cast<uint32_t>(bind.format);

    if (bind.enabled && bind.mtx_id >= 1u && bind.mtx_id <= kIndTexMtxCount) {
        const auto& mtx     = matrices_[bind.mtx_id - 1u];
        const float scale_f = std::ldexp(1.0f, static_cast<int>(mtx.scale_exp));
        ubo.mtx_rows[0] = mtx.m[0][0];
        ubo.mtx_rows[1] = mtx.m[0][1];
        ubo.mtx_rows[2] = mtx.m[0][2];
        ubo.mtx_rows[3] = scale_f;
        ubo.mtx_rows[4] = mtx.m[1][0];
        ubo.mtx_rows[5] = mtx.m[1][1];
        ubo.mtx_rows[6] = mtx.m[1][2];
        ubo.mtx_rows[7] = 1.0f;
    }
    return ubo;
}

std::string VjGxIndirectTexPass::emit_hlsl_perturb_expr(uint8_t tev_stage) const {
    if (tev_stage >= kIndTexTevStages || !tev_bindings_[tev_stage].enabled) {
        return "uv_perturbed = uv_base;";
    }
    char buf[160]{};
    std::snprintf(
        buf,
        sizeof(buf),
        "uv_perturbed = uv_base + float2(dot(ind_mtx_row0.xyz, ind_stu), dot(ind_mtx_row1.xyz, ind_stu)) * ind_mtx_row0.w;"
    );
    return std::string(buf);
}

} // namespace vj::gfx

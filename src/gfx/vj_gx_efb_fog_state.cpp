#include "vj_gx_efb_fog_state.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace vj::gfx {

void VjGxEfbFogState::reset() noexcept {
    alpha_ = EfbFogAlphaCompareState{};
    zmode_ = EfbFogZModeState{};
    blend_ = EfbFogBlendState{};
    fog_   = EfbFogParams{};
    clear_ = EfbFogClearValues{};
}

void VjGxEfbFogState::gx_set_alpha_compare(
    EfbFogCompareOp comp0,
    uint8_t ref0,
    EfbFogAlphaLogicOp op,
    EfbFogCompareOp comp1,
    uint8_t ref1
) noexcept {
    alpha_.comp0 = comp0;
    alpha_.ref0  = ref0;
    alpha_.op    = op;
    alpha_.comp1 = comp1;
    alpha_.ref1  = ref1;
}

void VjGxEfbFogState::gx_set_z_mode(bool compare_enable, EfbFogCompareOp func, bool update_enable) noexcept {
    zmode_.compare_enable = compare_enable;
    zmode_.func           = func;
    zmode_.update_enable  = update_enable;
}

void VjGxEfbFogState::gx_set_blend_mode(
    EfbFogBlendType type,
    EfbFogBlendFactor src_f,
    EfbFogBlendFactor dst_f
) noexcept {
    blend_.type       = type;
    blend_.src_factor = src_f;
    blend_.dst_factor = dst_f;
}

void VjGxEfbFogState::gx_set_fog(
    EfbFogMode mode,
    float start_z,
    float end_z,
    float z_near,
    float z_far,
    uint32_t color_rgba8
) noexcept {
    fog_.mode        = mode;
    fog_.start_z     = start_z;
    fog_.end_z       = end_z;
    fog_.z_near      = z_near;
    fog_.z_far       = z_far;
    fog_.color_rgba8 = color_rgba8;
}

void VjGxEfbFogState::gx_set_copy_clear(uint32_t rgba8, uint32_t z24) noexcept {
    clear_.rgba8 = rgba8;
    clear_.z24   = z24 & kEfbFogZ24MaxVal;
}

bool VjGxEfbFogState::validate_efb_copy_rect(const EfbFogCopyRect& rect) const noexcept {
    if (rect.width == 0u || rect.height == 0u) {
        return false;
    }
    if ((static_cast<uint32_t>(rect.src_x) + static_cast<uint32_t>(rect.width)) > kEfbFogMaxWidth) {
        return false;
    }
    if ((static_cast<uint32_t>(rect.src_y) + static_cast<uint32_t>(rect.height)) > kEfbFogMaxHeight) {
        return false;
    }
    if (rect.format == EfbFogCopyFormat::Yuy2 && (rect.width % 2u) != 0u) {
        return false; // 4:2:2 YUY2 requires even pixel width
    }
    return true;
}

uint32_t VjGxEfbFogState::compute_efb_copy_bytes(const EfbFogCopyRect& rect) const noexcept {
    if (!validate_efb_copy_rect(rect)) {
        return 0u;
    }
    const uint32_t bpp = (rect.format == EfbFogCopyFormat::Yuy2) ? 2u : 4u;
    return static_cast<uint32_t>(rect.width) * static_cast<uint32_t>(rect.height) * bpp;
}

bool VjGxEfbFogState::eval_single_cmp(EfbFogCompareOp op, uint8_t lhs, uint8_t rhs) noexcept {
    switch (op) {
        case EfbFogCompareOp::Never:   return false;
        case EfbFogCompareOp::Less:    return lhs < rhs;
        case EfbFogCompareOp::Equal:   return lhs == rhs;
        case EfbFogCompareOp::LEqual:  return lhs <= rhs;
        case EfbFogCompareOp::Greater: return lhs > rhs;
        case EfbFogCompareOp::NEqual:  return lhs != rhs;
        case EfbFogCompareOp::GEqual:  return lhs >= rhs;
        case EfbFogCompareOp::Always:
        default:                       return true;
    }
}

bool VjGxEfbFogState::evaluate_alpha_test(uint8_t alpha_val) const noexcept {
    const bool r0 = eval_single_cmp(alpha_.comp0, alpha_val, alpha_.ref0);
    const bool r1 = eval_single_cmp(alpha_.comp1, alpha_val, alpha_.ref1);
    switch (alpha_.op) {
        case EfbFogAlphaLogicOp::And:  return r0 && r1;
        case EfbFogAlphaLogicOp::Or:   return r0 || r1;
        case EfbFogAlphaLogicOp::Xor:  return r0 != r1;
        case EfbFogAlphaLogicOp::Xnor: return r0 == r1;
    }
    return true;
}

EfbFogUniformBlock VjGxEfbFogState::build_fog_ubo() const noexcept {
    EfbFogUniformBlock ubo{};
    ubo.mode_id = static_cast<uint32_t>(fog_.mode);
    ubo.color_r = static_cast<float>((fog_.color_rgba8 >> 24u) & 0xFFu) / 255.0f;
    ubo.color_g = static_cast<float>((fog_.color_rgba8 >> 16u) & 0xFFu) / 255.0f;
    ubo.color_b = static_cast<float>((fog_.color_rgba8 >> 8u) & 0xFFu) / 255.0f;
    ubo.color_a = static_cast<float>(fog_.color_rgba8 & 0xFFu) / 255.0f;

    const float dz_se = fog_.end_z - fog_.start_z;
    const float dz_nf = fog_.z_far - fog_.z_near;
    if (fog_.mode == EfbFogMode::None || std::fabs(dz_se) < 1e-6f || std::fabs(dz_nf) < 1e-6f) {
        return ubo;
    }

    if (fog_.mode == EfbFogMode::OrthoLin) {
        ubo.coeff_a = dz_nf / dz_se;
        ubo.coeff_b = 0.0f;
        ubo.coeff_c = (fog_.start_z - fog_.z_near) / dz_se;
    } else {
        // Dolphin GX perspective fog coefficients A, B, C
        ubo.coeff_a = (fog_.z_far * fog_.z_near) / (dz_nf * dz_se);
        ubo.coeff_b = fog_.z_far / dz_nf;
        ubo.coeff_c = fog_.start_z / dz_se;
    }
    return ubo;
}

float VjGxEfbFogState::evaluate_fog_factor(float z_ndc) const noexcept {
    if (fog_.mode == EfbFogMode::None) {
        return 0.0f;
    }
    const EfbFogUniformBlock ubo = build_fog_ubo();
    const float z = std::clamp<float>(z_ndc, 0.0f, 1.0f);

    float ze = 0.0f;
    if (fog_.mode == EfbFogMode::OrthoLin) {
        ze = z * ubo.coeff_a - ubo.coeff_c;
    } else {
        const float denom = ubo.coeff_b - z;
        ze = (std::fabs(denom) < 1e-6f) ? 1.0f : ((ubo.coeff_a / denom) - ubo.coeff_c);
    }
    const float clamped = std::clamp<float>(ze, 0.0f, 1.0f);

    if (fog_.mode == EfbFogMode::PerspExp) {
        return std::clamp<float>(1.0f - std::exp2(-8.0f * clamped), 0.0f, 1.0f);
    }
    if (fog_.mode == EfbFogMode::PerspExp2) {
        return std::clamp<float>(1.0f - std::exp2(-8.0f * clamped * clamped), 0.0f, 1.0f);
    }
    return clamped;
}

EfbFogBackendParityDesc VjGxEfbFogState::build_backend_parity() const noexcept {
    EfbFogBackendParityDesc d{};
    d.depth_test_enable  = zmode_.compare_enable;
    d.depth_write_enable = zmode_.update_enable;

    // Vulkan VkCompareOp (0..7) vs D3D11_COMPARISON_FUNC (1..8)
    d.vk_compare_op    = static_cast<uint32_t>(zmode_.func);
    d.d3d_compare_func = static_cast<uint32_t>(zmode_.func) + 1u;

    d.blend_enable = (blend_.type == EfbFogBlendType::Blend || blend_.type == EfbFogBlendType::Subtract);
    // Vulkan VK_BLEND_OP_ADD=0, REVERSE_SUBTRACT=2 vs D3D11_BLEND_OP_ADD=1, REV_SUBTRACT=3
    d.vk_blend_op  = (blend_.type == EfbFogBlendType::Subtract) ? 2u : 0u;
    d.d3d_blend_op = (blend_.type == EfbFogBlendType::Subtract) ? 3u : 1u;

    auto map_vk = [](EfbFogBlendFactor f) noexcept -> uint32_t {
        switch (f) {
            case EfbFogBlendFactor::Zero:        return 0u;
            case EfbFogBlendFactor::One:         return 1u;
            case EfbFogBlendFactor::SrcColor:    return 2u;
            case EfbFogBlendFactor::InvSrcColor: return 3u;
            case EfbFogBlendFactor::SrcAlpha:    return 6u;
            case EfbFogBlendFactor::InvSrcAlpha: return 7u;
            case EfbFogBlendFactor::DstAlpha:    return 8u;
            case EfbFogBlendFactor::InvDstAlpha: return 9u;
        }
        return 1u;
    };
    auto map_d3d = [](EfbFogBlendFactor f) noexcept -> uint32_t {
        switch (f) {
            case EfbFogBlendFactor::Zero:        return 1u;
            case EfbFogBlendFactor::One:         return 2u;
            case EfbFogBlendFactor::SrcColor:    return 3u;
            case EfbFogBlendFactor::InvSrcColor: return 4u;
            case EfbFogBlendFactor::SrcAlpha:    return 5u;
            case EfbFogBlendFactor::InvSrcAlpha: return 6u;
            case EfbFogBlendFactor::DstAlpha:    return 7u;
            case EfbFogBlendFactor::InvDstAlpha: return 8u;
        }
        return 2u;
    };

    d.vk_src_factor   = map_vk(blend_.src_factor);
    d.d3d_src_factor  = map_d3d(blend_.src_factor);
    d.vk_dst_factor   = map_vk(blend_.dst_factor);
    d.d3d_dst_factor  = map_d3d(blend_.dst_factor);
    d.parity_verified = (d.d3d_compare_func == d.vk_compare_op + 1u);
    return d;
}

std::string VjGxEfbFogState::hlsl_cmp_token(EfbFogCompareOp op) {
    switch (op) {
        case EfbFogCompareOp::Less:    return "<";
        case EfbFogCompareOp::Equal:   return "==";
        case EfbFogCompareOp::LEqual:  return "<=";
        case EfbFogCompareOp::Greater: return ">";
        case EfbFogCompareOp::NEqual:  return "!=";
        case EfbFogCompareOp::GEqual:  return ">=";
        case EfbFogCompareOp::Never:   return "false";
        case EfbFogCompareOp::Always:
        default:                       return "true";
    }
}

std::string VjGxEfbFogState::emit_alpha_test_hlsl_expr() const {
    auto fmt_term = [](EfbFogCompareOp op, uint8_t ref) -> std::string {
        if (op == EfbFogCompareOp::Always) return "true";
        if (op == EfbFogCompareOp::Never)  return "false";
        char buf[64]{};
        std::snprintf(buf, sizeof(buf), "(alpha_u8 %s %uu)", hlsl_cmp_token(op).c_str(), static_cast<unsigned>(ref));
        return std::string(buf);
    };

    const std::string t0 = fmt_term(alpha_.comp0, alpha_.ref0);
    const std::string t1 = fmt_term(alpha_.comp1, alpha_.ref1);
    switch (alpha_.op) {
        case EfbFogAlphaLogicOp::And:  return "(" + t0 + " && " + t1 + ")";
        case EfbFogAlphaLogicOp::Or:   return "(" + t0 + " || " + t1 + ")";
        case EfbFogAlphaLogicOp::Xor:  return "(" + t0 + " != " + t1 + ")";
        case EfbFogAlphaLogicOp::Xnor: return "(" + t0 + " == " + t1 + ")";
    }
    return "true";
}

} // namespace vj::gfx

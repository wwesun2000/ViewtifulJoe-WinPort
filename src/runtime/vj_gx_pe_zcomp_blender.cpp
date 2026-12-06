#include "runtime/vj_gx_pe_zcomp_blender.hpp"

#include <algorithm>

namespace vj::runtime {

namespace {

[[nodiscard]] uint8_t clamp_u8(int32_t v) noexcept {
    return static_cast<uint8_t>(std::clamp<int32_t>(v, 0, 255));
}

[[nodiscard]] uint8_t factor_weight(
    GxPeBlendFactor f,
    uint8_t other_ch,
    uint8_t src_a,
    uint8_t dst_a
) noexcept {
    switch (f) {
        case GxPeBlendFactor::Zero:          return 0u;
        case GxPeBlendFactor::One:           return 255u;
        case GxPeBlendFactor::OtherColor:    return other_ch;
        case GxPeBlendFactor::InvOtherColor: return static_cast<uint8_t>(255u - other_ch);
        case GxPeBlendFactor::SrcAlpha:      return src_a;
        case GxPeBlendFactor::InvSrcAlpha:   return static_cast<uint8_t>(255u - src_a);
        case GxPeBlendFactor::DstAlpha:      return dst_a;
        case GxPeBlendFactor::InvDstAlpha:   return static_cast<uint8_t>(255u - dst_a);
    }
    return 0u;
}

[[nodiscard]] uint8_t blend_channel(
    uint8_t src_c,
    uint8_t dst_c,
    uint8_t src_w,
    uint8_t dst_w
) noexcept {
    const int32_t num = static_cast<int32_t>(src_c) * static_cast<int32_t>(src_w) +
                        static_cast<int32_t>(dst_c) * static_cast<int32_t>(dst_w);
    return clamp_u8((num + 127) / 255);
}

} // namespace

bool VjGxPeZcompBlender::eval_compare_u32(GxPeCompareOp op, uint32_t lhs, uint32_t rhs) noexcept {
    switch (op) {
        case GxPeCompareOp::Never:   return false;
        case GxPeCompareOp::Less:    return lhs < rhs;
        case GxPeCompareOp::Equal:   return lhs == rhs;
        case GxPeCompareOp::LEqual:  return lhs <= rhs;
        case GxPeCompareOp::Greater: return lhs > rhs;
        case GxPeCompareOp::NEqual:  return lhs != rhs;
        case GxPeCompareOp::GEqual:  return lhs >= rhs;
        case GxPeCompareOp::Always:  return true;
    }
    return false;
}

bool VjGxPeZcompBlender::eval_alpha_compare(const GxPePipelineState& st, uint8_t src_alpha) noexcept {
    const bool p0 = eval_compare_u32(st.alpha_comp0, src_alpha, st.alpha_ref0);
    const bool p1 = eval_compare_u32(st.alpha_comp1, src_alpha, st.alpha_ref1);
    switch (st.alpha_logic) {
        case GxPeAlphaLogic::And:  return p0 && p1;
        case GxPeAlphaLogic::Or:   return p0 || p1;
        case GxPeAlphaLogic::Xor:  return p0 != p1;
        case GxPeAlphaLogic::Xnor: return p0 == p1;
    }
    return true;
}

uint8_t VjGxPeZcompBlender::apply_logic_op(GxPeLogicOp op, uint8_t src, uint8_t dst) noexcept {
    switch (op) {
        case GxPeLogicOp::Clear:   return 0x00u;
        case GxPeLogicOp::And:     return static_cast<uint8_t>(src & dst);
        case GxPeLogicOp::RevAnd:  return static_cast<uint8_t>(src & ~dst);
        case GxPeLogicOp::Copy:    return src;
        case GxPeLogicOp::InvAnd:  return static_cast<uint8_t>(~src & dst);
        case GxPeLogicOp::Noop:    return dst;
        case GxPeLogicOp::Xor:     return static_cast<uint8_t>(src ^ dst);
        case GxPeLogicOp::Or:      return static_cast<uint8_t>(src | dst);
        case GxPeLogicOp::Nor:     return static_cast<uint8_t>(~(src | dst));
        case GxPeLogicOp::Equiv:   return static_cast<uint8_t>(~(src ^ dst));
        case GxPeLogicOp::Inv:     return static_cast<uint8_t>(~dst);
        case GxPeLogicOp::RevOr:   return static_cast<uint8_t>(src | ~dst);
        case GxPeLogicOp::InvCopy: return static_cast<uint8_t>(~src);
        case GxPeLogicOp::InvOr:   return static_cast<uint8_t>(~src | dst);
        case GxPeLogicOp::Nand:    return static_cast<uint8_t>(~(src & dst));
        case GxPeLogicOp::Set:     return 0xFFu;
    }
    return src;
}

GxPePixel VjGxPeZcompBlender::blend_rgba(
    const GxPePipelineState& st,
    GxPePixel src,
    GxPePixel dst
) noexcept {
    GxPePixel out = dst;
    switch (st.blend_mode) {
        case GxPeBlendMode::None:
            out.r = src.r;
            out.g = src.g;
            out.b = src.b;
            out.a = src.a;
            break;
        case GxPeBlendMode::Blend: {
            out.r = blend_channel(src.r, dst.r,
                                  factor_weight(st.src_factor, dst.r, src.a, dst.a),
                                  factor_weight(st.dst_factor, src.r, src.a, dst.a));
            out.g = blend_channel(src.g, dst.g,
                                  factor_weight(st.src_factor, dst.g, src.a, dst.a),
                                  factor_weight(st.dst_factor, src.g, src.a, dst.a));
            out.b = blend_channel(src.b, dst.b,
                                  factor_weight(st.src_factor, dst.b, src.a, dst.a),
                                  factor_weight(st.dst_factor, src.b, src.a, dst.a));
            out.a = blend_channel(src.a, dst.a,
                                  factor_weight(st.src_factor, dst.a, src.a, dst.a),
                                  factor_weight(st.dst_factor, src.a, src.a, dst.a));
            break;
        }
        case GxPeBlendMode::Subtract:
            out.r = clamp_u8(static_cast<int32_t>(dst.r) - static_cast<int32_t>(src.r));
            out.g = clamp_u8(static_cast<int32_t>(dst.g) - static_cast<int32_t>(src.g));
            out.b = clamp_u8(static_cast<int32_t>(dst.b) - static_cast<int32_t>(src.b));
            out.a = clamp_u8(static_cast<int32_t>(dst.a) - static_cast<int32_t>(src.a));
            break;
        case GxPeBlendMode::Logic:
            out.r = apply_logic_op(st.logic_op, src.r, dst.r);
            out.g = apply_logic_op(st.logic_op, src.g, dst.g);
            out.b = apply_logic_op(st.logic_op, src.b, dst.b);
            out.a = apply_logic_op(st.logic_op, src.a, dst.a);
            break;
    }

    if (!st.color_update) {
        out.r = dst.r;
        out.g = dst.g;
        out.b = dst.b;
    }
    if (st.dst_alpha_enable) {
        out.a = st.dst_alpha_value;
    } else if (!st.alpha_update) {
        out.a = dst.a;
    }
    return out;
}

GxPePixelResult VjGxPeZcompBlender::shade_pixel(
    const GxPePipelineState& st,
    GxPePixel src,
    GxPePixel dst
) noexcept {
    GxPePixelResult res{};
    res.out_pixel = dst;

    const uint32_t src_z = src.z24 & kGxPeZ24Mask;
    const uint32_t dst_z = dst.z24 & kGxPeZ24Mask;
    const bool z_ok = !st.z_compare_enable || eval_compare_u32(st.z_func, src_z, dst_z);

    if (st.z_comp_before_tex) {
        res.passed_z = z_ok;
        if (!z_ok) {
            res.early_z_rejected = true;
            return res;
        }
        res.passed_alpha = eval_alpha_compare(st, src.a);
        if (!res.passed_alpha) {
            return res;
        }
    } else {
        res.passed_alpha = eval_alpha_compare(st, src.a);
        if (!res.passed_alpha) {
            return res;
        }
        res.passed_z = z_ok;
        if (!z_ok) {
            return res;
        }
    }

    res.out_pixel = blend_rgba(st, src, dst);
    res.wrote_color = st.color_update || st.alpha_update || st.dst_alpha_enable;
    if (st.z_compare_enable && st.z_update_enable) {
        res.out_pixel.z24 = src_z;
        res.wrote_z = true;
    } else {
        res.out_pixel.z24 = dst_z;
    }
    return res;
}

} // namespace vj::runtime

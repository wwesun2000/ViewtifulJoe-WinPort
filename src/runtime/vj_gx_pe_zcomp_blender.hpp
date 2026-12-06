#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Flipper GX Pixel Engine (PE)
// Z-Compare, Dual Alpha Compare, Destination Alpha & EFB Blend Reference Engine
// Standalone C++20; uses distinct GxPe* identifiers.
// ============================================================================

#include <cstdint>

#include "gfx/vj_gx_efb_fog_state.hpp"
#include "runtime/vj_dolphin_gx_state.hpp"

namespace vj::runtime {

inline constexpr uint32_t kGxPeZ24Mask = 0x00FFFFFFu;

enum class GxPeCompareOp : uint8_t {
    Never = 0u,
    Less = 1u,
    Equal = 2u,
    LEqual = 3u,
    Greater = 4u,
    NEqual = 5u,
    GEqual = 6u,
    Always = 7u
};

enum class GxPeAlphaLogic : uint8_t {
    And = 0u,
    Or = 1u,
    Xor = 2u,
    Xnor = 3u
};

enum class GxPeBlendMode : uint8_t {
    None = 0u,
    Blend = 1u,
    Logic = 2u,
    Subtract = 3u
};

enum class GxPeBlendFactor : uint8_t {
    Zero = 0u,
    One = 1u,
    OtherColor = 2u,    // DstColor for src factor; SrcColor for dst factor
    InvOtherColor = 3u,
    SrcAlpha = 4u,
    InvSrcAlpha = 5u,
    DstAlpha = 6u,
    InvDstAlpha = 7u
};

enum class GxPeLogicOp : uint8_t {
    Clear = 0u,
    And = 1u,
    RevAnd = 2u,
    Copy = 3u,
    InvAnd = 4u,
    Noop = 5u,
    Xor = 6u,
    Or = 7u,
    Nor = 8u,
    Equiv = 9u,
    Inv = 10u,
    RevOr = 11u,
    InvCopy = 12u,
    InvOr = 13u,
    Nand = 14u,
    Set = 15u
};

struct GxPePixel {
    uint8_t r = 0u;
    uint8_t g = 0u;
    uint8_t b = 0u;
    uint8_t a = 255u;
    uint32_t z24 = kGxPeZ24Mask;
};

struct GxPePipelineState {
    bool z_compare_enable = true;
    GxPeCompareOp z_func = GxPeCompareOp::LEqual;
    bool z_update_enable = true;
    bool z_comp_before_tex = true; // true = early-Z, false = late-Z

    GxPeCompareOp alpha_comp0 = GxPeCompareOp::Always;
    uint8_t alpha_ref0 = 0u;
    GxPeAlphaLogic alpha_logic = GxPeAlphaLogic::And;
    GxPeCompareOp alpha_comp1 = GxPeCompareOp::Always;
    uint8_t alpha_ref1 = 0u;

    GxPeBlendMode blend_mode = GxPeBlendMode::None;
    GxPeBlendFactor src_factor = GxPeBlendFactor::SrcAlpha;
    GxPeBlendFactor dst_factor = GxPeBlendFactor::InvSrcAlpha;
    GxPeLogicOp logic_op = GxPeLogicOp::Copy;

    bool color_update = true;
    bool alpha_update = true;
    bool dst_alpha_enable = false;
    uint8_t dst_alpha_value = 255u;
};

struct GxPePixelResult {
    bool passed_z = false;
    bool passed_alpha = false;
    bool early_z_rejected = false;
    bool wrote_color = false;
    bool wrote_z = false;
    GxPePixel out_pixel{};
};

class VjGxPeZcompBlender {
public:
    [[nodiscard]] static bool eval_compare_u32(GxPeCompareOp op, uint32_t lhs, uint32_t rhs) noexcept;
    [[nodiscard]] static bool eval_alpha_compare(const GxPePipelineState& st, uint8_t src_alpha) noexcept;
    [[nodiscard]] static uint8_t apply_logic_op(GxPeLogicOp op, uint8_t src, uint8_t dst) noexcept;
    [[nodiscard]] static GxPePixel blend_rgba(const GxPePipelineState& st, GxPePixel src, GxPePixel dst) noexcept;

    [[nodiscard]] static GxPePixelResult shade_pixel(
        const GxPePipelineState& st,
        GxPePixel src,
        GxPePixel dst
    ) noexcept;
};

} // namespace vj::runtime

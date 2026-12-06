#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room GX EFB Copy, Alpha Compare, Z-Buffer &
// Linear/Exponential Fog State Parity (Vulkan 1.3 <-> D3D11)
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct EfbFog* identifiers to coexist cleanly with
// vj_gx_types.hpp, vj_gx_tev_hlsl_gen.hpp, and vj_dolphin_gx_state.hpp.
// ============================================================================

#include <array>
#include <cstdint>
#include <string>

namespace vj::gfx {

inline constexpr uint32_t kEfbFogMaxWidth   = 640u;
inline constexpr uint32_t kEfbFogMaxHeight  = 528u;
inline constexpr uint32_t kEfbFogZ24MaxVal  = 0x00FFFFFFu;

enum class EfbFogCompareOp : uint8_t {
    Never   = 0u,
    Less    = 1u,
    Equal   = 2u,
    LEqual  = 3u,
    Greater = 4u,
    NEqual  = 5u,
    GEqual  = 6u,
    Always  = 7u
};

enum class EfbFogAlphaLogicOp : uint8_t {
    And  = 0u,
    Or   = 1u,
    Xor  = 2u,
    Xnor = 3u
};

enum class EfbFogBlendType : uint8_t {
    None     = 0u,
    Blend    = 1u,
    Logic    = 2u,
    Subtract = 3u
};

enum class EfbFogBlendFactor : uint8_t {
    Zero        = 0u,
    One         = 1u,
    SrcColor    = 2u,
    InvSrcColor = 3u,
    SrcAlpha    = 4u,
    InvSrcAlpha = 5u,
    DstAlpha    = 6u,
    InvDstAlpha = 7u
};

enum class EfbFogMode : uint8_t {
    None      = 0u,
    PerspLin  = 2u,
    PerspExp  = 4u,
    PerspExp2 = 5u,
    OrthoLin  = 10u
};

enum class EfbFogCopyFormat : uint8_t {
    Rgba8 = 0u,
    Yuy2  = 1u
};

struct EfbFogAlphaCompareState {
    EfbFogCompareOp    comp0 = EfbFogCompareOp::Always;
    uint8_t            ref0  = 0u;
    EfbFogAlphaLogicOp op    = EfbFogAlphaLogicOp::And;
    EfbFogCompareOp    comp1 = EfbFogCompareOp::Always;
    uint8_t            ref1  = 0u;
};

struct EfbFogZModeState {
    bool            compare_enable = true;
    EfbFogCompareOp func           = EfbFogCompareOp::LEqual;
    bool            update_enable  = true;
};

struct EfbFogBlendState {
    EfbFogBlendType   type       = EfbFogBlendType::None;
    EfbFogBlendFactor src_factor = EfbFogBlendFactor::SrcAlpha;
    EfbFogBlendFactor dst_factor = EfbFogBlendFactor::InvSrcAlpha;
};

struct EfbFogParams {
    EfbFogMode mode        = EfbFogMode::None;
    float      start_z     = 0.0f;
    float      end_z       = 100.0f;
    float      z_near      = 1.0f;
    float      z_far       = 1000.0f;
    uint32_t   color_rgba8 = 0x000000FFu;
};

struct EfbFogCopyRect {
    uint16_t         src_x  = 0u;
    uint16_t         src_y  = 0u;
    uint16_t         width  = 640u;
    uint16_t         height = 480u;
    EfbFogCopyFormat format = EfbFogCopyFormat::Rgba8;
    bool             clear_efb_after = false;
};

struct EfbFogClearValues {
    uint32_t rgba8 = 0x000000FFu;
    uint32_t z24   = kEfbFogZ24MaxVal;
};

// Backend-neutral UBO coefficients shared identically between Vulkan 1.3 and D3D11
struct EfbFogUniformBlock {
    uint32_t mode_id       = 0u;
    float    coeff_a       = 0.0f;
    float    coeff_b       = 0.0f;
    float    coeff_c       = 0.0f;
    float    color_r       = 0.0f;
    float    color_g       = 0.0f;
    float    color_b       = 0.0f;
    float    color_a       = 1.0f;
};

struct EfbFogBackendParityDesc {
    bool     depth_test_enable  = true;
    bool     depth_write_enable = true;
    uint32_t vk_compare_op      = 3u;
    uint32_t d3d_compare_func   = 4u;
    bool     blend_enable       = false;
    uint32_t vk_blend_op        = 0u;
    uint32_t d3d_blend_op       = 1u;
    uint32_t vk_src_factor      = 6u;
    uint32_t d3d_src_factor     = 5u;
    uint32_t vk_dst_factor      = 7u;
    uint32_t d3d_dst_factor     = 6u;
    bool     parity_verified    = true;
};

class VjGxEfbFogState {
public:
    VjGxEfbFogState() noexcept = default;

    void reset() noexcept;

    void gx_set_alpha_compare(
        EfbFogCompareOp comp0,
        uint8_t ref0,
        EfbFogAlphaLogicOp op,
        EfbFogCompareOp comp1,
        uint8_t ref1
    ) noexcept;

    void gx_set_z_mode(bool compare_enable, EfbFogCompareOp func, bool update_enable) noexcept;
    void gx_set_blend_mode(EfbFogBlendType type, EfbFogBlendFactor src_f, EfbFogBlendFactor dst_f) noexcept;
    void gx_set_fog(
        EfbFogMode mode,
        float start_z,
        float end_z,
        float z_near,
        float z_far,
        uint32_t color_rgba8
    ) noexcept;

    void gx_set_copy_clear(uint32_t rgba8, uint32_t z24) noexcept;
    [[nodiscard]] bool validate_efb_copy_rect(const EfbFogCopyRect& rect) const noexcept;
    [[nodiscard]] uint32_t compute_efb_copy_bytes(const EfbFogCopyRect& rect) const noexcept;

    // Evaluates GX alpha compare against an 8-bit alpha value.
    [[nodiscard]] bool evaluate_alpha_test(uint8_t alpha_val) const noexcept;

    // Evaluates GX fog blend factor f in [0.0f .. 1.0f] at normalized depth z_ndc in [0.0f .. 1.0f].
    [[nodiscard]] float evaluate_fog_factor(float z_ndc) const noexcept;
    [[nodiscard]] EfbFogUniformBlock build_fog_ubo() const noexcept;
    [[nodiscard]] EfbFogBackendParityDesc build_backend_parity() const noexcept;

    // Emits a safe HLSL snippet (strictly zero HLSL reserved keywords like pass/in/out/sample).
    [[nodiscard]] std::string emit_alpha_test_hlsl_expr() const;

    [[nodiscard]] const EfbFogAlphaCompareState& alpha_compare() const noexcept { return alpha_; }
    [[nodiscard]] const EfbFogZModeState& z_mode() const noexcept { return zmode_; }
    [[nodiscard]] const EfbFogBlendState& blend_mode() const noexcept { return blend_; }
    [[nodiscard]] const EfbFogParams& fog_params() const noexcept { return fog_; }
    [[nodiscard]] const EfbFogClearValues& clear_values() const noexcept { return clear_; }

private:
    static bool eval_single_cmp(EfbFogCompareOp op, uint8_t lhs, uint8_t rhs) noexcept;
    static std::string hlsl_cmp_token(EfbFogCompareOp op);

    EfbFogAlphaCompareState alpha_{};
    EfbFogZModeState        zmode_{};
    EfbFogBlendState        blend_{};
    EfbFogParams            fog_{};
    EfbFogClearValues       clear_{};
};

} // namespace vj::gfx

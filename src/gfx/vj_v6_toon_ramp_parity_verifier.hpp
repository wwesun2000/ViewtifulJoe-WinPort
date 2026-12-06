#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace vj {

// Verified GVFJ08 Flipper GX constants (DEC-019 / DEC-020 / DEC-036)
inline constexpr uint32_t kVjV6Stage1ModeToonRamp = 4u;        // GX_TG_SRTG uStage1Mode == 4u
inline constexpr uint32_t kVjV6Env0ReplaceMode    = 0x08FFF8u; // Single-channel texture Replace mode
inline constexpr uint32_t kVjV6ZFuncAlways        = 7u;        // GX_CMP_ALWAYS
inline constexpr uint32_t kVjV6GxSetTexCopySrcVa  = 0x801EA7D4u;
inline constexpr uint32_t kVjV6GxSetTexCopyDstVa  = 0x801EA8A0u;
inline constexpr uint16_t kVjV6ToonRampWidth      = 64u;
inline constexpr uint16_t kVjV6ToonRampHeight     = 16u;

struct VjV6RgbaF32 {
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    float a = 1.0f;
};

struct VjV6ToonRampInput {
    uint32_t stage1_mode = kVjV6Stage1ModeToonRamp;
    std::array<float, 8> xf_light_diffuse{};
    float ramp_v_coord = 0.5f;
};

struct VjV6Env0ReplaceInput {
    uint32_t env0_reg = kVjV6Env0ReplaceMode;
    VjV6RgbaF32 tex_color{0.85f, 0.25f, 0.20f, 1.0f};
    VjV6RgbaF32 ras_color{0.15f, 0.15f, 0.15f, 1.0f};
};

struct VjV6Cmode0ZmodeInput {
    bool color_update = false;
    bool alpha_update = false;
    bool z_enable = true;
    bool z_write = true;
    uint32_t z_func = kVjV6ZFuncAlways;
};

struct VjV6EfbCopyRegion {
    uint32_t anchor_src_va = kVjV6GxSetTexCopySrcVa;
    uint32_t anchor_dst_va = kVjV6GxSetTexCopyDstVa;
    uint16_t src_x = 0u;
    uint16_t src_y = 0u;
    uint16_t src_w = 512u;
    uint16_t src_h = 448u;
    uint16_t efb_w = 512u;
    uint16_t efb_h = 448u;
    bool pre_hud_captured = true;
};

struct VjV6InvariantParityResult {
    bool passed = true;
    float max_channel_error = 0.0f;
    std::string detail;
};

struct VjV6ToonParityReport {
    bool overall_passed = true;
    float overall_max_channel_error = 0.0f;
    VjV6InvariantParityResult toon_ramp_srtg{};
    VjV6InvariantParityResult env0_replace_mode{};
    VjV6InvariantParityResult cmode0_zmode_isolation{};
    VjV6InvariantParityResult pre_hud_efb_copy{};
};

class VjV6ToonRampParityVerifier {
public:
    VjV6ToonRampParityVerifier() noexcept = default;

    // 1) CPU reference for GX_TG_SRTG (uStage1Mode == 4u) 64x16 Toon Ramp lookup from XF 8-light diffuse sum.
    [[nodiscard]] static VjV6RgbaF32 evaluate_toon_ramp_cpu(
        const VjV6ToonRampInput& input,
        const std::array<float, kVjV6ToonRampWidth>& ramp_lut_u
    ) noexcept;

    // 2) CPU reference for env0 == 0x08FFF8 single-channel texture Replace mode (avoids dark material regression).
    [[nodiscard]] static VjV6RgbaF32 evaluate_env0_replace_cpu(const VjV6Env0ReplaceInput& input) noexcept;

    // 3) Evaluates Flipper CMODE0 write-mask & ZMODE GX_ALWAYS depth-clear quad isolation.
    [[nodiscard]] static bool is_depth_clear_quad_isolated(const VjV6Cmode0ZmodeInput& input) noexcept;

    // 4) Validates pre-HUD GXCopyTex (0x801EA7D4 / 0x801EA8A0) EFB region bounds.
    [[nodiscard]] static bool validate_pre_hud_efb_copy(const VjV6EfbCopyRegion& region) noexcept;

    [[nodiscard]] static float max_rgba_error(const VjV6RgbaF32& a, const VjV6RgbaF32& b) noexcept;

    // Runs full D3D11 vs Vulkan 1.3 parity verification across all 4 rendering invariants.
    [[nodiscard]] static VjV6ToonParityReport verify_all_invariants(
        const VjV6ToonRampInput& toon_in,
        const std::array<float, kVjV6ToonRampWidth>& ramp_lut_u,
        const VjV6RgbaF32& d3d11_toon_sample,
        const VjV6RgbaF32& vulkan_toon_sample,
        const VjV6Env0ReplaceInput& env0_in,
        const VjV6RgbaF32& d3d11_env0_sample,
        const VjV6RgbaF32& vulkan_env0_sample,
        const VjV6Cmode0ZmodeInput& d3d11_cmode,
        const VjV6Cmode0ZmodeInput& vulkan_cmode,
        const VjV6EfbCopyRegion& d3d11_efb,
        const VjV6EfbCopyRegion& vulkan_efb,
        float channel_epsilon = 1e-4f
    );
};

} // namespace vj

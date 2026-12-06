#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room NGC True Widescreen Projection Split
// (3D Perspective Expansion vs 2D Centered Ortho) & VFX/FMV Scissor Guard
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct WsGuard* identifiers to coexist cleanly with
// vj_host_common.hpp, vj_vfx_film_overlay.hpp, and ngc_game_adapter.hpp.
// ============================================================================

#include <array>
#include <cstdint>

namespace vj::gfx {

inline constexpr float kWsGuardBaseAspect43 = 4.0f / 3.0f;
inline constexpr float kWsGuardHudWidth     = 640.0f;
inline constexpr float kWsGuardHudHeight    = 480.0f;

enum class WsGuardAspectMode : uint8_t {
    Original43    = 0u,
    Widescreen169 = 1u,
    Ultrawide219  = 2u
};

enum class WsGuardProjectionKind : uint8_t {
    Unknown       = 0u,
    Perspective3D = 1u,
    Ortho2D       = 2u
};

struct WsGuardMtx44 {
    std::array<std::array<float, 4u>, 4u> m{};
};

struct WsGuardRect {
    uint32_t x      = 0u;
    uint32_t y      = 0u;
    uint32_t width  = 640u;
    uint32_t height = 480u;
};

struct WsGuardOrthoBounds {
    float left   = 0.0f;
    float right  = kWsGuardHudWidth;
    float top    = 0.0f;
    float bottom = kWsGuardHudHeight;
    float hud_pixel_aspect_ratio = 1.0f; // Always 1.0f -> zero horizontal stretch
};

struct WsGuardScissorResult {
    WsGuardRect clamped_rect{};
    bool        pillarbox_active = false;
    bool        fmv_locked_43    = false;
};

class VjWidescreenScissorGuard {
public:
    VjWidescreenScissorGuard() noexcept = default;

    void set_aspect_mode(WsGuardAspectMode mode) noexcept { mode_ = mode; }
    [[nodiscard]] WsGuardAspectMode aspect_mode() const noexcept { return mode_; }
    [[nodiscard]] static float target_aspect_ratio(WsGuardAspectMode mode) noexcept;
    [[nodiscard]] static float widescreen_expand_factor(WsGuardAspectMode mode) noexcept;

    // Heuristically classifies a GameCube 4x4 projection matrix (Perspective 3D vs Ortho 2D).
    [[nodiscard]] static WsGuardProjectionKind classify_projection(const WsGuardMtx44& proj) noexcept;

    // Transforms a 4:3 GX projection matrix cleanly:
    //  - 3D Perspective: divides m[0][0] by expand_factor (true Hor+ 3D FOV expansion).
    //  - 2D Ortho: widens symmetric left/right clip bounds around center (zero HUD stretch).
    [[nodiscard]] WsGuardMtx44 adapt_projection(const WsGuardMtx44& src_proj) const noexcept;

    // Computes centered 2D HUD ortho bounds (e.g. [0..640]x[0..480] -> [-106.67..746.67] in 16:9).
    [[nodiscard]] WsGuardOrthoBounds compute_centered_hud_ortho() const noexcept;

    // Computes strict 4:3 centered pillarbox rect for HVQM4 FMVs inside any target resolution.
    [[nodiscard]] static WsGuardRect compute_fmv_43_rect(uint32_t surface_w, uint32_t surface_h) noexcept;

    // Clamps and centers GameCube scissor boxes (640x480 space) into target surface safely.
    [[nodiscard]] WsGuardScissorResult adapt_scissor_box(
        const WsGuardRect& gc_scissor_640x480,
        uint32_t surface_w,
        uint32_t surface_h,
        bool is_fmv_active,
        bool is_2d_vfx_mask
    ) const noexcept;

private:
    WsGuardAspectMode mode_ = WsGuardAspectMode::Widescreen169;
};

} // namespace vj::gfx

#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Mach Speed Crimson Afterimage Trail &
// Zoom Radial Speedline Compositor (4:3 / 16:9 / 21:9 Aspect-Symmetric)
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct MotionTrail* identifiers to coexist cleanly with
// vj_vfx_screentone_pass.hpp and vj_gx_render_coordinator.hpp.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace vj::gfx {

enum class MotionTrailVfxMode : uint8_t {
    Normal    = 0u,
    Slow      = 1u,
    MachSpeed = 2u,
    ZoomIn    = 3u,
    MachZoom  = 4u
};

struct MotionTrailGhostSlot {
    bool     active    = false;
    float    world_x   = 0.0f;
    float    world_y   = 0.0f;
    float    alpha     = 0.0f;
    float    tint_r    = 1.0f;
    float    tint_g    = 0.18f;
    float    tint_b    = 0.12f;
    uint64_t born_tick = 0ull;
};

struct MotionTrailSpeedlineRay {
    float inner_ndc_x = 0.0f;
    float inner_ndc_y = 0.0f;
    float outer_ndc_x = 0.0f;
    float outer_ndc_y = 0.0f;
    float alpha       = 1.0f;
};

struct MotionTrailStats {
    size_t   active_ghost_count = 0u;
    uint64_t ghosts_spawned     = 0ull;
    uint64_t ghosts_expired     = 0ull;
    float    speedline_phase    = 0.0f;
    bool     paused             = false;
};

class VjMotionBlurAfterimage {
public:
    static constexpr size_t kGhostRingCapacity = 8u;
    static constexpr float  kDecayRateNormal   = 0.14f;
    static constexpr float  kDecayRateSlow     = 0.04f;

    VjMotionBlurAfterimage() noexcept = default;

    void reset() noexcept;
    void set_paused(bool paused) noexcept { paused_ = paused; }
    [[nodiscard]] bool is_paused() const noexcept { return paused_; }

    // Steps ghost decay, optional Mach Speed crimson ghost emission, and speedline phase.
    void step_frame(
        MotionTrailVfxMode mode,
        float actor_x,
        float actor_y
    ) noexcept;

    // Returns active ghosts ordered oldest -> newest.
    [[nodiscard]] std::vector<MotionTrailGhostSlot> active_ghosts() const;

    // Generates aspect-compensated radial comic speedlines for ZoomIn / MachZoom.
    [[nodiscard]] std::vector<MotionTrailSpeedlineRay> build_zoom_speedlines(
        MotionTrailVfxMode mode,
        uint32_t viewport_w,
        uint32_t viewport_h,
        uint32_t ray_count = 16u
    ) const;

    [[nodiscard]] MotionTrailStats stats() const noexcept;

private:
    void spawn_crimson_ghost(float actor_x, float actor_y) noexcept;

    std::array<MotionTrailGhostSlot, kGhostRingCapacity> ring_{};
    size_t   write_head_      = 0u;
    uint64_t tick_            = 0ull;
    uint64_t ghosts_spawned_  = 0ull;
    uint64_t ghosts_expired_  = 0ull;
    float    speedline_phase_ = 0.0f;
    bool     paused_          = false;
};

} // namespace vj::gfx

#pragma once

// ============================================================================
// Viewtiful Joe WinPort — HUD Hearts, Take-2, VFX Film Strip & Multi-Bar Boss Meter
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct HudMeter* identifiers to coexist cleanly with
// vj_decomp_vfx_combat_sim.hpp and vj_host_common.hpp.
// ============================================================================

#include <cstdint>
#include <string_view>

namespace vj::decompiled {

enum class HudMeterAspect : uint8_t {
    Aspect4x3  = 0u,
    Aspect16x9 = 1u,
    Aspect21x9 = 2u
};

enum class HudMeterBossBarColor : uint8_t {
    None   = 0u,
    Red    = 1u, // Final bar (bar 0)
    Orange = 2u, // Bar 1
    Yellow = 3u, // Bar 2
    Green  = 4u, // Bar 3
    Blue   = 5u  // Topmost bar (bar 4+)
};

struct HudMeterAnchorRect {
    float x      = 0.0f;
    float y      = 0.0f;
    float width  = 0.0f;
    float height = 0.0f;
};

struct HudMeterPlayerState {
    uint32_t current_hearts = 5u;
    uint32_t max_hearts     = 10u;
    uint32_t armor_hearts   = 0u;
    uint32_t take2_icons    = 2u;
    uint32_t v_points       = 0u;
};

struct HudMeterVfxStripState {
    float    gauge_percent     = 100.0f; // [0.0 .. 100.0]
    bool     burned_out        = false;
    bool     burnout_flash_on  = false;
    float    reel_scroll_phase = 0.0f;
};

struct HudMeterBossBarState {
    bool                 visible               = false;
    float                current_hp            = 0.0f;
    float                max_hp                = 500.0f;
    float                hp_per_bar            = 100.0f;
    uint32_t             bars_remaining        = 0u;
    float                active_bar_fill_ratio = 0.0f; // [0.0 .. 1.0]
    HudMeterBossBarColor active_bar_color      = HudMeterBossBarColor::None;
    HudMeterBossBarColor underlay_bar_color    = HudMeterBossBarColor::None;
};

struct HudMeterLayoutSnapshot {
    HudMeterAspect        aspect       = HudMeterAspect::Aspect16x9;
    float                 target_w     = 1280.0f;
    float                 target_h     = 720.0f;
    float                 safe_margin_x = 0.0f;
    float                 safe_margin_y = 0.0f;
    HudMeterAnchorRect    hearts_rect{};
    HudMeterAnchorRect    vfx_strip_rect{};
    HudMeterAnchorRect    take2_rect{};
    HudMeterAnchorRect    boss_bar_rect{};
    HudMeterAnchorRect    vpoints_rect{};
    HudMeterPlayerState   player{};
    HudMeterVfxStripState vfx_strip{};
    HudMeterBossBarState  boss_bar{};
};

class VjDecompHudMeterModel {
public:
    VjDecompHudMeterModel() noexcept = default;

    void reset() noexcept;

    void set_player_vitals(
        uint32_t current_hearts,
        uint32_t max_hearts,
        uint32_t armor_hearts,
        uint32_t take2_icons,
        uint32_t v_points
    ) noexcept;

    // Applies heart damage (consumes armor first, then hearts, triggers Take-2 if depleted).
    bool apply_player_hit(uint32_t heart_damage) noexcept;

    void set_vfx_gauge(float gauge_percent, bool burned_out) noexcept;
    void set_boss_meter(bool visible, float current_hp, float max_hp, float hp_per_bar = 100.0f) noexcept;

    // Advances deterministic HUD frame (burnout flash cadence & VFX film-reel scroll).
    void step_frame(bool vfx_active) noexcept;

    [[nodiscard]] HudMeterLayoutSnapshot compute_layout(
        HudMeterAspect aspect,
        float target_w,
        float target_h
    ) const noexcept;

    [[nodiscard]] const HudMeterPlayerState& player_state() const noexcept { return player_; }
    [[nodiscard]] const HudMeterVfxStripState& vfx_strip_state() const noexcept { return vfx_strip_; }
    [[nodiscard]] const HudMeterBossBarState& boss_bar_state() const noexcept { return boss_bar_; }

    [[nodiscard]] static HudMeterBossBarColor color_for_bar_index(uint32_t bar_index) noexcept;
    [[nodiscard]] static std::string_view boss_color_to_string(HudMeterBossBarColor color) noexcept;

private:
    void recompute_boss_cascade() noexcept;

    uint64_t              frame_index_ = 0ull;
    HudMeterPlayerState   player_{};
    HudMeterVfxStripState vfx_strip_{};
    HudMeterBossBarState  boss_bar_{};
};

} // namespace vj::decompiled

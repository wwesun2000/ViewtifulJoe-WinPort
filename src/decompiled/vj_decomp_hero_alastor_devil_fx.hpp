#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Alastor Devil Trigger Vortex, Air Raid / Round Trip
// Sword Projectile & Stinger Lightning Trail Physics
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct AlastorFx* identifiers to coexist cleanly with
// vj_decomp_hero_variants.hpp, vj_decomp_vfx_combat_sim.hpp, and
// vj_decomp_player_combat_moves.hpp.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <vector>

#include "decompiled/vj_decomp_hero_variants.hpp"
#include "decompiled/vj_decomp_player_combat_moves.hpp"
#include "decompiled/vj_decomp_vfx_combat_sim.hpp"

namespace vj::decompiled {

enum class AlastorFxSwordState : uint8_t {
    InHand    = 0u,
    Outbound  = 1u,
    Spinning  = 2u,
    Recalling = 3u
};

struct AlastorFxConfig {
    float    sword_outbound_speed      = 1.5f;
    float    sword_recall_speed        = 2.25f;
    float    sword_catch_radius        = 1.25f;
    float    sword_spin_radius         = 3.0f;
    uint16_t sword_spin_duration       = 24u;
    uint16_t sword_tick_interval       = 6u;
    int32_t  sword_tick_damage         = 14;
    float    vortex_radius             = 4.5f;
    uint16_t vortex_tick_interval      = 6u;
    int32_t  vortex_tick_damage        = 18;
    float    stinger_trail_half_height = 1.5f;
    int32_t  stinger_base_damage       = 36;
    float    slow_duration_decay       = 0.50f; // Slow doubles effective vortex/spin uptime
    float    slow_lightning_mult       = 1.25f;
    float    zoom_lightning_mult       = 1.75f;
};

struct AlastorFxTarget {
    uint32_t entity_id = 0u;
    float    pos_x     = 0.0f;
    float    pos_y     = 0.0f;
    int32_t  hp        = 150;
    bool     active    = true;
};

struct AlastorFxStepResult {
    uint64_t frame_index             = 0ull;
    AlastorFxSwordState sword_state  = AlastorFxSwordState::InHand;
    bool     vortex_active           = false;
    uint32_t vortex_ticks_this_frame = 0u;
    uint32_t sword_ticks_this_frame  = 0u;
    int32_t  damage_dealt_this_frame = 0;
    bool     sword_caught_this_frame = false;
    float    lightning_multiplier    = 1.0f;
};

struct AlastorFxSnapshot {
    HeroVarId           hero_id             = HeroVarId::Alastor;
    AlastorFxSwordState sword_state         = AlastorFxSwordState::InHand;
    float               sword_x             = 0.0f;
    float               sword_y             = 0.0f;
    bool                vortex_active       = false;
    float               vortex_frames_left  = 0.0f;
    uint64_t            total_frames        = 0ull;
    uint32_t            total_vortex_ticks  = 0u;
    uint32_t            total_sword_ticks   = 0u;
    uint32_t            total_sword_recalls = 0u;
    int64_t             total_damage_dealt  = 0ll;
};

class VjDecompHeroAlastorDevilFx {
public:
    VjDecompHeroAlastorDevilFx() noexcept = default;
    explicit VjDecompHeroAlastorDevilFx(const AlastorFxConfig& config) noexcept;

    void reset() noexcept;
    void set_config(const AlastorFxConfig& config) noexcept { config_ = config; }
    [[nodiscard]] const AlastorFxConfig& config() const noexcept { return config_; }

    void set_alastor_position(float x, float y) noexcept;

    // Launches Round Trip / Air Raid spinning sword projectile.
    bool launch_round_trip(float dir_x, float max_range = 9.0f) noexcept;

    // Immediately initiates sword recall back to Alastor's current position.
    bool trigger_sword_recall() noexcept;

    // Activates Devil Trigger Vortex AoE around a center point.
    bool activate_devil_vortex(float center_x, float center_y, uint16_t duration_frames = 30u) noexcept;

    // Executes Stinger dash with lightning trail multiplier across [start_x, end_x].
    int32_t execute_stinger_trail(
        float start_x,
        float end_x,
        float y,
        VfxMode vfx_mode,
        std::vector<AlastorFxTarget>& targets
    ) noexcept;

    // Computes lightning trail & Devil Trigger synergy multiplier for the active VFX mode.
    [[nodiscard]] float lightning_multiplier_for_mode(VfxMode vfx_mode) const noexcept;

    // Steps Round Trip sword & Devil Vortex by 1 frame (60 Hz).
    AlastorFxStepResult step_frame(VfxMode vfx_mode, std::vector<AlastorFxTarget>& targets) noexcept;

    [[nodiscard]] AlastorFxSnapshot snapshot() const noexcept;

private:
    [[nodiscard]] static bool is_slow_mode(VfxMode mode) noexcept;
    [[nodiscard]] static bool is_zoom_mode(VfxMode mode) noexcept;
    int32_t apply_aoe_tick(
        float cx,
        float cy,
        float radius,
        int32_t damage,
        bool pull_inward,
        std::vector<AlastorFxTarget>& targets
    ) noexcept;

    AlastorFxConfig     config_{};
    float               alastor_x_          = 0.0f;
    float               alastor_y_          = 0.0f;
    AlastorFxSwordState sword_state_        = AlastorFxSwordState::InHand;
    float               sword_x_            = 0.0f;
    float               sword_y_            = 0.0f;
    float               sword_dir_x_        = 1.0f;
    float               sword_target_x_     = 0.0f;
    float               sword_spin_left_    = 0.0f;
    uint16_t            sword_tick_accum_   = 0u;
    bool                vortex_active_      = false;
    float               vortex_x_           = 0.0f;
    float               vortex_y_           = 0.0f;
    float               vortex_frames_left_ = 0.0f;
    uint16_t            vortex_tick_accum_  = 0u;
    uint64_t            total_frames_       = 0ull;
    uint32_t            total_vortex_ticks_ = 0u;
    uint32_t            total_sword_ticks_  = 0u;
    uint32_t            total_sword_recalls_ = 0u;
    int64_t             total_damage_dealt_ = 0ll;
};

} // namespace vj::decompiled

#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Hero Deep Dive:
//   Captain Blue Lightning Trap, Homing Thunder Orbs & Mach-Hover Engine
// Standalone C++20, zero <windows.h> dependency, MSVC /W4 clean.
// Uses distinct CapBlue* identifiers to coexist cleanly with
// vj_decomp_hero_variants.hpp and vj_decomp_vfx_combat_sim.hpp.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "decompiled/vj_decomp_hero_variants.hpp"
#include "decompiled/vj_decomp_vfx_combat_sim.hpp"

namespace vj::decompiled {

struct CapBlueHoverConfig {
    float    max_hover_altitude      = 4.5f;
    float    min_hover_altitude      = 0.5f;
    float    gravity_per_frame       = 0.12f;
    float    hover_vfx_drain_frame   = 0.35f;
    float    vfx_regen_per_frame     = 0.50f;
    float    burnout_regen_per_frame = 0.28f;
    float    burnout_recovery_ratio  = 0.35f;
    uint32_t burnout_lockout_frames  = 45u;
    float    thunder_orb_cost        = 12.0f;
    float    shock_trap_cost         = 18.0f;
    float    chain_radius            = 5.0f;
    uint32_t max_chain_targets       = 4u;
    uint32_t base_stun_frames        = 90u;
    float    chain_damage_falloff    = 0.85f;
};

struct CapBlueEnemyTarget {
    uint32_t enemy_id    = 0u;
    float    pos_x       = 0.0f;
    float    pos_y       = 0.0f;
    int32_t  hp          = 100;
    uint32_t stun_frames = 0u;
    bool     alive       = true;
};

struct CapBlueThunderOrb {
    uint32_t orb_id           = 0u;
    uint32_t target_enemy_id  = 0u;
    float    pos_x            = 0.0f;
    float    pos_y            = 0.0f;
    float    speed_per_frame  = 0.45f;
    int32_t  base_damage      = 24;
    uint32_t ttl_frames       = 120u;
    bool     active           = false;
};

struct CapBlueShockTrap {
    uint32_t trap_id          = 0u;
    float    pos_x            = 0.0f;
    float    pos_y            = 0.0f;
    float    trigger_radius   = 2.5f;
    int32_t  base_damage      = 30;
    uint32_t lifetime_frames  = 240u;
    bool     armed            = false;
};

struct CapBlueStepInput {
    bool  airborne            = false;
    bool  hold_mach_hover     = false;
    bool  trigger_thunder_orb = false;
    bool  trigger_shock_trap  = false;
    float hero_pos_x          = 0.0f;
    float desired_altitude    = 3.0f;
};

struct CapBlueStepResult {
    uint64_t frame_index             = 0ull;
    float    altitude                = 0.0f;
    float    vertical_velocity       = 0.0f;
    bool     hovering                = false;
    bool     grounded                = true;
    float    vfx_gauge               = 100.0f;
    bool     burned_out              = false;
    bool     burnout_drop_triggered  = false;
    bool     burnout_recovered       = false;
    uint32_t orbs_spawned            = 0u;
    uint32_t orbs_detonated          = 0u;
    uint32_t traps_armed             = 0u;
    uint32_t traps_triggered         = 0u;
    uint32_t last_chain_count        = 0u;
    int32_t  total_lightning_damage  = 0;
};

class VjDecompHeroCaptainBlueFx {
public:
    static constexpr size_t kMaxActiveOrbs  = 8u;
    static constexpr size_t kMaxActiveTraps = 4u;

    VjDecompHeroCaptainBlueFx() noexcept = default;
    explicit VjDecompHeroCaptainBlueFx(const CapBlueHoverConfig& cfg) noexcept;

    void reset() noexcept;
    void set_vfx_capacity(float capacity) noexcept;
    void force_vfx_gauge(float value) noexcept;
    void set_altitude(float altitude) noexcept;

    // Steps one 60Hz combat frame: Mach-Hover, Burnout drop/recovery, homing orbs, shock traps.
    [[nodiscard]] CapBlueStepResult step_frame(
        const CapBlueStepInput& input,
        std::vector<CapBlueEnemyTarget>& enemies
    ) noexcept;

    [[nodiscard]] const CapBlueHoverConfig& config() const noexcept { return cfg_; }
    [[nodiscard]] float altitude() const noexcept { return altitude_; }
    [[nodiscard]] float vfx_gauge() const noexcept { return vfx_gauge_; }
    [[nodiscard]] float vfx_capacity() const noexcept { return vfx_capacity_; }
    [[nodiscard]] bool is_hovering() const noexcept { return hovering_; }
    [[nodiscard]] bool is_burned_out() const noexcept { return burned_out_; }
    [[nodiscard]] uint32_t burnout_frames_remaining() const noexcept { return burnout_frames_; }
    [[nodiscard]] uint32_t active_orb_count() const noexcept;
    [[nodiscard]] uint32_t active_trap_count() const noexcept;
    [[nodiscard]] uint32_t max_recorded_chain() const noexcept { return max_chain_recorded_; }

private:
    void trigger_burnout() noexcept;
    uint32_t resolve_shock_chain(
        float origin_x,
        float origin_y,
        int32_t base_damage,
        std::vector<CapBlueEnemyTarget>& enemies,
        int32_t& out_total_damage
    ) noexcept;

    CapBlueHoverConfig cfg_{};
    float              vfx_capacity_       = 100.0f;
    float              vfx_gauge_          = 100.0f;
    float              altitude_           = 0.0f;
    float              vel_y_              = 0.0f;
    bool               hovering_           = false;
    bool               burned_out_         = false;
    uint32_t           burnout_frames_     = 0u;
    uint64_t           frame_index_        = 0ull;
    uint32_t           next_entity_id_     = 1u;
    uint32_t           max_chain_recorded_ = 0u;

    std::array<CapBlueThunderOrb, kMaxActiveOrbs>  orbs_{};
    std::array<CapBlueShockTrap, kMaxActiveTraps>  traps_{};
};

} // namespace vj::decompiled

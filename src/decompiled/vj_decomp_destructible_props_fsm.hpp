#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Movieland Destructible Props, Shocking Pink Chains
// & Bomb Physics FSM
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct PropFsm* identifiers to coexist cleanly with
// vj_decomp_collision_solver.hpp and vj_decomp_vfx_combat_sim.hpp.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <vector>

#include "decompiled/vj_decomp_collision_solver.hpp"
#include "decompiled/vj_decomp_vfx_combat_sim.hpp"

namespace vj::decompiled {

enum class PropFsmKind : uint8_t {
    ExplosiveBarrel  = 0u,
    ShockingPinkBomb = 1u,
    FlyingCar        = 2u,
    FireHydrant      = 3u,
    CatapultSwitch   = 4u
};

enum class PropFsmState : uint8_t {
    Intact     = 0u,
    Armed      = 1u, // Fuse burning (Shocking Pink or ignited barrel)
    Launched   = 2u, // Ballistic flight (Mach Speed car/hydrant)
    Activated  = 3u, // Latched switch (CatapultSwitch)
    Detonated  = 4u,
    Destroyed  = 5u
};

struct PropFsmConfig {
    float slow_fuse_rate_scale       = 0.25f; // Slow prolongs fuse 4x
    float zoom_blast_radius_scale    = 2.0f;  // Zoom doubles blast radius
    float zoom_blast_damage_scale    = 1.75f;
    float mach_launch_speed_x        = 18.0f;
    float mach_launch_speed_y        = 8.5f;
    float gravity_per_frame          = 0.45f;
    float floor_y                    = 0.0f;
    uint32_t max_chain_depth         = 8u;
};

struct PropFsmEntity {
    uint32_t     prop_id          = 0u;
    PropFsmKind  kind             = PropFsmKind::ExplosiveBarrel;
    PropFsmState state            = PropFsmState::Intact;
    float        pos_x            = 0.0f;
    float        pos_y            = 0.0f;
    float        pos_z            = 0.0f;
    float        vel_x            = 0.0f;
    float        vel_y            = 0.0f;
    float        half_extent      = 1.0f;
    int32_t      hp               = 40;
    float        fuse_frames_left = 0.0f;
    float        base_blast_radius = 4.0f;
    int32_t      base_blast_damage = 50;
    uint32_t     chain_depth      = 0u;
    bool         switch_triggered = false;
};

struct PropFsmDetonationEvent {
    uint32_t source_prop_id    = 0u;
    PropFsmKind source_kind    = PropFsmKind::ExplosiveBarrel;
    float    origin_x          = 0.0f;
    float    origin_y          = 0.0f;
    float    effective_radius  = 0.0f;
    int32_t  effective_damage  = 0;
    uint32_t chain_depth       = 0u;
    uint32_t props_chained     = 0u;
    uint32_t switches_toggled  = 0u;
    uint32_t actors_hit        = 0u;
};

struct PropFsmStepSummary {
    uint64_t                            frame_index          = 0ull;
    VfxMode                             vfx_mode             = VfxMode::Normal;
    uint32_t                            detonations_count    = 0u;
    uint32_t                            max_chain_reached    = 0u;
    uint32_t                            launched_impacts     = 0u;
    uint32_t                            switches_activated   = 0u;
    std::vector<PropFsmDetonationEvent> detonation_events{};
};

class VjDecompDestructiblePropsFsm {
public:
    VjDecompDestructiblePropsFsm() = default;
    explicit VjDecompDestructiblePropsFsm(const PropFsmConfig& config);

    void reset();
    void set_config(const PropFsmConfig& config) noexcept { config_ = config; }
    [[nodiscard]] const PropFsmConfig& config() const noexcept { return config_; }

    bool spawn_barrel(uint32_t prop_id, float x, float y, float z = 0.0f, float blast_radius = 4.5f, int32_t damage = 60);
    bool spawn_shocking_pink(uint32_t prop_id, float x, float y, float z = 0.0f, float fuse_frames = 60.0f, float blast_radius = 5.0f, int32_t damage = 80);
    bool spawn_launchable_prop(uint32_t prop_id, PropFsmKind kind, float x, float y, float z = 0.0f);
    bool spawn_catapult_switch(uint32_t prop_id, float x, float y, float z = 0.0f);

    // Applies a player strike to a prop (damaging barrels, igniting fuses, launching cars/hydrants under Mach Speed, or toggling switches).
    bool strike_prop(uint32_t prop_id, int32_t damage, VfxMode vfx_mode, float dir_x = 1.0f) noexcept;

    // Steps all props by 1 frame (60 Hz) under the active VFX mode, resolving fuses, ballistics, and chain detonations.
    PropFsmStepSummary step_frame(VfxMode vfx_mode, const std::vector<ColSolveBoxEntity>& external_targets = {});

    [[nodiscard]] const PropFsmEntity* find_prop(uint32_t prop_id) const noexcept;
    [[nodiscard]] static ColSolveAabb bounds_for_prop(const PropFsmEntity& prop) noexcept;
    [[nodiscard]] size_t active_prop_count() const noexcept;
    [[nodiscard]] uint64_t total_detonations() const noexcept { return total_detonations_; }
    [[nodiscard]] uint32_t total_chain_reactions() const noexcept { return total_chain_reactions_; }
    [[nodiscard]] uint32_t total_switches_activated() const noexcept { return total_switches_activated_; }

private:
    PropFsmEntity* find_prop_mut(uint32_t prop_id) noexcept;
    [[nodiscard]] static bool is_slow_mode(VfxMode mode) noexcept;
    [[nodiscard]] static bool is_zoom_mode(VfxMode mode) noexcept;
    [[nodiscard]] static bool is_mach_mode(VfxMode mode) noexcept;
    [[nodiscard]] static bool aabb_overlap_25d(const ColSolveAabb& a, const ColSolveAabb& b) noexcept;
    void resolve_detonation_queue(
        std::vector<uint32_t>& queue,
        VfxMode vfx_mode,
        const std::vector<ColSolveBoxEntity>& external_targets,
        PropFsmStepSummary& summary
    );

    PropFsmConfig              config_{};
    std::vector<PropFsmEntity> props_{};
    uint64_t                   frame_index_              = 0ull;
    uint64_t                   total_detonations_        = 0ull;
    uint32_t                   total_chain_reactions_    = 0u;
    uint32_t                   total_switches_activated_ = 0u;
};

} // namespace vj::decompiled

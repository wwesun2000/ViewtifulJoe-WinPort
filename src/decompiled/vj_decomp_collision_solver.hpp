#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room 2.5D Z-Lane Swept AABB Collision Solver,
// Slow-Punch Projectile Reflection & Hit-Stop Freeze Frame Engine
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct ColSolve* identifiers to coexist cleanly with
// vj_decomp_math_mtx.hpp and vj_decomp_vfx_combat_sim.hpp.
// ============================================================================

#include <cstdint>
#include <vector>

namespace vj::decompiled {

enum class ColSolveFaction : uint8_t {
    Neutral = 0u,
    Hero    = 1u,
    Enemy   = 2u
};

struct ColSolveAabb {
    float lo_x = 0.0f;
    float hi_x = 0.0f;
    float lo_y = 0.0f;
    float hi_y = 0.0f;
    float lo_z = -1.0f;
    float hi_z = 1.0f;
};

struct ColSolveBoxEntity {
    uint32_t        entity_id = 0u;
    ColSolveFaction faction   = ColSolveFaction::Neutral;
    ColSolveAabb    bounds{};
    bool            active    = true;
};

struct ColSolveProjectile {
    uint32_t        proj_id        = 0u;
    ColSolveFaction owner          = ColSolveFaction::Enemy;
    float           pos_x          = 0.0f;
    float           pos_y          = 0.0f;
    float           pos_z          = 0.0f;
    float           vel_x          = 0.0f;
    float           vel_y          = 0.0f;
    float           half_extent    = 0.5f;
    int32_t         damage         = 10;
    bool            reflected      = false;
    bool            active         = true;
};

struct ColSolvePlatform {
    float lo_x    = -100.0f;
    float hi_x    = 100.0f;
    float top_y   = 0.0f;
    bool  one_way = false;
};

struct ColSolveSweepHit {
    bool     hit       = false;
    uint32_t entity_id = 0u;
    float    toi       = 1.0f; // Time of impact in [0.0f .. 1.0f]
};

struct ColSolvePlatformSnap {
    bool  landed  = false;
    float snapped_y = 0.0f;
};

class VjDecompCollisionSolver {
public:
    VjDecompCollisionSolver() noexcept = default;

    void reset() noexcept;

    // ---- Static 2.5D AABB Overlap & Swept Segment Tests ----
    [[nodiscard]] static bool overlaps_aabb_25d(const ColSolveAabb& a, const ColSolveAabb& b) noexcept;

    // Swept AABB test preventing high-speed projectile/strike tunneling across [0..1] dt.
    [[nodiscard]] static ColSolveSweepHit sweep_aabb_against_target(
        const ColSolveAabb& moving_box,
        float dx,
        float dy,
        const ColSolveAabb& target_box,
        uint32_t target_id
    ) noexcept;

    // Finds all overlapping target entities sorted deterministically by ascending X distance, then entity_id.
    [[nodiscard]] static std::vector<uint32_t> query_overlapping_targets(
        const ColSolveAabb& hitbox,
        ColSolveFaction attacker_faction,
        const std::vector<ColSolveBoxEntity>& hurtboxes
    );

    // ---- Slow-Punch Projectile Deflection (Ownership Flip + Velocity & Damage Amplification) ----
    bool try_reflect_projectile(
        ColSolveProjectile& proj,
        const ColSolveAabb& hero_punch_box,
        bool slow_active,
        bool zoom_active
    ) noexcept;

    // ---- Stage Floor & One-Way Platform Snap ----
    [[nodiscard]] static ColSolvePlatformSnap resolve_platform_snap(
        float x,
        float prev_foot_y,
        float next_foot_y,
        float vel_y,
        const std::vector<ColSolvePlatform>& platforms
    ) noexcept;

    // ---- Hit-Stop Freeze Frames ----
    void trigger_hitstop(uint32_t frames) noexcept;
    bool step_hitstop_frame() noexcept; // Returns true while frozen in hit-stop
    [[nodiscard]] bool is_in_hitstop() const noexcept { return hitstop_frames_left_ > 0u; }
    [[nodiscard]] uint32_t hitstop_frames_left() const noexcept { return hitstop_frames_left_; }
    [[nodiscard]] uint64_t total_reflections() const noexcept { return total_reflections_; }

private:
    uint32_t hitstop_frames_left_ = 0u;
    uint64_t total_reflections_   = 0ull;
};

} // namespace vj::decompiled

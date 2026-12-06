#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room VFX Gauge Economy, Burnout Demorph
// Penalty & Exponential Stylish V-Point Multiplier Engine
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct VfxEcon* identifiers to coexist cleanly with
// vj_decomp_vfx_combat_sim.hpp and vj_decomp_shop_progression.hpp.
// ============================================================================

#include <cstdint>
#include <string_view>

namespace vj::decompiled {

enum class VfxEconStylishRank : uint8_t {
    None      = 0u,
    Good      = 1u, // "GOOD!"
    Cool      = 2u, // "COOL!"
    Awesome   = 3u, // "AWESOME!"
    Viewtiful = 4u  // "VIEWTIFUL!"
};

struct VfxEconPowerFlags {
    bool slow_active       = false;
    bool mach_speed_active = false;
    bool zoom_active       = false;
};

struct VfxEconConfig {
    float max_gauge             = 100.0f;
    float drain_slow_per_sec    = 14.0f;
    float drain_mach_per_sec    = 12.0f;
    float drain_zoom_per_sec    = 10.0f;
    float combo_stack_penalty   = 1.25f; // Applied when 2+ VFX powers stack (e.g. Slow+Zoom)
    float recharge_per_sec      = 18.0f;
    float burnout_recharge_sec  = 11.0f; // Slower recharge while demorphed as human Joe
    float burnout_recovery_frac = 0.50f; // Must recover to 50% gauge before re-henshin
    float v_film_refill_amount  = 25.0f;
};

struct VfxEconComboPayout {
    uint32_t           chain_hits      = 0u;
    VfxEconStylishRank rank            = VfxEconStylishRank::None;
    uint32_t           multiplier      = 1u;
    uint32_t           v_points_earned = 0u;
};

struct VfxEconSnapshot {
    float              gauge               = 100.0f;
    float              max_gauge           = 100.0f;
    bool               henshin_active      = true;
    bool               burnout_active      = false;
    uint32_t           burnout_count       = 0u;
    uint32_t           active_combo_hits   = 0u;
    uint32_t           pending_base_points = 0u;
    VfxEconStylishRank current_rank        = VfxEconStylishRank::None;
    uint64_t           total_v_points      = 0ull;
    float              last_drain_rate     = 0.0f;
};

class VjDecompVfxEconomy {
public:
    VjDecompVfxEconomy() noexcept = default;

    void reset(const VfxEconConfig& cfg = VfxEconConfig{}) noexcept;

    // Computes instantaneous drain rate (gauge units/sec) for active VFX combination.
    [[nodiscard]] float compute_drain_rate(const VfxEconPowerFlags& powers) const noexcept;

    // Advances VFX gauge by delta_sec; triggers Burnout & forced human-Joe demorph at 0.0f.
    VfxEconSnapshot step_seconds(float delta_sec, const VfxEconPowerFlags& powers) noexcept;

    // Collects a V-Film pickup; refills gauge up to max_gauge and clears Burnout if threshold reached.
    void collect_v_film(uint32_t film_count = 1u) noexcept;

    // Registers a combat hit into the active Stylish combo chain.
    void register_combo_hit(uint32_t base_v_points, bool vfx_enhanced) noexcept;

    // Cashes out the current Stylish combo chain into total_v_points using exponential rank multiplier.
    VfxEconComboPayout cash_out_combo() noexcept;

    [[nodiscard]] static VfxEconStylishRank rank_for_hits(uint32_t chain_hits) noexcept;
    [[nodiscard]] static uint32_t multiplier_for_rank(VfxEconStylishRank rank) noexcept;
    [[nodiscard]] static std::string_view label_for_rank(VfxEconStylishRank rank) noexcept;
    [[nodiscard]] VfxEconSnapshot snapshot() const noexcept;

private:
    VfxEconConfig cfg_{};
    float         gauge_               = 100.0f;
    bool          henshin_active_      = true;
    bool          burnout_active_      = false;
    uint32_t      burnout_count_       = 0u;
    uint32_t      active_combo_hits_   = 0u;
    uint32_t      pending_base_points_ = 0u;
    uint64_t      total_v_points_      = 0ull;
    float         last_drain_rate_     = 0.0f;
};

} // namespace vj::decompiled

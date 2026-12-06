#include "vj_decomp_vfx_economy.hpp"

#include <algorithm>

namespace vj::decompiled {

void VjDecompVfxEconomy::reset(const VfxEconConfig& cfg) noexcept {
    cfg_                 = cfg;
    gauge_               = cfg_.max_gauge;
    henshin_active_      = true;
    burnout_active_      = false;
    burnout_count_       = 0u;
    active_combo_hits_   = 0u;
    pending_base_points_ = 0u;
    total_v_points_      = 0ull;
    last_drain_rate_     = 0.0f;
}

float VjDecompVfxEconomy::compute_drain_rate(const VfxEconPowerFlags& powers) const noexcept {
    if (burnout_active_ || !henshin_active_) {
        return 0.0f;
    }

    float rate     = 0.0f;
    uint32_t count = 0u;
    if (powers.slow_active) {
        rate += cfg_.drain_slow_per_sec;
        ++count;
    }
    if (powers.mach_speed_active) {
        rate += cfg_.drain_mach_per_sec;
        ++count;
    }
    if (powers.zoom_active) {
        rate += cfg_.drain_zoom_per_sec;
        ++count;
    }
    if (count >= 2u) {
        rate *= cfg_.combo_stack_penalty;
    }
    return rate;
}

VfxEconSnapshot VjDecompVfxEconomy::step_seconds(float delta_sec, const VfxEconPowerFlags& powers) noexcept {
    const float dt = (delta_sec > 0.0f) ? delta_sec : 0.0f;
    const float drain = compute_drain_rate(powers);
    last_drain_rate_  = drain;

    if (drain > 0.0f) {
        gauge_ -= drain * dt;
        if (gauge_ <= 0.0f) {
            gauge_          = 0.0f;
            burnout_active_ = true;
            henshin_active_ = false; // Forced demorph back to human Joe
            ++burnout_count_;
            // Burnout drops any uncaught active combo chain
            active_combo_hits_   = 0u;
            pending_base_points_ = 0u;
        }
    } else {
        const float rec_rate = burnout_active_ ? cfg_.burnout_recharge_sec : cfg_.recharge_per_sec;
        gauge_ = std::min<float>(cfg_.max_gauge, gauge_ + rec_rate * dt);
        if (burnout_active_ && gauge_ >= (cfg_.max_gauge * cfg_.burnout_recovery_frac)) {
            burnout_active_ = false;
            henshin_active_ = true; // Re-henshin enabled once threshold is reached
        }
    }

    return snapshot();
}

void VjDecompVfxEconomy::collect_v_film(uint32_t film_count) noexcept {
    if (film_count == 0u) {
        return;
    }
    const float add = cfg_.v_film_refill_amount * static_cast<float>(film_count);
    gauge_ = std::min<float>(cfg_.max_gauge, gauge_ + add);
    if (burnout_active_ && gauge_ >= (cfg_.max_gauge * cfg_.burnout_recovery_frac)) {
        burnout_active_ = false;
        henshin_active_ = true;
    }
}

void VjDecompVfxEconomy::register_combo_hit(uint32_t base_v_points, bool vfx_enhanced) noexcept {
    if (burnout_active_) {
        return;
    }
    ++active_combo_hits_;
    pending_base_points_ += vfx_enhanced ? (base_v_points * 2u) : base_v_points;
}

VfxEconStylishRank VjDecompVfxEconomy::rank_for_hits(uint32_t chain_hits) noexcept {
    if (chain_hits >= 12u) return VfxEconStylishRank::Viewtiful;
    if (chain_hits >= 7u)  return VfxEconStylishRank::Awesome;
    if (chain_hits >= 4u)  return VfxEconStylishRank::Cool;
    if (chain_hits >= 2u)  return VfxEconStylishRank::Good;
    return VfxEconStylishRank::None;
}

uint32_t VjDecompVfxEconomy::multiplier_for_rank(VfxEconStylishRank rank) noexcept {
    switch (rank) {
        case VfxEconStylishRank::Good:      return 2u;
        case VfxEconStylishRank::Cool:      return 4u;
        case VfxEconStylishRank::Awesome:   return 8u;
        case VfxEconStylishRank::Viewtiful: return 16u;
        case VfxEconStylishRank::None:
        default:                            return 1u;
    }
}

std::string_view VjDecompVfxEconomy::label_for_rank(VfxEconStylishRank rank) noexcept {
    switch (rank) {
        case VfxEconStylishRank::Good:      return "GOOD!";
        case VfxEconStylishRank::Cool:      return "COOL!";
        case VfxEconStylishRank::Awesome:   return "AWESOME!";
        case VfxEconStylishRank::Viewtiful: return "VIEWTIFUL!";
        case VfxEconStylishRank::None:
        default:                            return "";
    }
}

VfxEconComboPayout VjDecompVfxEconomy::cash_out_combo() noexcept {
    VfxEconComboPayout out{};
    out.chain_hits      = active_combo_hits_;
    out.rank            = rank_for_hits(active_combo_hits_);
    out.multiplier      = multiplier_for_rank(out.rank);
    out.v_points_earned = pending_base_points_ * out.multiplier;

    total_v_points_      += static_cast<uint64_t>(out.v_points_earned);
    active_combo_hits_    = 0u;
    pending_base_points_  = 0u;
    return out;
}

VfxEconSnapshot VjDecompVfxEconomy::snapshot() const noexcept {
    VfxEconSnapshot s{};
    s.gauge               = gauge_;
    s.max_gauge           = cfg_.max_gauge;
    s.henshin_active      = henshin_active_;
    s.burnout_active      = burnout_active_;
    s.burnout_count       = burnout_count_;
    s.active_combo_hits   = active_combo_hits_;
    s.pending_base_points = pending_base_points_;
    s.current_rank        = rank_for_hits(active_combo_hits_);
    s.total_v_points      = total_v_points_;
    s.last_drain_rate     = last_drain_rate_;
    return s;
}

} // namespace vj::decompiled

#include "vj_decomp_slot_bonus_gamble.hpp"

#include <algorithm>
#include <cmath>

namespace vj::decompiled {

namespace {

constexpr float kSymbolSpan = static_cast<float>(kSlotGambleSymbolCount);

} // namespace

VjDecompSlotBonusGamble::VjDecompSlotBonusGamble() noexcept
    : VjDecompSlotBonusGamble(SlotGambleConfig{}) {}

VjDecompSlotBonusGamble::VjDecompSlotBonusGamble(const SlotGambleConfig& config) noexcept {
    reset(config);
}

void VjDecompSlotBonusGamble::reset(const SlotGambleConfig& config) noexcept {
    config_ = config;
    prng_state_ = (config.seed != 0ull) ? config.seed : 0x9E3779B97F4A7C15ull;
    reels_ = SlotGambleReelState{};
    last_reward_ = SlotGambleReward{};
    stats_ = SlotGambleStats{};
}

void VjDecompSlotBonusGamble::reseed(uint64_t seed) noexcept {
    config_.seed = seed;
    prng_state_ = (seed != 0ull) ? seed : 0x9E3779B97F4A7C15ull;
}

uint64_t VjDecompSlotBonusGamble::next_u64() noexcept {
    // Deterministic SplitMix64 generator for 100% replayable sequences.
    uint64_t z = (prng_state_ += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30u)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27u)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31u);
}

uint32_t VjDecompSlotBonusGamble::next_bounded(uint32_t bound) noexcept {
    if (bound == 0u) {
        return 0u;
    }
    return static_cast<uint32_t>(next_u64() % static_cast<uint64_t>(bound));
}

float VjDecompSlotBonusGamble::wrap_phase(float p) noexcept {
    float r = std::fmod(p, kSymbolSpan);
    if (r < 0.0f) {
        r += kSymbolSpan;
    }
    return r;
}

float VjDecompSlotBonusGamble::circular_phase_distance(float phase, float target_center) noexcept {
    const float diff = std::fabs(wrap_phase(phase) - wrap_phase(target_center));
    return std::min<float>(diff, kSymbolSpan - diff);
}

SlotGambleReelSymbol VjDecompSlotBonusGamble::symbol_at_phase(float phase) noexcept {
    const float wrapped = wrap_phase(phase);
    const auto idx = static_cast<uint32_t>(std::floor(wrapped + 0.5f)) % kSlotGambleSymbolCount;
    return static_cast<SlotGambleReelSymbol>(idx);
}

void VjDecompSlotBonusGamble::start_spin() noexcept {
    reels_ = SlotGambleReelState{};
    reels_.active = true;
    for (uint32_t i = 0u; i < kSlotGambleReelCount; ++i) {
        const uint32_t bucket = next_bounded(1000u);
        reels_.phase[i] = wrap_phase(static_cast<float>(bucket) * (kSymbolSpan / 1000.0f));
        reels_.locked[i] = false;
        reels_.locked_symbols[i] = SlotGambleReelSymbol::VCoin;
    }
    ++stats_.spins_started;
}

void VjDecompSlotBonusGamble::step_reels(const StageGimVfxState& vfx, float dt_sec) noexcept {
    if (!reels_.active || dt_sec <= 0.0f) {
        return;
    }
    const float base_speed = vfx.slow_active ? config_.slow_reel_speed : config_.normal_reel_speed;
    if (vfx.slow_active) {
        reels_.slow_assisted = true;
    }
    for (uint32_t i = 0u; i < kSlotGambleReelCount; ++i) {
        if (reels_.locked[i]) {
            continue;
        }
        // Slight per-reel cadence stagger so all 3 reels feel distinct.
        const float stagger = 1.0f + 0.12f * static_cast<float>(i);
        reels_.phase[i] = wrap_phase(reels_.phase[i] + base_speed * stagger * dt_sec);
    }
}

bool VjDecompSlotBonusGamble::is_in_alignment_window(
    SlotGambleReelSymbol target,
    const StageGimVfxState& vfx
) const noexcept {
    if (!reels_.active || reels_.locked_count >= kSlotGambleReelCount) {
        return false;
    }
    const uint32_t idx = reels_.locked_count;
    const float center = static_cast<float>(static_cast<uint8_t>(target));
    const float tol = vfx.slow_active ? config_.slow_align_window : config_.normal_align_window;
    return circular_phase_distance(reels_.phase[idx], center) <= tol;
}

bool VjDecompSlotBonusGamble::lock_next_reel(const StageGimVfxState& vfx) noexcept {
    if (!reels_.active || reels_.locked_count >= kSlotGambleReelCount) {
        return false;
    }
    const uint32_t idx = reels_.locked_count;
    if (vfx.slow_active) {
        reels_.slow_assisted = true;
    }
    const SlotGambleReelSymbol sym = symbol_at_phase(reels_.phase[idx]);
    reels_.locked[idx] = true;
    reels_.locked_symbols[idx] = sym;
    reels_.phase[idx] = static_cast<float>(static_cast<uint8_t>(sym));
    ++reels_.locked_count;

    if (reels_.locked_count == kSlotGambleReelCount) {
        reels_.active = false;
        last_reward_ = evaluate_locked_reels();
    }
    return true;
}

bool VjDecompSlotBonusGamble::lock_next_reel_with_target(
    SlotGambleReelSymbol desired,
    const StageGimVfxState& vfx
) noexcept {
    if (!reels_.active || reels_.locked_count >= kSlotGambleReelCount) {
        return false;
    }
    const uint32_t idx = reels_.locked_count;
    if (vfx.slow_active) {
        reels_.slow_assisted = true;
    }
    const SlotGambleReelSymbol resolved = is_in_alignment_window(desired, vfx)
        ? desired
        : symbol_at_phase(reels_.phase[idx]);

    reels_.locked[idx] = true;
    reels_.locked_symbols[idx] = resolved;
    reels_.phase[idx] = static_cast<float>(static_cast<uint8_t>(resolved));
    ++reels_.locked_count;

    if (reels_.locked_count == kSlotGambleReelCount) {
        reels_.active = false;
        last_reward_ = evaluate_locked_reels();
    }
    return true;
}

SlotGambleReward VjDecompSlotBonusGamble::evaluate_locked_reels() noexcept {
    SlotGambleReward r{};
    r.slow_assisted = reels_.slow_assisted;

    const SlotGambleReelSymbol s0 = reels_.locked_symbols[0];
    const SlotGambleReelSymbol s1 = reels_.locked_symbols[1];
    const SlotGambleReelSymbol s2 = reels_.locked_symbols[2];

    uint32_t skull_count = 0u;
    for (SlotGambleReelSymbol s : reels_.locked_symbols) {
        if (s == SlotGambleReelSymbol::SkullTrap) {
            ++skull_count;
        }
    }

    if (s0 == s1 && s1 == s2) {
        switch (s0) {
            case SlotGambleReelSymbol::ViewtifulSeven:
                r.outcome = StageGimSlotOutcome::Jackpot;
                r.v_points_awarded = 1500u;
                r.hearts_restored = 5u;
                r.v_films_awarded = 3u;
                r.jackpot_burst = true;
                ++stats_.jackpots_hit;
                break;
            case SlotGambleReelSymbol::Cheeseburger:
                r.outcome = StageGimSlotOutcome::Cheeseburger;
                r.hearts_restored = 3u;
                r.v_points_awarded = 200u;
                break;
            case SlotGambleReelSymbol::VFilm:
                r.outcome = StageGimSlotOutcome::VFilmBonus;
                r.v_films_awarded = 2u;
                r.v_points_awarded = 500u;
                break;
            case SlotGambleReelSymbol::VCoin:
                r.outcome = StageGimSlotOutcome::VFilmBonus;
                r.v_points_awarded = 750u;
                break;
            case SlotGambleReelSymbol::SkullTrap:
                r.outcome = StageGimSlotOutcome::BombTrap;
                r.hazard_damage = (config_.difficulty == SlotGambleDifficulty::UltraVRated) ? 3u : 2u;
                ++stats_.traps_triggered;
                break;
        }
    } else if (skull_count >= 2u) {
        r.outcome = StageGimSlotOutcome::BombTrap;
        r.hazard_damage = (config_.difficulty == SlotGambleDifficulty::UltraVRated) ? 2u : 1u;
        ++stats_.traps_triggered;
    } else {
        // Mixed non-trap consolation payout
        r.outcome = StageGimSlotOutcome::VFilmBonus;
        r.v_points_awarded = 150u;
        if (s0 == SlotGambleReelSymbol::Cheeseburger ||
            s1 == SlotGambleReelSymbol::Cheeseburger ||
            s2 == SlotGambleReelSymbol::Cheeseburger) {
            r.hearts_restored = 1u;
        }
        if (s0 == SlotGambleReelSymbol::VFilm ||
            s1 == SlotGambleReelSymbol::VFilm ||
            s2 == SlotGambleReelSymbol::VFilm) {
            r.v_films_awarded = 1u;
        }
    }

    ++stats_.spins_completed;
    stats_.total_v_points += r.v_points_awarded;
    stats_.total_v_films += r.v_films_awarded;
    stats_.total_hearts += r.hearts_restored;
    return r;
}

SlotGambleCrateResult VjDecompSlotBonusGamble::roll_film_reel_crate(bool player_low_health) noexcept {
    uint32_t w_vfilm = 30u;
    uint32_t w_burger = player_low_health ? 40u : 20u;
    uint32_t w_vcoins = 50u;
    uint32_t w_skull = 0u;

    if (config_.difficulty == SlotGambleDifficulty::VRated) {
        w_skull = 18u;
        w_burger = player_low_health ? 26u : 14u;
    } else if (config_.difficulty == SlotGambleDifficulty::UltraVRated) {
        w_skull = 32u;
        w_burger = player_low_health ? 18u : 10u;
    }

    const uint32_t total_w = w_vfilm + w_burger + w_vcoins + w_skull;
    const uint32_t roll = next_bounded(total_w);

    SlotGambleCrateResult res{};
    if (roll < w_vfilm) {
        res.drop = SlotGambleCrateDrop::VFilm;
        res.v_films_awarded = 1u;
        res.v_points_awarded = 100u;
    } else if (roll < w_vfilm + w_burger) {
        res.drop = SlotGambleCrateDrop::Cheeseburger;
        res.hearts_restored = 2u;
    } else if (roll < w_vfilm + w_burger + w_vcoins) {
        res.drop = SlotGambleCrateDrop::VCoinCluster;
        res.v_points_awarded = 250u;
    } else {
        res.drop = SlotGambleCrateDrop::SkullTrap;
        res.hazard_damage = (config_.difficulty == SlotGambleDifficulty::UltraVRated) ? 2u : 1u;
        ++stats_.traps_triggered;
    }

    res.prng_state_after = prng_state_;
    ++stats_.crates_opened;
    stats_.total_v_points += res.v_points_awarded;
    stats_.total_v_films += res.v_films_awarded;
    stats_.total_hearts += res.hearts_restored;
    return res;
}

std::string_view VjDecompSlotBonusGamble::symbol_to_string(SlotGambleReelSymbol sym) noexcept {
    switch (sym) {
        case SlotGambleReelSymbol::VCoin:          return "VCoin";
        case SlotGambleReelSymbol::Cheeseburger:   return "Cheeseburger";
        case SlotGambleReelSymbol::VFilm:          return "VFilm";
        case SlotGambleReelSymbol::SkullTrap:      return "SkullTrap";
        case SlotGambleReelSymbol::ViewtifulSeven: return "ViewtifulSeven";
        default:                                   return "Unknown";
    }
}

std::string_view VjDecompSlotBonusGamble::crate_drop_to_string(SlotGambleCrateDrop drop) noexcept {
    switch (drop) {
        case SlotGambleCrateDrop::VFilm:        return "VFilm";
        case SlotGambleCrateDrop::Cheeseburger: return "Cheeseburger";
        case SlotGambleCrateDrop::VCoinCluster: return "VCoinCluster";
        case SlotGambleCrateDrop::SkullTrap:    return "SkullTrap";
        default:                                return "Unknown";
    }
}

} // namespace vj::decompiled

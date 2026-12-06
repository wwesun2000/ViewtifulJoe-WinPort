#include "decompiled/vj_decomp_slot_bonus_gamble.hpp"

#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

int g_assertions_passed = 0;

void require_true(bool cond, const char* expr, int line) {
    if (!cond) {
        std::fprintf(stderr, "[FAIL] line %d: %s\n", line, expr);
        std::exit(1);
    }
    ++g_assertions_passed;
}

#define VJ_REQUIRE(expr) require_true((expr), #expr, __LINE__)

void test_slow_alignment_window_and_jackpot_burst() {
    using namespace vj::decompiled;

    SlotGambleConfig cfg{};
    cfg.seed = 0x123456789ABCDEF0ull;
    cfg.difficulty = SlotGambleDifficulty::Adult;

    VjDecompSlotBonusGamble gamble(cfg);
    gamble.start_spin();
    VJ_REQUIRE(gamble.reel_state().active);
    VJ_REQUIRE(gamble.reel_state().locked_count == 0u);

    StageGimVfxState slow_vfx{};
    slow_vfx.slow_active = true;

    // Step under Slow until each reel enters the widened alignment window for ViewtifulSeven and lock it.
    for (uint32_t reel = 0u; reel < kSlotGambleReelCount; ++reel) {
        bool locked_target = false;
        for (uint32_t step = 0u; step < 300u; ++step) {
            if (gamble.is_in_alignment_window(SlotGambleReelSymbol::ViewtifulSeven, slow_vfx)) {
                VJ_REQUIRE(gamble.lock_next_reel_with_target(SlotGambleReelSymbol::ViewtifulSeven, slow_vfx));
                locked_target = true;
                break;
            }
            gamble.step_reels(slow_vfx, 1.0f / 60.0f);
        }
        VJ_REQUIRE(locked_target);
        VJ_REQUIRE(gamble.reel_state().locked_symbols[reel] == SlotGambleReelSymbol::ViewtifulSeven);
    }

    VJ_REQUIRE(!gamble.reel_state().active);
    VJ_REQUIRE(gamble.reel_state().locked_count == 3u);
    const SlotGambleReward& rew = gamble.last_reward();
    VJ_REQUIRE(rew.outcome == StageGimSlotOutcome::Jackpot);
    VJ_REQUIRE(rew.jackpot_burst);
    VJ_REQUIRE(rew.slow_assisted);
    VJ_REQUIRE(rew.v_points_awarded == 1500u);
    VJ_REQUIRE(rew.hearts_restored == 5u);
    VJ_REQUIRE(rew.v_films_awarded == 3u);
    VJ_REQUIRE(rew.hazard_damage == 0u);
    VJ_REQUIRE(gamble.stats().jackpots_hit == 1ull);
    VJ_REQUIRE(gamble.stats().spins_completed == 1ull);
}

void test_deterministic_seed_repeatability() {
    using namespace vj::decompiled;

    SlotGambleConfig cfg{};
    cfg.seed = 0xC0FFEE4600001234ull;
    cfg.difficulty = SlotGambleDifficulty::VRated;

    VjDecompSlotBonusGamble g1(cfg);
    VjDecompSlotBonusGamble g2(cfg);

    std::vector<SlotGambleCrateDrop> seq1;
    std::vector<SlotGambleCrateDrop> seq2;
    for (int i = 0; i < 12; ++i) {
        const auto c1 = g1.roll_film_reel_crate(i % 3 == 0);
        const auto c2 = g2.roll_film_reel_crate(i % 3 == 0);
        VJ_REQUIRE(c1.drop == c2.drop);
        VJ_REQUIRE(c1.prng_state_after == c2.prng_state_after);
        seq1.push_back(c1.drop);
        seq2.push_back(c2.drop);
    }
    VJ_REQUIRE(seq1 == seq2);
    VJ_REQUIRE(g1.prng_state() == g2.prng_state());

    // Reseeding with the same seed reproduces identical spin start phases
    g1.reseed(0xABCDEF0123456789ull);
    g2.reseed(0xABCDEF0123456789ull);
    g1.start_spin();
    g2.start_spin();
    for (uint32_t i = 0u; i < kSlotGambleReelCount; ++i) {
        VJ_REQUIRE(g1.reel_state().phase[i] == g2.reel_state().phase[i]);
    }
}

void test_crate_drop_tables_and_v_rated_skull_traps() {
    using namespace vj::decompiled;

    // Adult difficulty should never drop SkullTrap crates
    SlotGambleConfig adult_cfg{};
    adult_cfg.seed = 0x77777777ull;
    adult_cfg.difficulty = SlotGambleDifficulty::Adult;
    VjDecompSlotBonusGamble adult_g(adult_cfg);
    uint32_t adult_skulls = 0u;
    for (int i = 0; i < 60; ++i) {
        const auto c = adult_g.roll_film_reel_crate(false);
        if (c.drop == SlotGambleCrateDrop::SkullTrap) {
            ++adult_skulls;
        }
    }
    VJ_REQUIRE(adult_skulls == 0u);
    VJ_REQUIRE(adult_g.stats().crates_opened == 60ull);

    // Ultra V-Rated must produce SkullTrap hazards over 60 crates
    SlotGambleConfig ultra_cfg{};
    ultra_cfg.seed = 0x77777777ull;
    ultra_cfg.difficulty = SlotGambleDifficulty::UltraVRated;
    VjDecompSlotBonusGamble ultra_g(ultra_cfg);
    uint32_t ultra_skulls = 0u;
    uint32_t max_hazard = 0u;
    for (int i = 0; i < 60; ++i) {
        const auto c = ultra_g.roll_film_reel_crate(false);
        if (c.drop == SlotGambleCrateDrop::SkullTrap) {
            ++ultra_skulls;
            if (c.hazard_damage > max_hazard) {
                max_hazard = c.hazard_damage;
            }
        }
    }
    VJ_REQUIRE(ultra_skulls > 0u);
    VJ_REQUIRE(max_hazard == 2u);
    VJ_REQUIRE(ultra_g.stats().traps_triggered == ultra_skulls);
}

} // namespace

int main() {
    test_slow_alignment_window_and_jackpot_burst();
    test_deterministic_seed_repeatability();
    test_crate_drop_tables_and_v_rated_skull_traps();

    std::printf("[PASS] test_decomp_slot_bonus_gamble: %d assertions passed.\n", g_assertions_passed);
    return (g_assertions_passed >= 25) ? 0 : 1;
}

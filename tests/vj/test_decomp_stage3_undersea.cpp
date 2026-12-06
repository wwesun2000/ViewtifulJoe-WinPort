#include "../../src/decompiled/vj_decomp_stage3_undersea.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check((expr), #expr)

} // namespace

int main() {
    using namespace vj::decompiled;

    VjDecompStage3Undersea stage3;
    VJ_CHECK(stage3.current_beat() == Stage3Beat::NotStarted);
    VJ_CHECK(stage3.start_episode());
    VJ_CHECK(stage3.current_beat() == Stage3Beat::SubmarineFloodDeck);

    // 1. Compare oxygen drain under Normal vs Slow
    Stage3FrameInput in{};
    auto norm = stage3.step_frame(in);
    VJ_CHECK(std::fabs(norm.oxygen.last_drain_rate - VjDecompStage3Undersea::kNormalOxygenDrainPerFrame) < 1e-4f);
    VJ_CHECK(std::fabs(norm.oxygen.air_gauge - 98.0f) < 1e-4f);
    VJ_CHECK(std::fabs(norm.flood_deck.hull_pressure_bar - 1.40f) < 1e-4f);

    in.slow_active = true;
    auto slow = stage3.step_frame(in);
    VJ_CHECK(std::fabs(slow.oxygen.last_drain_rate - VjDecompStage3Undersea::kSlowOxygenDrainPerFrame) < 1e-4f);
    VJ_CHECK(std::fabs(slow.oxygen.air_gauge - 97.5f) < 1e-4f);
    VJ_CHECK(slow.oxygen.last_drain_rate < norm.oxygen.last_drain_rate);

    // Collect air bubble restores gauge to 100
    in.collect_air_bubble = true;
    auto bub = stage3.step_frame(in);
    VJ_CHECK(std::fabs(bub.oxygen.air_gauge - 100.0f) < 1e-4f);
    VJ_CHECK(bub.oxygen.bubbles_collected == 1u);

    // Seal 2 flood bulkheads -> transitions to Hulk corridor ambush
    in = {};
    in.slow_active = true;
    in.seal_bulkhead_input = true;
    auto b1 = stage3.step_frame(in);
    VJ_CHECK(b1.flood_deck.bulkheads_sealed == 1u);
    VJ_CHECK(b1.beat == Stage3Beat::SubmarineFloodDeck);
    auto b2 = stage3.step_frame(in);
    VJ_CHECK(b2.flood_deck.bulkheads_sealed == 2u);
    VJ_CHECK(b2.flood_deck.lockout_cleared);
    VJ_CHECK(b2.beat == Stage3Beat::HulkCorridorAmbush);
    VJ_CHECK(b2.hulk.engaged);

    // 2. Defeat Hulk Davidson corridor ambush (2 Slow+Zoom strikes = 200 dmg)
    in = {};
    in.slow_active    = true;
    in.zoom_active    = true;
    in.strike_pressed = true;
    auto h1 = stage3.step_frame(in);
    VJ_CHECK(h1.hulk.hp == 100.0f);
    auto h2 = stage3.step_frame(in);
    VJ_CHECK(h2.hulk.defeated);
    VJ_CHECK(h2.beat == Stage3Beat::GranBruceBossArena);
    VJ_CHECK(h2.gran_bruce.engaged);

    // 3. Gran Bruce underwater boss arena with sea-mine Slow+Zoom counters
    for (uint32_t i = 0u; i < 3u; ++i) {
        stage3.spawn_gran_bruce_mine();
        auto gb = stage3.step_frame(in);
        VJ_CHECK(!gb.gran_bruce.mine_available);
        VJ_CHECK(gb.gran_bruce.mine_counters == i + 1u);
    }
    VJ_CHECK(stage3.snapshot().gran_bruce.hp == 10.0f);
    VJ_CHECK(!stage3.is_cleared());

    // Final strike defeats Gran Bruce
    auto win = stage3.step_frame(in);
    VJ_CHECK(win.gran_bruce.defeated);
    VJ_CHECK(win.beat == Stage3Beat::EpisodeCleared);
    VJ_CHECK(stage3.is_cleared());
    VJ_CHECK(win.oxygen.suffocation_ticks == 0u);
    VJ_CHECK(win.damage_taken == 0u);
    VJ_CHECK(win.v_points >= 4000u);
    VJ_CHECK(VjDecompStage3Undersea::beat_to_string(win.beat) == "EpisodeCleared");

    std::cout << "VjDecompStage3Undersea tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}

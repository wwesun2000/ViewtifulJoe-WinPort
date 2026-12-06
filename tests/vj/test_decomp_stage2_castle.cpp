#include "../../src/decompiled/vj_decomp_stage2_castle.hpp"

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

    VjDecompStage2Castle castle;
    VJ_CHECK(castle.current_beat() == Stage2Beat::NotStarted);
    VJ_CHECK(!castle.is_cleared());

    // 1. Drawbridge Slow gear puzzle
    VJ_CHECK(castle.start_episode());
    VJ_CHECK(castle.current_beat() == Stage2Beat::DrawbridgeGearPuzzle);

    Stage2FrameInput in{};
    in.slow_active = true;
    for (uint32_t i = 0u; i < 3u; ++i) {
        auto s = castle.step_frame(in);
        VJ_CHECK(s.beat == Stage2Beat::DrawbridgeGearPuzzle);
    }
    auto db_done = castle.step_frame(in);
    VJ_CHECK(db_done.drawbridge.bridge_lowered);
    VJ_CHECK(db_done.beat == Stage2Beat::MachFireplaceHall);
    VJ_CHECK(db_done.v_points == 400u);

    // 2. Mach Speed fireplace ignitions (3 fireplaces, 2 strikes each)
    in = {};
    in.mach_speed_active = true;
    in.strike_pressed    = true;
    for (uint32_t i = 0u; i < 5u; ++i) {
        auto s = castle.step_frame(in);
        VJ_CHECK(s.beat == Stage2Beat::MachFireplaceHall);
    }
    auto fp_done = castle.step_frame(in);
    VJ_CHECK(fp_done.fireplaces.ignited_count == 3u);
    VJ_CHECK(fp_done.fireplaces.hall_unlocked);
    VJ_CHECK(fp_done.beat == Stage2Beat::SpikeCeilingLift);

    // 3. Spike-ceiling platform lift (Slow prevents crush and lifts platform)
    in = {};
    in.slow_active = true;
    for (uint32_t i = 0u; i < 4u; ++i) {
        (void)castle.step_frame(in);
    }
    auto lift_done = castle.snapshot();
    VJ_CHECK(lift_done.spike_lift.chamber_cleared);
    VJ_CHECK(lift_done.spike_lift.hazard_hits == 0u);
    VJ_CHECK(lift_done.beat == Stage2Beat::CharlesIIIBoss);
    VJ_CHECK(lift_done.charles.engaged);
    VJ_CHECK(lift_done.charles.hanging_on_ceiling);

    // 4. Charles III boss: drop from ceiling, counter sonic wave, finish with Zoom strikes
    in = {};
    in.mach_speed_active = true;
    in.strike_pressed    = true;
    auto drop = castle.step_frame(in);
    VJ_CHECK(!drop.charles.hanging_on_ceiling);
    VJ_CHECK(drop.charles.hp == 450.0f);

    castle.trigger_charles_sonic_wave();
    in = {};
    in.slow_active    = true;
    in.strike_pressed = true;
    auto sc = castle.step_frame(in);
    VJ_CHECK(!sc.charles.sonic_attack_active);
    VJ_CHECK(sc.charles.hp == 325.0f);
    VJ_CHECK(sc.charles.vfx_counters_landed == 2u);

    in = {};
    in.zoom_active    = true;
    in.strike_pressed = true;
    for (uint32_t i = 0u; i < 4u; ++i) {
        (void)castle.step_frame(in);
    }
    auto defeated = castle.snapshot();
    VJ_CHECK(defeated.charles.defeated);
    VJ_CHECK(defeated.beat == Stage2Beat::SilviaRescueScene);
    VJ_CHECK(!defeated.silvia_rescued);

    // 5. Silvia rescue scene -> EpisodeCleared
    in = {};
    in.jump_pressed = true;
    auto cleared = castle.step_frame(in);
    VJ_CHECK(cleared.silvia_rescued);
    VJ_CHECK(cleared.beat == Stage2Beat::EpisodeCleared);
    VJ_CHECK(castle.is_cleared());
    VJ_CHECK(cleared.damage_taken == 0u);
    VJ_CHECK(cleared.v_points >= 4000u);
    VJ_CHECK(VjDecompStage2Castle::beat_to_string(cleared.beat) == "EpisodeCleared");

    std::cout << "VjDecompStage2Castle tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}

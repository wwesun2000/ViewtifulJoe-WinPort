#include "../../src/decompiled/vj_decomp_stage4_escape.hpp"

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

    VjDecompStage4Escape stage4;
    VJ_CHECK(stage4.current_beat() == Stage4Beat::NotStarted);
    VJ_CHECK(stage4.start_episode());
    VJ_CHECK(stage4.current_beat() == Stage4Beat::PrisonSearchlightBlock);

    // 1. Searchlight bypass: moving without Slow triggers alarm
    Stage4FrameInput in{};
    in.advance_move = true;
    auto alarm = stage4.step_frame(in);
    VJ_CHECK(!alarm.searchlight.frozen_by_slow);
    VJ_CHECK(alarm.searchlight.alarm_triggers == 1u);
    VJ_CHECK(alarm.damage_taken == 10u);

    // Moving with Slow freezes searchlight and advances corridor cleanly
    in.slow_active = true;
    const float frozen_angle = alarm.searchlight.sweep_angle_deg;
    for (uint32_t i = 0u; i < 4u; ++i) {
        auto s = stage4.step_frame(in);
        VJ_CHECK(s.searchlight.frozen_by_slow);
        VJ_CHECK(s.searchlight.sweep_angle_deg == frozen_angle);
    }
    auto sl_done = stage4.snapshot();
    VJ_CHECK(sl_done.searchlight.bypassed);
    VJ_CHECK(sl_done.beat == Stage4Beat::ElectricLaserSwitches);

    // 2. Electric laser timing switches under Mach Speed
    in = {};
    in.trigger_switch = true;
    auto nosync = stage4.step_frame(in);
    VJ_CHECK(nosync.laser_gate.switches_hit == 1u);
    VJ_CHECK(!nosync.laser_gate.gates_synced);
    // Let 1-frame window expire
    in.trigger_switch = false;
    auto expired = stage4.step_frame(in);
    VJ_CHECK(expired.laser_gate.switches_hit == 0u);

    // Now sync all 3 switches under Mach Speed
    in.mach_speed_active = true;
    in.trigger_switch    = true;
    (void)stage4.step_frame(in);
    (void)stage4.step_frame(in);
    auto synced = stage4.step_frame(in);
    VJ_CHECK(synced.laser_gate.switches_hit == 3u);
    VJ_CHECK(synced.laser_gate.gates_synced);
    VJ_CHECK(synced.beat == Stage4Beat::SixMachinePrisonEscape);

    // 3. Six Machine prison escape
    in = {};
    in.mach_speed_active = true;
    in.strike_pressed    = true;
    for (uint32_t i = 0u; i < 4u; ++i) {
        (void)stage4.step_frame(in);
    }
    auto esc = stage4.snapshot();
    VJ_CHECK(esc.escape_run.escaped);
    VJ_CHECK(esc.escape_run.turrets_cleared == 4u);
    VJ_CHECK(esc.beat == Stage4Beat::AnotherJoeRooftopDuel);
    VJ_CHECK(esc.another_joe.engaged);
    VJ_CHECK(esc.another_joe.phase == 1u);
    VJ_CHECK(esc.another_joe.clones_active);

    // 4. Another Joe rooftop duel: Phase 1 -> Phase 2 -> Defeat
    in = {};
    in.slow_active    = true;
    in.zoom_active    = true;
    in.strike_pressed = true;
    auto aj1 = stage4.step_frame(in); // breaks clones (-100 -> 500)
    VJ_CHECK(!aj1.another_joe.clones_active);
    VJ_CHECK(aj1.another_joe.hp == 500.0f);

    auto aj2 = stage4.step_frame(in); // -150 -> 350
    VJ_CHECK(aj2.another_joe.hp == 350.0f);
    VJ_CHECK(aj2.another_joe.phase == 1u);

    auto aj3 = stage4.step_frame(in); // -150 -> 200 -> Phase 2 triggered, clones re-summoned
    VJ_CHECK(aj3.another_joe.hp == 200.0f);
    VJ_CHECK(aj3.another_joe.phase == 2u);
    VJ_CHECK(aj3.another_joe.clones_active);

    auto aj4 = stage4.step_frame(in); // breaks Phase 2 clones (-100 -> 100)
    VJ_CHECK(!aj4.another_joe.clones_active);
    VJ_CHECK(aj4.another_joe.hp == 100.0f);

    auto win = stage4.step_frame(in); // -150 -> 0 -> defeated
    VJ_CHECK(win.another_joe.defeated);
    VJ_CHECK(win.beat == Stage4Beat::EpisodeCleared);
    VJ_CHECK(stage4.is_cleared());
    VJ_CHECK(win.another_joe.vfx_counters == 5u);
    VJ_CHECK(VjDecompStage4Escape::beat_to_string(win.beat) == "EpisodeCleared");

    std::cout << "VjDecompStage4Escape tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}

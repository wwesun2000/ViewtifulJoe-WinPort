#include "../../src/decompiled/vj_decomp_stage5_thunder.hpp"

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

    VjDecompStage5Thunder stage5;
    VJ_CHECK(stage5.current_beat() == Stage5Beat::NotStarted);
    VJ_CHECK(stage5.start_episode());
    VJ_CHECK(stage5.current_beat() == Stage5Beat::VerticalElevatorShaft);

    // 1. Multi-floor elevator clears (3 floors, 2 VFX strikes per floor)
    Stage5FrameInput in{};
    in.slow_active    = true;
    in.strike_pressed = true;
    for (uint32_t fl = 1u; fl <= 3u; ++fl) {
        VJ_CHECK(stage5.snapshot().elevator.current_floor == fl);
        (void)stage5.step_frame(in);
        auto after = stage5.step_frame(in);
        VJ_CHECK(after.elevator.floors_cleared == fl);
    }
    auto shaft_done = stage5.snapshot();
    VJ_CHECK(shaft_done.elevator.shaft_cleared);
    VJ_CHECK(shaft_done.beat == Stage5Beat::CounterweightPulley);

    // 2. Counterweight pulley Slow puzzle
    in = {};
    in.slow_active = true;
    for (uint32_t i = 0u; i < 4u; ++i) {
        (void)stage5.step_frame(in);
    }
    auto pulley_done = stage5.snapshot();
    VJ_CHECK(pulley_done.pulley.pulley_locked);
    VJ_CHECK(pulley_done.beat == Stage5Beat::RocketFuseIgnition);

    // 3. Rocket fuse Mach Speed ignition
    in = {};
    in.mach_speed_active = true;
    in.strike_pressed    = true;
    auto f1 = stage5.step_frame(in);
    VJ_CHECK(f1.rocket_fuse.fuse_heat == 50.0f);
    auto f2 = stage5.step_frame(in);
    VJ_CHECK(f2.rocket_fuse.rocket_launched);
    VJ_CHECK(f2.beat == Stage5Beat::FireLeoCalderaArena);
    VJ_CHECK(f2.fire_leo.engaged);
    VJ_CHECK(f2.fire_leo.flame_shield_active);

    // 4. Fire Leo caldera arena hazards & flame-shield break
    stage5.trigger_caldera_lava_surge();
    in = {};
    in.slow_active   = true;
    in.dodge_pressed = true;
    auto brk1 = stage5.step_frame(in);
    VJ_CHECK(!brk1.fire_leo.lava_surge_active);
    VJ_CHECK(!brk1.fire_leo.flame_shield_active);
    VJ_CHECK(brk1.fire_leo.shield_breaks == 1u);
    VJ_CHECK(brk1.damage_taken == 0u);

    // Deal 2x 200 dmg -> HP = 300 -> flame shield re-ignites
    in = {};
    in.slow_active    = true;
    in.zoom_active    = true;
    in.strike_pressed = true;
    auto d1 = stage5.step_frame(in);
    VJ_CHECK(d1.fire_leo.hp == 500.0f);
    auto d2 = stage5.step_frame(in);
    VJ_CHECK(d2.fire_leo.hp == 300.0f);
    VJ_CHECK(d2.fire_leo.flame_shield_active);

    // Break second shield with Mach Speed strike
    in = {};
    in.mach_speed_active = true;
    in.strike_pressed    = true;
    auto brk2 = stage5.step_frame(in);
    VJ_CHECK(!brk2.fire_leo.flame_shield_active);
    VJ_CHECK(brk2.fire_leo.shield_breaks == 2u);

    // Finish Fire Leo (200 + 200 -> 0)
    in = {};
    in.slow_active    = true;
    in.zoom_active    = true;
    in.strike_pressed = true;
    (void)stage5.step_frame(in);
    auto win = stage5.step_frame(in);
    VJ_CHECK(win.fire_leo.defeated);
    VJ_CHECK(win.beat == Stage5Beat::EpisodeCleared);
    VJ_CHECK(stage5.is_cleared());
    VJ_CHECK(win.damage_taken == 0u);
    VJ_CHECK(VjDecompStage5Thunder::beat_to_string(win.beat) == "EpisodeCleared");

    std::cout << "VjDecompStage5Thunder tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}

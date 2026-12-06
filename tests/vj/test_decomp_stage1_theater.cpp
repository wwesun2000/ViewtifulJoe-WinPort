#include "../../src/decompiled/vj_decomp_stage1_theater.hpp"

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

    VjDecompStage1Theater stage1;
    VJ_CHECK(stage1.current_beat() == Stage1Beat::NotStarted);
    VJ_CHECK(!stage1.is_cleared());

    // 1. Start Episode 1: Movie Theater entry
    VJ_CHECK(stage1.start_episode());
    VJ_CHECK(stage1.current_beat() == Stage1Beat::MovieTheaterEntry);

    Stage1FrameInput in{};
    auto s1 = stage1.step_frame(in);
    VJ_CHECK(s1.beat == Stage1Beat::MovieTheaterEntry);
    in.strike_pressed = true;
    auto s2 = stage1.step_frame(in);
    VJ_CHECK(s2.beat == Stage1Beat::CaptainBlueTutorialGate);
    VJ_CHECK(s2.tutorial_gate.captain_blue_prompted);
    VJ_CHECK(s2.v_points == 300u);

    // 2. Captain Blue tutorial gate: requires Slow hold + 2 Slow strikes
    in = {};
    in.slow_active = true;
    for (uint32_t i = 0u; i < 4u; ++i) {
        in.strike_pressed = (i == 1u);
        auto st = stage1.step_frame(in);
        VJ_CHECK(st.beat == Stage1Beat::CaptainBlueTutorialGate);
    }
    in.strike_pressed = false;
    (void)stage1.step_frame(in);
    in.strike_pressed = true;
    auto gate_clear = stage1.step_frame(in);
    VJ_CHECK(gate_clear.tutorial_gate.gate_unlocked);
    VJ_CHECK(gate_clear.tutorial_gate.slow_strikes_landed == 2u);
    VJ_CHECK(gate_clear.beat == Stage1Beat::CitySixMachineTunnel);
    VJ_CHECK(gate_clear.six_machine.launched);

    // 3. City Six Machine tunnel with Mach Speed + cannon/missile obstacle clearing
    in = {};
    in.mach_speed_active = true;
    in.move_y = 0.8f;
    for (uint32_t i = 0u; i < 7u; ++i) {
        in.fire_cannon  = (i % 2u == 0u);
        in.fire_missile = (i % 2u == 1u);
        (void)stage1.step_frame(in);
    }
    auto after_tunnel = stage1.snapshot();
    VJ_CHECK(after_tunnel.six_machine.tunnel_completed);
    VJ_CHECK(after_tunnel.six_machine.obstacles_cleared == 7u);
    VJ_CHECK(after_tunnel.six_machine.missiles_fired == 3u);
    VJ_CHECK(after_tunnel.six_machine.tunnel_hits_taken == 0u);
    VJ_CHECK(after_tunnel.beat == Stage1Beat::ChopperBossEncounter);
    VJ_CHECK(after_tunnel.chopper.engaged);

    // 4. Giant Helicopter Boss: Slow drops rotor altitude, deflects missile volley
    in = {};
    in.slow_active = true;
    for (uint32_t i = 0u; i < 3u; ++i) {
        (void)stage1.step_frame(in);
    }
    VJ_CHECK(stage1.snapshot().chopper.exposed_for_counter);
    VJ_CHECK(stage1.snapshot().chopper.rotor_altitude <= VjDecompStage1Theater::kChopperExposedCeiling);

    // Trigger missile volley and deflect with Slow + Zoom + Strike (140 dmg)
    stage1.trigger_chopper_missile_volley();
    in.slow_active    = true;
    in.zoom_active    = true;
    in.strike_pressed = true;
    auto c1 = stage1.step_frame(in);
    VJ_CHECK(!c1.chopper.missile_volley_active);
    VJ_CHECK(c1.chopper.hp == 260.0f);
    VJ_CHECK(c1.chopper.slow_counters_landed == 1u);

    // Second deflected volley (140 dmg -> hp = 120, phase 1 cleared)
    stage1.trigger_chopper_missile_volley();
    auto c2 = stage1.step_frame(in);
    VJ_CHECK(c2.chopper.hp == 120.0f);
    VJ_CHECK(c2.chopper.phases_cleared == 1u);

    // Finish boss with Slow + Zoom strikes (80 + 80 -> hp = 0)
    (void)stage1.step_frame(in);
    auto cleared = stage1.step_frame(in);
    VJ_CHECK(cleared.chopper.defeated);
    VJ_CHECK(cleared.chopper.phases_cleared == 2u);
    VJ_CHECK(cleared.chopper.slow_counters_landed == 4u);
    VJ_CHECK(cleared.beat == Stage1Beat::EpisodeCleared);
    VJ_CHECK(stage1.is_cleared());

    // 5. Clear rating verification (zero damage + fast + high V-Points => RainbowV)
    const auto& rating = stage1.clear_rating();
    VJ_CHECK(rating.damage_taken == 0u);
    VJ_CHECK(rating.slow_counters == 4u);
    VJ_CHECK(rating.time_grade == Stage1ClearGrade::V);
    VJ_CHECK(rating.defense_grade == Stage1ClearGrade::V);
    VJ_CHECK(rating.vpoints_grade == Stage1ClearGrade::V);
    VJ_CHECK(rating.overall_grade == Stage1ClearGrade::RainbowV);
    VJ_CHECK(VjDecompStage1Theater::grade_to_string(rating.overall_grade) == "RainbowV");
    VJ_CHECK(VjDecompStage1Theater::beat_to_string(cleared.beat) == "EpisodeCleared");

    std::cout << "VjDecompStage1Theater tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}

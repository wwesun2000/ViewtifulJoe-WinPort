#include "../../src/decompiled/vj_decomp_stage7_finale.hpp"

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

void run_full_finale(vj::decompiled::VjDecompStage7Finale& fin) {
    using namespace vj::decompiled;
    Stage7FrameInput in{};
    in.mach_speed_active = true;
    for (uint32_t i = 0u; i < 3u; ++i) {
        (void)fin.step_frame(in);
    }
    in = {};
    in.transform_six_majin = true;
    in.slow_active         = true;
    in.zoom_active         = true;
    in.strike_pressed      = true;
    fin.trigger_omni_six_barrage();
    (void)fin.step_frame(in);
    fin.trigger_omni_six_barrage();
    (void)fin.step_frame(in);
    (void)fin.step_frame(in);

    // King Blue
    fin.trigger_king_blue_lightning();
    while (!fin.is_campaign_complete()) {
        (void)fin.step_frame(in);
    }
}

} // namespace

int main() {
    using namespace vj::decompiled;

    // 1. Detailed Adult run: verify Orbital Elevator -> Omni-Six -> King Blue -> Adult -> V-Rated unlock
    VjDecompStage7Finale adult_run;
    VJ_CHECK(adult_run.current_beat() == Stage7Beat::NotStarted);
    VJ_CHECK(adult_run.start_finale(Stage7Difficulty::Adult, 0u));
    VJ_CHECK(adult_run.current_beat() == Stage7Beat::OrbitalSpaceElevator);

    Stage7FrameInput in{};
    in.mach_speed_active = true;
    (void)adult_run.step_frame(in);
    (void)adult_run.step_frame(in);
    auto orbit = adult_run.step_frame(in);
    VJ_CHECK(orbit.elevator.orbit_reached);
    VJ_CHECK(orbit.beat == Stage7Beat::OmniSixSpaceMech);
    VJ_CHECK(orbit.omni_six.engaged);
    VJ_CHECK(!orbit.omni_six.six_majin_active);

    adult_run.trigger_omni_six_barrage();
    in = {};
    in.transform_six_majin = true;
    in.slow_active         = true;
    in.zoom_active         = true;
    in.strike_pressed      = true;
    auto m1 = adult_run.step_frame(in);
    VJ_CHECK(m1.omni_six.six_majin_active);
    VJ_CHECK(m1.omni_six.barrages_countered == 1u);
    VJ_CHECK(m1.omni_six.hp == 380.0f);

    (void)adult_run.step_frame(in); // -200 -> 180
    auto m_done = adult_run.step_frame(in); // -200 -> 0
    VJ_CHECK(m_done.omni_six.defeated);
    VJ_CHECK(m_done.beat == Stage7Beat::KingBlueFinale);
    VJ_CHECK(m_done.king_blue.engaged);
    VJ_CHECK(m_done.king_blue.lightning_shield_active);

    adult_run.trigger_king_blue_lightning();
    auto kb1 = adult_run.step_frame(in); // breaks shield (-100 -> 650)
    VJ_CHECK(!kb1.king_blue.lightning_bolt_active);
    VJ_CHECK(!kb1.king_blue.lightning_shield_active);
    VJ_CHECK(kb1.king_blue.shield_breaks == 1u);
    VJ_CHECK(kb1.king_blue.hp == 650.0f);

    (void)adult_run.step_frame(in); // -250 -> 400
    auto kb3 = adult_run.step_frame(in); // -250 -> 150 -> re-enables shield
    VJ_CHECK(kb3.king_blue.lightning_shield_active);

    auto kb4 = adult_run.step_frame(in); // breaks shield 2 (-100 -> 50)
    VJ_CHECK(kb4.king_blue.shield_breaks == 2u);
    VJ_CHECK(kb4.king_blue.hp == 50.0f);

    auto end_adult = adult_run.step_frame(in); // -250 -> 0 -> CampaignEnding
    VJ_CHECK(end_adult.king_blue.defeated);
    VJ_CHECK(end_adult.beat == Stage7Beat::CampaignEnding);
    VJ_CHECK(adult_run.is_campaign_complete());
    VJ_CHECK(end_adult.damage_taken == 0u);
    VJ_CHECK(end_adult.unlocks.v_rated_unlocked);
    VJ_CHECK(!end_adult.unlocks.ultra_v_rated_unlocked);
    VJ_CHECK(end_adult.unlocks.silvia_unlocked);
    VJ_CHECK((end_adult.unlocks.difficulty_unlock_flags & kStage7UnlockVRatedBit) != 0u);

    // 2. V-Rated run -> unlocks Ultra V-Rated & Alastor
    VjDecompStage7Finale vrated_run;
    VJ_CHECK(vrated_run.start_finale(Stage7Difficulty::VRated, end_adult.unlocks.difficulty_unlock_flags));
    run_full_finale(vrated_run);
    VJ_CHECK(vrated_run.is_campaign_complete());
    const auto& vu = vrated_run.unlock_propagation();
    VJ_CHECK(vu.v_rated_unlocked);
    VJ_CHECK(vu.ultra_v_rated_unlocked);
    VJ_CHECK(vu.alastor_unlocked);
    VJ_CHECK((vu.difficulty_unlock_flags & kStage7UnlockUltraVRatedBit) != 0u);

    // 3. Ultra V-Rated run -> unlocks Super Joe
    VjDecompStage7Finale uvr_run;
    VJ_CHECK(uvr_run.start_finale(Stage7Difficulty::UltraVRated, vu.difficulty_unlock_flags));
    run_full_finale(uvr_run);
    VJ_CHECK(uvr_run.unlock_propagation().super_joe_unlocked);
    VJ_CHECK(VjDecompStage7Finale::beat_to_string(uvr_run.current_beat()) == "CampaignEnding");

    std::cout << "VjDecompStage7Finale tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}

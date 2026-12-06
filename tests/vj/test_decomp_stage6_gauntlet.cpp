#include "../../src/decompiled/vj_decomp_stage6_gauntlet.hpp"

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

    VjDecompStage6Gauntlet gauntlet;
    VJ_CHECK(gauntlet.current_phase() == Stage6Phase::NotStarted);
    VJ_CHECK(!gauntlet.is_cleared());

    // Start 5-boss gauntlet with optional Dark Alastor bonus enabled
    VJ_CHECK(gauntlet.start_gauntlet(true));
    VJ_CHECK(gauntlet.current_phase() == Stage6Phase::BossActive);

    const Stage6BossSlot expected_order[5] = {
        Stage6BossSlot::CharlesIII,
        Stage6BossSlot::HulkDavidson,
        Stage6BossSlot::GranBruce,
        Stage6BossSlot::AnotherJoe,
        Stage6BossSlot::FireLeo
    };

    for (uint32_t r = 0u; r < 5u; ++r) {
        VJ_CHECK(gauntlet.snapshot().active_boss == expected_order[r]);
        gauntlet.apply_player_damage(25.0f);

        Stage6FrameInput atk{};
        atk.slow_active    = true;
        atk.zoom_active    = true;
        atk.strike_pressed = true;
        while (gauntlet.current_phase() == Stage6Phase::BossActive) {
            (void)gauntlet.step_frame(atk);
        }
        auto rec = gauntlet.snapshot();
        VJ_CHECK(rec.roster[r].defeated);
        VJ_CHECK(rec.bosses_defeated == r + 1u);
        VJ_CHECK(rec.phase == Stage6Phase::InterRoundRecovery);
        VJ_CHECK(rec.cheeseburger_available);
        VJ_CHECK(rec.v_film_available);

        Stage6FrameInput pickup{};
        pickup.collect_cheeseburger = true;
        pickup.collect_v_film       = true;
        pickup.proceed_next_round   = true;
        auto next = gauntlet.step_frame(pickup);
        VJ_CHECK(next.player_hp == 100.0f);
        VJ_CHECK(next.vfx_gauge == 100.0f);
        VJ_CHECK(next.cheeseburgers_collected == r + 1u);
        VJ_CHECK(next.v_films_collected == r + 1u);
    }

    // Dark Alastor bonus encounter triggered after Fire Leo
    auto bonus_start = gauntlet.snapshot();
    VJ_CHECK(bonus_start.phase == Stage6Phase::DarkAlastorBonus);
    VJ_CHECK(bonus_start.active_boss == Stage6BossSlot::DarkAlastor);
    VJ_CHECK(bonus_start.dark_alastor_triggered);

    Stage6FrameInput atk{};
    atk.slow_active    = true;
    atk.zoom_active    = true;
    atk.strike_pressed = true;
    (void)gauntlet.step_frame(atk);
    auto win = gauntlet.step_frame(atk);
    VJ_CHECK(win.dark_alastor_defeated);
    VJ_CHECK(win.bosses_defeated == 6u);
    VJ_CHECK(win.phase == Stage6Phase::GauntletCleared);
    VJ_CHECK(gauntlet.is_cleared());
    VJ_CHECK(VjDecompStage6Gauntlet::boss_slot_to_string(Stage6BossSlot::DarkAlastor) == "DarkAlastor");
    VJ_CHECK(VjDecompStage6Gauntlet::phase_to_string(win.phase) == "GauntletCleared");

    std::cout << "VjDecompStage6Gauntlet tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}

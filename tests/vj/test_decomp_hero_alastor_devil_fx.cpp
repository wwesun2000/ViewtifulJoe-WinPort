#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "decompiled/vj_decomp_hero_alastor_devil_fx.hpp"

namespace {

int g_failed = 0;
int g_passed = 0;

void check_true(bool cond, const char* expr, int line) {
    if (!cond) {
        std::fprintf(stderr, "FAIL [line %d]: %s\n", line, expr);
        ++g_failed;
    } else {
        ++g_passed;
    }
}

#define CHECK(expr) check_true(static_cast<bool>(expr), #expr, __LINE__)

} // namespace

int main() {
    using namespace vj::decompiled;

    // 1. Initial state & Slow/Zoom lightning multiplier synergy
    VjDecompHeroAlastorDevilFx fx;
    CHECK(fx.snapshot().hero_id == HeroVarId::Alastor);
    CHECK(fx.snapshot().sword_state == AlastorFxSwordState::InHand);
    CHECK(!fx.snapshot().vortex_active);

    const float m_norm = fx.lightning_multiplier_for_mode(VfxMode::Normal);
    const float m_slow = fx.lightning_multiplier_for_mode(VfxMode::Slow);
    const float m_zoom = fx.lightning_multiplier_for_mode(VfxMode::ZoomIn);
    const float m_sz   = fx.lightning_multiplier_for_mode(VfxMode::SlowZoom);
    CHECK(std::fabs(m_norm - 1.0f) < 1e-4f);
    CHECK(m_slow > m_norm);
    CHECK(m_zoom > m_slow);
    CHECK(m_sz > m_zoom);
    CHECK(std::fabs(m_sz - (1.25f * 1.75f)) < 1e-4f);

    // 2. Round Trip sword projectile: Outbound -> Spinning -> Recalling -> InHand
    fx.set_alastor_position(0.0f, 0.0f);
    CHECK(fx.launch_round_trip(1.0f, 6.0f));
    CHECK(!fx.launch_round_trip(1.0f, 6.0f)); // Already launched
    CHECK(fx.snapshot().sword_state == AlastorFxSwordState::Outbound);

    std::vector<AlastorFxTarget> enemies;
    enemies.push_back(AlastorFxTarget{1u, 6.0f, 0.0f, 500, true});

    // 4 frames outbound at 1.5/frame -> reaches x=6.0 -> Spinning
    for (int i = 0; i < 4; ++i) {
        (void)fx.step_frame(VfxMode::Normal, enemies);
    }
    CHECK(fx.snapshot().sword_state == AlastorFxSwordState::Spinning);
    CHECK(std::fabs(fx.snapshot().sword_x - 6.0f) < 1e-4f);

    // Spin for 24 frames in Normal -> 4 ticks (at 6, 12, 18, 24) -> transitions to Recalling
    uint32_t spin_ticks = 0u;
    for (int i = 0; i < 24; ++i) {
        auto r = fx.step_frame(VfxMode::Normal, enemies);
        spin_ticks += r.sword_ticks_this_frame;
    }
    CHECK(spin_ticks == 4u);
    CHECK(fx.snapshot().sword_state == AlastorFxSwordState::Recalling);
    CHECK(fx.snapshot().total_sword_recalls == 1u);
    CHECK(enemies[0].hp == 500 - 4 * 14);

    // Recall back to Alastor at x=0 -> caught in Hand
    bool caught = false;
    for (int i = 0; i < 10; ++i) {
        auto r = fx.step_frame(VfxMode::Normal, enemies);
        if (r.sword_caught_this_frame) {
            caught = true;
            break;
        }
    }
    CHECK(caught);
    CHECK(fx.snapshot().sword_state == AlastorFxSwordState::InHand);
    CHECK(std::fabs(fx.snapshot().sword_x - 0.0f) < 1e-4f);

    // 3. Manual sword recall mid-flight
    CHECK(fx.launch_round_trip(1.0f, 9.0f));
    (void)fx.step_frame(VfxMode::Normal, enemies);
    CHECK(fx.snapshot().sword_state == AlastorFxSwordState::Outbound);
    CHECK(fx.trigger_sword_recall());
    CHECK(fx.snapshot().sword_state == AlastorFxSwordState::Recalling);
    for (int i = 0; i < 5; ++i) {
        (void)fx.step_frame(VfxMode::Normal, enemies);
    }
    CHECK(fx.snapshot().sword_state == AlastorFxSwordState::InHand);

    // 4. Devil Vortex AoE damage ticks & Slow+Zoom synergy (double uptime + amplified damage)
    fx.reset();
    std::vector<AlastorFxTarget> vortex_enemies;
    vortex_enemies.push_back(AlastorFxTarget{10u, 2.0f, 0.0f, 1000, true});
    vortex_enemies.push_back(AlastorFxTarget{11u, 15.0f, 0.0f, 1000, true}); // Outside vortex radius (4.5)

    CHECK(fx.activate_devil_vortex(0.0f, 0.0f, 18u)); // 18 base frames -> 36 frames under SlowZoom -> 6 ticks
    CHECK(fx.snapshot().vortex_active);

    uint32_t v_ticks = 0u;
    int32_t v_dmg_total = 0;
    for (int i = 0; i < 40; ++i) {
        auto r = fx.step_frame(VfxMode::SlowZoom, vortex_enemies);
        v_ticks += r.vortex_ticks_this_frame;
        v_dmg_total += r.damage_dealt_this_frame;
    }
    CHECK(!fx.snapshot().vortex_active);
    CHECK(v_ticks == 6u); // 36 frames / 6-frame interval = 6 ticks (2x Normal's 3 ticks)
    CHECK(v_dmg_total > 6 * 18 * 2); // SlowZoom multiplier = 2.1875x -> 39 dmg/tick -> 234 total
    CHECK(vortex_enemies[0].pos_x < 2.0f); // Pulled inward by Devil Vortex
    CHECK(vortex_enemies[1].hp == 1000);   // Out-of-range enemy untouched

    // 5. Stinger lightning trail dash across multiple enemies
    std::vector<AlastorFxTarget> stinger_targets;
    stinger_targets.push_back(AlastorFxTarget{20u, 3.0f, 0.5f, 200, true});
    stinger_targets.push_back(AlastorFxTarget{21u, 7.0f, -0.5f, 200, true});
    stinger_targets.push_back(AlastorFxTarget{22u, 5.0f, 4.0f, 200, true}); // Too high (y=4.0 > 1.5)

    const int32_t stinger_dealt = fx.execute_stinger_trail(0.0f, 10.0f, 0.0f, VfxMode::ZoomIn, stinger_targets);
    CHECK(stinger_dealt == 2 * 63); // 36 * 1.75 = 63 per enemy
    CHECK(stinger_targets[0].hp == 200 - 63);
    CHECK(stinger_targets[1].hp == 200 - 63);
    CHECK(stinger_targets[2].hp == 200);
    CHECK(std::fabs(fx.snapshot().sword_x - 10.0f) < 1e-4f);

    std::printf("test_decomp_hero_alastor_devil_fx: %d passed, %d failed\n", g_passed, g_failed);
    return (g_failed == 0) ? EXIT_SUCCESS : EXIT_FAILURE;
}

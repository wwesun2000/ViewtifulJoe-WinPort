#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "decompiled/vj_decomp_destructible_props_fsm.hpp"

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

    // 1. Shocking Pink Slow fuse prolongation (4x slower fuse under Slow)
    VjDecompDestructiblePropsFsm fsm;
    CHECK(fsm.spawn_shocking_pink(101u, 0.0f, 0.0f, 0.0f, 20.0f, 5.0f, 80));
    CHECK(!fsm.spawn_shocking_pink(101u, 1.0f, 0.0f)); // Duplicate ID rejected
    CHECK(fsm.active_prop_count() == 1u);

    // Step 20 frames in Slow: fuse decreases by 20 * 0.25 = 5.0 -> 15.0 left, NOT detonated
    for (int i = 0; i < 20; ++i) {
        auto sum = fsm.step_frame(VfxMode::Slow);
        CHECK(sum.detonations_count == 0u);
    }
    const auto* bomb_slow = fsm.find_prop(101u);
    CHECK(bomb_slow != nullptr);
    CHECK(bomb_slow->state == PropFsmState::Armed);
    CHECK(std::fabs(bomb_slow->fuse_frames_left - 15.0f) < 1e-4f);

    // Step 15 frames in Normal -> detonates on the 15th frame
    uint32_t dets_in_normal = 0u;
    for (int i = 0; i < 15; ++i) {
        auto sum = fsm.step_frame(VfxMode::Normal);
        dets_in_normal += sum.detonations_count;
    }
    CHECK(dets_in_normal == 1u);
    CHECK(fsm.find_prop(101u)->state == PropFsmState::Detonated);
    CHECK(fsm.total_detonations() == 1ull);
    CHECK(fsm.active_prop_count() == 0u);

    // 2. Zoom blast radius amplification (radius doubles: 5.0 -> 10.0)
    fsm.reset();
    CHECK(fsm.spawn_shocking_pink(201u, 0.0f, 0.0f, 0.0f, 2.0f, 5.0f, 80));
    ColSolveBoxEntity distant_enemy{};
    distant_enemy.entity_id = 9001u;
    distant_enemy.faction = ColSolveFaction::Enemy;
    distant_enemy.bounds = ColSolveAabb{7.5f, 8.5f, -0.5f, 0.5f, -1.0f, 1.0f}; // center x=8.0
    distant_enemy.active = true;
    std::vector<ColSolveBoxEntity> targets{distant_enemy};

    // Normal blast radius 5.0 misses x=8.0
    auto s1 = fsm.step_frame(VfxMode::Normal, targets);
    CHECK(s1.detonations_count == 0u);
    auto s2 = fsm.step_frame(VfxMode::Normal, targets);
    CHECK(s2.detonations_count == 1u);
    CHECK(s2.detonation_events.size() == 1u);
    CHECK(std::fabs(s2.detonation_events[0].effective_radius - 5.0f) < 1e-4f);
    CHECK(s2.detonation_events[0].effective_damage == 80);
    CHECK(s2.detonation_events[0].actors_hit == 0u);

    // Zoom blast radius 10.0 hits x=8.0 and amplifies damage 1.75x (80 -> 140)
    fsm.reset();
    CHECK(fsm.spawn_shocking_pink(202u, 0.0f, 0.0f, 0.0f, 1.0f, 5.0f, 80));
    auto sz = fsm.step_frame(VfxMode::ZoomIn, targets);
    CHECK(sz.detonations_count == 1u);
    CHECK(std::fabs(sz.detonation_events[0].effective_radius - 10.0f) < 1e-4f);
    CHECK(sz.detonation_events[0].effective_damage == 140);
    CHECK(sz.detonation_events[0].actors_hit == 1u);

    // 3. Chain detonation across ExplosiveBarrels + ShockingPink + CatapultSwitch
    fsm.reset();
    CHECK(fsm.spawn_barrel(301u, 0.0f, 0.0f, 0.0f, 4.5f, 60));
    CHECK(fsm.spawn_barrel(302u, 4.0f, 0.0f, 0.0f, 4.5f, 60));
    CHECK(fsm.spawn_shocking_pink(303u, 8.0f, 0.0f, 0.0f, 60.0f, 5.0f, 80));
    CHECK(fsm.spawn_catapult_switch(304u, 12.0f, 0.0f, 0.0f));

    CHECK(fsm.strike_prop(301u, 35, VfxMode::Normal)); // Lethal strike arms barrel 301 for immediate blast
    auto chain_sum = fsm.step_frame(VfxMode::Normal);
    CHECK(chain_sum.detonations_count == 3u);
    CHECK(chain_sum.max_chain_reached == 2u);
    CHECK(chain_sum.switches_activated == 1u);
    CHECK(fsm.total_chain_reactions() == 2u);
    CHECK(fsm.find_prop(301u)->state == PropFsmState::Detonated);
    CHECK(fsm.find_prop(302u)->state == PropFsmState::Detonated);
    CHECK(fsm.find_prop(303u)->state == PropFsmState::Detonated);
    CHECK(fsm.find_prop(304u)->state == PropFsmState::Activated);
    CHECK(fsm.find_prop(304u)->switch_triggered);

    // 4. Mach Speed flying car / hydrant launch into barrel & catapult switch
    fsm.reset();
    CHECK(fsm.spawn_launchable_prop(401u, PropFsmKind::FlyingCar, 0.0f, 1.0f, 0.0f));
    CHECK(fsm.spawn_catapult_switch(402u, 18.0f, 9.0f, 0.0f));
    CHECK(!fsm.spawn_launchable_prop(403u, PropFsmKind::ExplosiveBarrel, 0.0f, 0.0f)); // Invalid kind rejected

    CHECK(fsm.strike_prop(401u, 20, VfxMode::MachSpeed, 1.0f));
    CHECK(fsm.find_prop(401u)->state == PropFsmState::Launched);
    auto launch_step = fsm.step_frame(VfxMode::MachSpeed);
    CHECK(launch_step.launched_impacts == 1u);
    CHECK(launch_step.switches_activated == 1u);
    CHECK(fsm.find_prop(401u)->state == PropFsmState::Destroyed);
    CHECK(fsm.find_prop(402u)->switch_triggered);

    std::printf("test_decomp_destructible_props_fsm: %d passed, %d failed\n", g_passed, g_failed);
    return (g_failed == 0) ? EXIT_SUCCESS : EXIT_FAILURE;
}

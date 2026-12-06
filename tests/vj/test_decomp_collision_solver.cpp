#include "vj_decomp_collision_solver.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <vector>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check_true(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_EXPECT(expr) check_true(static_cast<bool>(expr), #expr, __LINE__)

void test_swept_aabb_tunneling_prevention_and_z_lane() {
    // Fast projectile box at x=[0,1] moving +50 units across thin wall at x=[20,21]
    vj::decompiled::ColSolveAabb bullet{0.0f, 1.0f, 4.0f, 5.0f, -0.5f, 0.5f};
    vj::decompiled::ColSolveAabb target{20.0f, 21.0f, 3.0f, 7.0f, -0.5f, 0.5f};

    // Static overlap is false, but swept segment catches impact at toi = 19/50 = 0.38
    VJ_EXPECT(!vj::decompiled::VjDecompCollisionSolver::overlaps_aabb_25d(bullet, target));
    const auto hit = vj::decompiled::VjDecompCollisionSolver::sweep_aabb_against_target(bullet, 50.0f, 0.0f, target, 42u);
    VJ_EXPECT(hit.hit);
    VJ_EXPECT(hit.entity_id == 42u);
    VJ_EXPECT(std::fabs(hit.toi - 0.38f) < 1e-4f);

    // Different Z-lane misses cleanly
    vj::decompiled::ColSolveAabb bg_target = target;
    bg_target.lo_z = 5.0f;
    bg_target.hi_z = 6.0f;
    const auto z_miss = vj::decompiled::VjDecompCollisionSolver::sweep_aabb_against_target(bullet, 50.0f, 0.0f, bg_target, 43u);
    VJ_EXPECT(!z_miss.hit);
}

void test_slow_projectile_deflection_and_hitstop() {
    vj::decompiled::VjDecompCollisionSolver solver;
    vj::decompiled::ColSolveAabb punch{4.0f, 8.0f, 0.0f, 4.0f, -1.0f, 1.0f};

    vj::decompiled::ColSolveProjectile bullet{};
    bullet.proj_id     = 100u;
    bullet.owner       = vj::decompiled::ColSolveFaction::Enemy;
    bullet.pos_x       = 6.0f;
    bullet.pos_y       = 2.0f;
    bullet.pos_z       = 0.0f;
    bullet.vel_x       = -10.0f;
    bullet.vel_y       = 0.0f;
    bullet.damage      = 20;

    // Without Slow, reflection fails
    VJ_EXPECT(!solver.try_reflect_projectile(bullet, punch, false, false));
    VJ_EXPECT(bullet.owner == vj::decompiled::ColSolveFaction::Enemy);

    // With Slow + Zoom, ownership flips Enemy -> Hero, velocity reverses & amplifies, hit-stop engages
    VJ_EXPECT(solver.try_reflect_projectile(bullet, punch, true, true));
    VJ_EXPECT(bullet.owner == vj::decompiled::ColSolveFaction::Hero);
    VJ_EXPECT(bullet.reflected);
    VJ_EXPECT(std::fabs(bullet.vel_x - 18.0f) < 1e-4f);
    VJ_EXPECT(bullet.damage == 50); // 20 * 2.5
    VJ_EXPECT(solver.total_reflections() == 1ull);
    VJ_EXPECT(solver.is_in_hitstop());
    VJ_EXPECT(solver.hitstop_frames_left() == 8u);

    // Step 8 hit-stop frames -> unfreezes on 9th call
    for (int i = 0; i < 8; ++i) {
        VJ_EXPECT(solver.step_hitstop_frame());
    }
    VJ_EXPECT(!solver.is_in_hitstop());
    VJ_EXPECT(!solver.step_hitstop_frame());
}

void test_floor_one_way_platforms_and_multi_target_ordering() {
    std::vector<vj::decompiled::ColSolvePlatform> plats = {
        {-100.0f, 100.0f, 0.0f, false}, // solid ground floor at y=0
        {10.0f, 30.0f, 15.0f, true}     // one-way platform at y=15
    };

    // Rising through one-way platform (vel_y > 0) does NOT snap
    const auto rise = vj::decompiled::VjDecompCollisionSolver::resolve_platform_snap(20.0f, 13.0f, 16.0f, 3.0f, plats);
    VJ_EXPECT(!rise.landed);
    VJ_EXPECT(std::fabs(rise.snapped_y - 16.0f) < 1e-4f);

    // Falling onto one-way platform from y=17 to y=14 snaps to y=15
    const auto land_ow = vj::decompiled::VjDecompCollisionSolver::resolve_platform_snap(20.0f, 17.0f, 14.0f, -3.0f, plats);
    VJ_EXPECT(land_ow.landed);
    VJ_EXPECT(std::fabs(land_ow.snapped_y - 15.0f) < 1e-4f);

    // Penetrating solid floor at y=-2 clamps to y=0
    const auto floor_clamp = vj::decompiled::VjDecompCollisionSolver::resolve_platform_snap(0.0f, 1.0f, -2.0f, -3.0f, plats);
    VJ_EXPECT(floor_clamp.landed);
    VJ_EXPECT(std::fabs(floor_clamp.snapped_y - 0.0f) < 1e-4f);

    // Multi-target overlap sorted by proximity to hitbox center (cx = 5.0), ignoring same-faction
    vj::decompiled::ColSolveAabb hitbox{0.0f, 10.0f, 0.0f, 5.0f, -1.0f, 1.0f};
    std::vector<vj::decompiled::ColSolveBoxEntity> hurtboxes = {
        {10u, vj::decompiled::ColSolveFaction::Enemy, {8.0f, 10.0f, 0.0f, 4.0f, -1.0f, 1.0f}, true}, // cx=9 (dist 4)
        {20u, vj::decompiled::ColSolveFaction::Hero,  {4.5f, 5.5f,  0.0f, 4.0f, -1.0f, 1.0f}, true}, // ally ignored
        {30u, vj::decompiled::ColSolveFaction::Enemy, {4.5f, 5.5f,  0.0f, 4.0f, -1.0f, 1.0f}, true}, // cx=5 (dist 0)
        {40u, vj::decompiled::ColSolveFaction::Enemy, {2.0f, 4.0f,  0.0f, 4.0f, -1.0f, 1.0f}, true}  // cx=3 (dist 2)
    };
    const auto ids = vj::decompiled::VjDecompCollisionSolver::query_overlapping_targets(
        hitbox, vj::decompiled::ColSolveFaction::Hero, hurtboxes
    );
    VJ_EXPECT(ids.size() == 3u);
    VJ_EXPECT(ids[0] == 30u);
    VJ_EXPECT(ids[1] == 40u);
    VJ_EXPECT(ids[2] == 10u);
}

} // namespace

int main() {
    test_swept_aabb_tunneling_prevention_and_z_lane();
    test_slow_projectile_deflection_and_hitstop();
    test_floor_one_way_platforms_and_multi_target_ordering();

    std::cout << "test_decomp_collision_solver: " << g_assertions << " assertions, "
              << g_failures << " failures.\n";
    return (g_failures == 0) ? 0 : 1;
}

#include "decompiled/vj_decomp_hero_captain_blue_fx.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::fprintf(stderr, "[FAIL] line %d: %s\n", line, expr);
    }
}

#define VJ_CHECK(expr) check((expr), #expr, __LINE__)

} // namespace

int main() {
    using namespace vj::decompiled;

    VjDecompHeroCaptainBlueFx fx{};
    std::vector<CapBlueEnemyTarget> enemies;

    // 1. Aerial Mach-Hover altitude hold & VFX drain
    fx.set_altitude(3.2f);
    CapBlueStepInput hover_in{};
    hover_in.airborne         = true;
    hover_in.hold_mach_hover  = true;
    hover_in.desired_altitude = 3.2f;

    CapBlueStepResult r{};
    for (int i = 0; i < 20; ++i) {
        r = fx.step_frame(hover_in, enemies);
    }
    VJ_CHECK(r.hovering);
    VJ_CHECK(!r.grounded);
    VJ_CHECK(std::fabs(r.altitude - 3.2f) < 0.05f);
    VJ_CHECK(std::fabs(r.vertical_velocity) < 0.001f);
    VJ_CHECK(r.vfx_gauge < 100.0f && r.vfx_gauge > 90.0f);
    VJ_CHECK(!r.burned_out);

    // 2. Shock-trap chain stun across 4 clustered enemies (respecting max_chain_targets = 4)
    enemies = {
        { 1u, 1.0f, 0.0f, 100, 0u, true },
        { 2u, 4.0f, 0.0f, 100, 0u, true },
        { 3u, 7.5f, 0.0f, 100, 0u, true },
        { 4u, 11.0f, 0.0f, 100, 0u, true },
        { 5u, 14.5f, 0.0f, 100, 0u, true } // 5th enemy exceeds max_chain_targets=4
    };

    fx.set_altitude(0.0f);
    CapBlueStepInput trap_in{};
    trap_in.airborne           = false;
    trap_in.trigger_shock_trap = true;
    trap_in.hero_pos_x         = 0.5f;

    r = fx.step_frame(trap_in, enemies);
    VJ_CHECK(r.traps_armed == 1u);
    VJ_CHECK(r.traps_triggered == 1u);
    VJ_CHECK(r.last_chain_count == 4u);
    VJ_CHECK(fx.max_recorded_chain() == 4u);
    VJ_CHECK(r.total_lightning_damage > 90);
    VJ_CHECK(enemies[0].stun_frames == 90u);
    VJ_CHECK(enemies[1].stun_frames > 0u && enemies[1].stun_frames < 90u);
    VJ_CHECK(enemies[2].stun_frames > 0u);
    VJ_CHECK(enemies[3].stun_frames > 0u);
    VJ_CHECK(enemies[4].stun_frames == 0u); // untouched beyond cap
    VJ_CHECK(enemies[0].hp == 70);          // 100 - 30
    VJ_CHECK(enemies[4].hp == 100);

    // 3. Homing Thunder Orb spawn, tracking & detonation
    enemies = { { 10u, 2.0f, 2.0f, 80, 0u, true } };
    fx.set_altitude(2.0f);
    CapBlueStepInput orb_in{};
    orb_in.airborne            = true;
    orb_in.hold_mach_hover     = true;
    orb_in.trigger_thunder_orb = true;
    orb_in.hero_pos_x          = 0.0f;
    orb_in.desired_altitude    = 2.0f;

    r = fx.step_frame(orb_in, enemies);
    VJ_CHECK(r.orbs_spawned == 1u);
    VJ_CHECK(fx.active_orb_count() == 1u);

    orb_in.trigger_thunder_orb = false;
    uint32_t detonated = 0u;
    for (int i = 0; i < 15; ++i) {
        r = fx.step_frame(orb_in, enemies);
        detonated += r.orbs_detonated;
    }
    VJ_CHECK(detonated == 1u);
    VJ_CHECK(fx.active_orb_count() == 0u);
    VJ_CHECK(enemies[0].hp == 56); // 80 - 24
    VJ_CHECK(enemies[0].stun_frames > 0u);

    // 4. Burnout drop & full ground recovery
    fx.set_altitude(3.5f);
    fx.force_vfx_gauge(0.20f); // below hover_vfx_drain_frame (0.35f)
    r = fx.step_frame(hover_in, enemies);
    VJ_CHECK(r.burnout_drop_triggered);
    VJ_CHECK(r.burned_out);
    VJ_CHECK(!r.hovering);
    VJ_CHECK(r.altitude < 3.5f); // gravity immediately pulls Captain Blue down

    bool recovered = false;
    bool hit_ground = false;
    for (int i = 0; i < 200; ++i) {
        r = fx.step_frame(hover_in, enemies);
        if (r.grounded) hit_ground = true;
        if (r.burnout_recovered) {
            recovered = true;
            break;
        }
    }
    VJ_CHECK(hit_ground);
    VJ_CHECK(recovered);
    VJ_CHECK(!fx.is_burned_out());
    VJ_CHECK(fx.vfx_gauge() >= fx.vfx_capacity() * fx.config().burnout_recovery_ratio);

    // After recovery, Mach-Hover works again
    fx.set_altitude(2.5f);
    r = fx.step_frame(hover_in, enemies);
    VJ_CHECK(r.hovering && !r.burned_out);

    std::printf("test_decomp_hero_captain_blue_fx: %d assertions, %d failures\n", g_assertions, g_failures);
    return (g_failures == 0 && g_assertions >= 25) ? EXIT_SUCCESS : EXIT_FAILURE;
}

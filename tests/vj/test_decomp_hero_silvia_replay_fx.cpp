#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "decompiled/vj_decomp_hero_silvia_replay_fx.hpp"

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

    // 1. Initial state & escalating curve invariants
    VjDecompHeroSilviaReplayFx fx;
    CHECK(fx.snapshot().hero_id == HeroVarId::Silvia);
    CHECK(fx.snapshot().phase == SilviaReplayPhase::Idle);
    CHECK(std::fabs(fx.snapshot().gauge_remaining - 100.0f) < 1e-4f);
    CHECK(VjDecompHeroSilviaReplayFx::damage_scale_for_echo(1u) < VjDecompHeroSilviaReplayFx::damage_scale_for_echo(2u));
    CHECK(VjDecompHeroSilviaReplayFx::damage_scale_for_echo(2u) < VjDecompHeroSilviaReplayFx::damage_scale_for_echo(3u));
    CHECK(VjDecompHeroSilviaReplayFx::radius_scale_for_echo(1u) < VjDecompHeroSilviaReplayFx::radius_scale_for_echo(3u));
    CHECK(VjDecompHeroSilviaReplayFx::vpoint_scale_for_echo(3u) > 2.5f);

    // 2. Normal 3-echo cadence (8-frame spacing), projectile deflection & V-Point bonuses
    std::vector<SilviaReplayTarget> targets;
    targets.push_back(SilviaReplayTarget{1u, 2.0f, 0.0f, 200, false, false, true}); // Enemy in range of all 3 echoes
    targets.push_back(SilviaReplayTarget{2u, 4.8f, 0.0f, 100, false, false, true}); // Enemy only hit by Echo 3 (radius 5.25)
    targets.push_back(SilviaReplayTarget{3u, 3.0f, 0.0f, 1, true, false, true});    // Enemy projectile deflected by Echo 1

    CHECK(fx.begin_pose_capture(0.0f, 0.0f, 20, 3.5f, 100u));
    CHECK(fx.snapshot().phase == SilviaReplayPhase::CapturingPose);
    CHECK(fx.release_replay_burst());
    CHECK(fx.snapshot().phase == SilviaReplayPhase::Replaying);

    std::vector<SilviaReplayEchoEvent> fired;
    for (int f = 0; f < 25; ++f) {
        auto step = fx.step_frame(VfxMode::Normal, targets);
        if (step.echo_fired_this_frame) {
            fired.push_back(step.echo_event);
        }
    }

    CHECK(fired.size() == 3u);
    CHECK(fired[0].echo_index == 1u);
    CHECK(fired[1].echo_index == 2u);
    CHECK(fired[2].echo_index == 3u);
    CHECK((fired[1].trigger_frame - fired[0].trigger_frame) == 8ull);
    CHECK((fired[2].trigger_frame - fired[1].trigger_frame) == 8ull);

    // Escalating damage: 20 -> 25 -> 32
    CHECK(fired[0].effective_damage == 20);
    CHECK(fired[1].effective_damage == 25);
    CHECK(fired[2].effective_damage == 32);

    // Echo 1 hits enemy 1 + deflects projectile 3; Echo 2 hits enemy 1; Echo 3 expands radius to hit enemy 1 + enemy 2
    CHECK(fired[0].enemies_hit == 1u);
    CHECK(fired[0].projectiles_deflected == 1u);
    CHECK(targets[2].deflected);
    CHECK(fired[1].enemies_hit == 1u);
    CHECK(fired[2].enemies_hit == 2u);

    // V-Points multiplied per echo: Echo 1 = 100*2*1.5 = 300, Echo 2 = 100*1*2.0 = 200, Echo 3 = 100*2*3.0 = 600 -> 1100
    CHECK(fired[0].v_points_awarded == 300u);
    CHECK(fired[1].v_points_awarded == 200u);
    CHECK(fired[2].v_points_awarded == 600u);
    CHECK(fx.snapshot().total_v_points_earned == 1100ull);
    CHECK(fx.snapshot().phase == SilviaReplayPhase::Idle);
    CHECK(fx.snapshot().gauge_remaining < 100.0f);
    CHECK(fired[2].particle_desc.kind == ComicEffectKind::ImpactStarburst);

    // 3. Slow+Zoom cadence (16-frame spacing) & Zoom damage/V-Point amplification
    fx.reset(100.0f);
    std::vector<SilviaReplayTarget> zoom_targets;
    zoom_targets.push_back(SilviaReplayTarget{10u, 1.0f, 0.0f, 500, false, false, true});

    CHECK(fx.begin_pose_capture(0.0f, 0.0f, 20, 3.5f, 100u));
    CHECK(fx.release_replay_burst());

    std::vector<SilviaReplayEchoEvent> sz_fired;
    for (int f = 0; f < 40; ++f) {
        auto step = fx.step_frame(VfxMode::SlowZoom, zoom_targets);
        if (step.echo_fired_this_frame) {
            sz_fired.push_back(step.echo_event);
        }
    }
    CHECK(sz_fired.size() == 3u);
    CHECK((sz_fired[1].trigger_frame - sz_fired[0].trigger_frame) == 16ull);
    CHECK((sz_fired[2].trigger_frame - sz_fired[1].trigger_frame) == 16ull);
    CHECK(sz_fired[0].effective_damage == 30); // 20 * 1.0 * 1.5
    CHECK(sz_fired[2].effective_damage == 48); // 20 * 1.6 * 1.5
    CHECK(sz_fired[2].v_points_awarded == 450u); // 100 * 3.0 * 1.5

    // 4. Low gauge rejection & mid-replay burnout
    fx.reset(5.0f); // Below min_activation_gauge (10.0)
    CHECK(!fx.begin_pose_capture(0.0f, 0.0f));

    fx.reset(11.0f); // Enough to start, burns out before all 3 echoes complete
    CHECK(fx.begin_pose_capture(0.0f, 0.0f));
    CHECK(fx.release_replay_burst());
    std::vector<SilviaReplayTarget> empty_targets;
    for (int f = 0; f < 25; ++f) {
        (void)fx.step_frame(VfxMode::Normal, empty_targets);
    }
    CHECK(fx.snapshot().phase == SilviaReplayPhase::BurnedOut);
    CHECK(fx.snapshot().echoes_fired_in_cycle < 3u);

    std::printf("test_decomp_hero_silvia_replay_fx: %d passed, %d failed\n", g_passed, g_failed);
    return (g_failed == 0) ? EXIT_SUCCESS : EXIT_FAILURE;
}

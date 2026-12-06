#include <cstdio>
#include <cstdlib>

#include "decompiled/vj_decomp_ai_director_pacing.hpp"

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

    // 1. Difficulty scaling budget checks across all 5 difficulties
    const auto b_sweet = VjDecompAiDirectorPacing::budget_for_difficulty(StageDifficulty::Sweet);
    const auto b_kids = VjDecompAiDirectorPacing::budget_for_difficulty(StageDifficulty::Kids);
    const auto b_adult = VjDecompAiDirectorPacing::budget_for_difficulty(StageDifficulty::Adult);
    const auto b_vrated = VjDecompAiDirectorPacing::budget_for_difficulty(StageDifficulty::VRated);
    const auto b_ultra = VjDecompAiDirectorPacing::budget_for_difficulty(StageDifficulty::UltraVRated);

    CHECK(b_sweet.max_total_attackers == 1u);
    CHECK(b_sweet.max_offscreen_attackers == 0u);
    CHECK(b_kids.max_total_attackers == 2u);
    CHECK(b_kids.max_offscreen_attackers == 0u);
    CHECK(b_adult.max_total_attackers == 2u);
    CHECK(b_adult.max_offscreen_attackers == 1u);
    CHECK(b_vrated.max_total_attackers == 3u);
    CHECK(b_vrated.max_offscreen_attackers == 1u);
    CHECK(b_ultra.max_total_attackers == 4u);
    CHECK(b_ultra.max_offscreen_attackers == 2u);
    CHECK(b_ultra.token_cooldown_frames < b_adult.token_cooldown_frames);
    CHECK(b_ultra.enemy_aggression_scale > b_sweet.enemy_aggression_scale);

    // 2. Arena encounter sealing, attacker token caps (on-screen & off-screen)
    VjDecompAiDirectorPacing dir;
    dir.reset(StageDifficulty::Adult);
    dir.set_par_targets(60u, 1000u);

    AiDirWaveSpec w0{};
    w0.wave_index = 0u;
    w0.enemies.push_back(AiDirWaveEnemySpec{10u, EnemyDodgeArchetype::Bianky, 1.0f, false});
    w0.enemies.push_back(AiDirWaveEnemySpec{11u, EnemyDodgeArchetype::Joker, 4.0f, false});
    w0.enemies.push_back(AiDirWaveEnemySpec{12u, EnemyDodgeArchetype::Cromarty, 15.0f, true});
    w0.enemies.push_back(AiDirWaveEnemySpec{13u, EnemyDodgeArchetype::Gelhart, 18.0f, true});
    CHECK(dir.add_wave(w0));

    AiDirWaveSpec w1{};
    w1.wave_index = 1u;
    w1.enemies.push_back(AiDirWaveEnemySpec{20u, EnemyDodgeArchetype::Rosky, 6.0f, false});
    CHECK(dir.add_wave(w1));

    CHECK(dir.start_arena_encounter());
    auto snap = dir.snapshot();
    CHECK(snap.barrier_sealed);
    CHECK(snap.arena_state == AiDirArenaState::SealedCombat);
    CHECK(snap.alive_enemies == 4u);

    // Adult cap: max_total=2, max_offscreen=1
    CHECK(dir.request_attack_token(12u, 20u)); // 1st off-screen succeeds
    CHECK(!dir.request_attack_token(13u, 20u)); // 2nd off-screen rejected (off-screen cap = 1)
    CHECK(dir.request_attack_token(10u, 20u)); // 2nd total (on-screen) succeeds
    CHECK(!dir.request_attack_token(11u, 20u)); // 3rd total rejected (total cap = 2)
    CHECK(dir.snapshot().active_total_tokens == 2u);
    CHECK(dir.snapshot().active_offscreen_tokens == 1u);

    // Release token on enemy 10 -> enemy 11 can acquire immediately
    CHECK(dir.release_attack_token(10u));
    CHECK(dir.request_attack_token(11u, 20u));
    CHECK(!dir.request_attack_token(10u, 20u)); // Enemy 10 on cooldown

    // 3. Wave progression & barrier unlock ONLY on last-enemy KO of final wave
    CHECK(dir.notify_enemy_ko(10u, 300u));
    CHECK(dir.notify_enemy_ko(11u, 300u));
    CHECK(dir.notify_enemy_ko(12u, 300u));
    CHECK(dir.snapshot().barrier_sealed);
    CHECK(dir.notify_enemy_ko(13u, 300u)); // Wave 0 cleared -> enters WaveTransition
    CHECK(dir.snapshot().arena_state == AiDirArenaState::WaveTransition);
    CHECK(dir.snapshot().barrier_sealed);

    for (int i = 0; i < 15; ++i) {
        dir.step_frame();
    }
    CHECK(dir.snapshot().arena_state == AiDirArenaState::SealedCombat);
    CHECK(dir.snapshot().current_wave_index == 1u);
    CHECK(dir.snapshot().alive_enemies == 1u);

    // Final enemy KO unlocks barrier
    CHECK(dir.notify_enemy_ko(20u, 500u));
    CHECK(dir.snapshot().arena_state == AiDirArenaState::BarrierUnlocked);
    CHECK(!dir.snapshot().barrier_sealed);
    CHECK(dir.snapshot().total_enemies_defeated == 5u);

    // 4. Par-time / damage / V-Points rank grading feedback
    auto fb_rainbow = dir.evaluate_pacing_feedback();
    CHECK(fb_rainbow.ahead_of_par);
    CHECK(fb_rainbow.time_rank == ClearRank::V);
    CHECK(fb_rainbow.defense_rank == ClearRank::V);
    CHECK(fb_rainbow.v_points_rank == ClearRank::V);
    CHECK(fb_rainbow.projected_rank == ClearRank::RainbowV);

    StageClearMetrics slow_hurt{};
    slow_hurt.clear_time_seconds = 130u; // > 200% of 60s -> D
    slow_hurt.damage_taken = 60u;
    slow_hurt.v_points = 400u;
    slow_hurt.continues_used = 1u;
    auto fb_low = dir.evaluate_metrics(slow_hurt);
    CHECK(!fb_low.ahead_of_par);
    CHECK(fb_low.time_rank == ClearRank::D);
    CHECK(fb_low.defense_rank == ClearRank::C);
    CHECK(fb_low.projected_rank == ClearRank::D);

    // 5. Kids difficulty forbids off-screen attackers completely
    dir.set_difficulty(StageDifficulty::Kids);
    CHECK(dir.snapshot().budget.max_offscreen_attackers == 0u);

    std::printf("test_decomp_ai_director_pacing: %d passed, %d failed\n", g_passed, g_failed);
    return (g_failed == 0) ? EXIT_SUCCESS : EXIT_FAILURE;
}

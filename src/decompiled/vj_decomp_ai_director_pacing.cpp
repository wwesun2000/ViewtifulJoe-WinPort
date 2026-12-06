#include "decompiled/vj_decomp_ai_director_pacing.hpp"

namespace vj::decompiled {

AiDirDifficultyBudget VjDecompAiDirectorPacing::budget_for_difficulty(StageDifficulty diff) noexcept {
    AiDirDifficultyBudget b{};
    b.difficulty = diff;
    switch (diff) {
        case StageDifficulty::Sweet:
            b.max_total_attackers = 1u;
            b.max_offscreen_attackers = 0u;
            b.token_cooldown_frames = 75u;
            b.enemy_aggression_scale = 0.65f;
            break;
        case StageDifficulty::Kids:
            b.max_total_attackers = 2u;
            b.max_offscreen_attackers = 0u;
            b.token_cooldown_frames = 60u;
            b.enemy_aggression_scale = 0.85f;
            break;
        case StageDifficulty::Adult:
            b.max_total_attackers = 2u;
            b.max_offscreen_attackers = 1u;
            b.token_cooldown_frames = 45u;
            b.enemy_aggression_scale = 1.00f;
            break;
        case StageDifficulty::VRated:
            b.max_total_attackers = 3u;
            b.max_offscreen_attackers = 1u;
            b.token_cooldown_frames = 30u;
            b.enemy_aggression_scale = 1.25f;
            break;
        case StageDifficulty::UltraVRated:
            b.max_total_attackers = 4u;
            b.max_offscreen_attackers = 2u;
            b.token_cooldown_frames = 18u;
            b.enemy_aggression_scale = 1.50f;
            break;
        default:
            b.max_total_attackers = 2u;
            b.max_offscreen_attackers = 1u;
            b.token_cooldown_frames = 45u;
            b.enemy_aggression_scale = 1.00f;
            break;
    }
    return b;
}

void VjDecompAiDirectorPacing::reset(StageDifficulty difficulty) {
    difficulty_ = difficulty;
    budget_ = budget_for_difficulty(difficulty);
    arena_state_ = AiDirArenaState::Idle;
    par_time_seconds_ = 60u;
    par_v_points_ = 2000u;
    waves_.clear();
    current_wave_index_ = 0u;
    wave_transition_frames_ = 0u;
    active_enemies_.clear();
    total_enemies_defeated_ = 0u;
    total_frames_elapsed_ = 0ull;
    damage_taken_ = 0u;
    v_points_earned_ = 0u;
    continues_used_ = 0u;
}

void VjDecompAiDirectorPacing::set_difficulty(StageDifficulty difficulty) noexcept {
    difficulty_ = difficulty;
    budget_ = budget_for_difficulty(difficulty);
}

void VjDecompAiDirectorPacing::set_par_targets(uint32_t par_time_seconds, uint32_t par_v_points) noexcept {
    par_time_seconds_ = (par_time_seconds > 0u) ? par_time_seconds : 1u;
    par_v_points_ = (par_v_points > 0u) ? par_v_points : 1u;
}

bool VjDecompAiDirectorPacing::add_wave(const AiDirWaveSpec& wave) {
    if (wave.enemies.empty()) {
        return false;
    }
    waves_.push_back(wave);
    return true;
}

void VjDecompAiDirectorPacing::spawn_current_wave() {
    active_enemies_.clear();
    if (current_wave_index_ >= waves_.size()) {
        arena_state_ = AiDirArenaState::BarrierUnlocked;
        return;
    }
    const auto& spec = waves_[current_wave_index_];
    active_enemies_.reserve(spec.enemies.size());
    for (const auto& e : spec.enemies) {
        AiDirActiveEnemy active{};
        active.enemy_id = e.enemy_id;
        active.archetype = e.archetype;
        active.alive = true;
        active.offscreen = e.offscreen;
        active.holds_attack_token = false;
        active.token_frames_left = 0u;
        active.cooldown_frames_left = 0u;
        active_enemies_.push_back(active);
    }
    arena_state_ = AiDirArenaState::SealedCombat;
}

bool VjDecompAiDirectorPacing::start_arena_encounter() {
    if (waves_.empty()) {
        return false;
    }
    current_wave_index_ = 0u;
    wave_transition_frames_ = 0u;
    total_enemies_defeated_ = 0u;
    total_frames_elapsed_ = 0ull;
    damage_taken_ = 0u;
    v_points_earned_ = 0u;
    continues_used_ = 0u;
    spawn_current_wave();
    return true;
}

AiDirActiveEnemy* VjDecompAiDirectorPacing::find_enemy_mut(uint32_t enemy_id) noexcept {
    for (auto& e : active_enemies_) {
        if (e.enemy_id == enemy_id) {
            return &e;
        }
    }
    return nullptr;
}

const AiDirActiveEnemy* VjDecompAiDirectorPacing::find_enemy(uint32_t enemy_id) const noexcept {
    for (const auto& e : active_enemies_) {
        if (e.enemy_id == enemy_id) {
            return &e;
        }
    }
    return nullptr;
}

uint32_t VjDecompAiDirectorPacing::count_active_tokens(bool offscreen_only) const noexcept {
    uint32_t count = 0u;
    for (const auto& e : active_enemies_) {
        if (e.alive && e.holds_attack_token) {
            if (!offscreen_only || e.offscreen) {
                ++count;
            }
        }
    }
    return count;
}

bool VjDecompAiDirectorPacing::request_attack_token(uint32_t enemy_id, uint32_t duration_frames) noexcept {
    if (arena_state_ != AiDirArenaState::SealedCombat) {
        return false;
    }
    AiDirActiveEnemy* e = find_enemy_mut(enemy_id);
    if (e == nullptr || !e->alive || e->holds_attack_token || e->cooldown_frames_left > 0u) {
        return false;
    }

    const uint32_t total_active = count_active_tokens(false);
    if (total_active >= budget_.max_total_attackers) {
        return false;
    }

    if (e->offscreen) {
        const uint32_t offscreen_active = count_active_tokens(true);
        if (offscreen_active >= budget_.max_offscreen_attackers) {
            return false;
        }
    }

    e->holds_attack_token = true;
    e->token_frames_left = (duration_frames > 0u) ? duration_frames : 36u;
    return true;
}

bool VjDecompAiDirectorPacing::release_attack_token(uint32_t enemy_id) noexcept {
    AiDirActiveEnemy* e = find_enemy_mut(enemy_id);
    if (e == nullptr || !e->holds_attack_token) {
        return false;
    }
    e->holds_attack_token = false;
    e->token_frames_left = 0u;
    e->cooldown_frames_left = budget_.token_cooldown_frames;
    return true;
}

bool VjDecompAiDirectorPacing::set_enemy_offscreen(uint32_t enemy_id, bool offscreen) noexcept {
    AiDirActiveEnemy* e = find_enemy_mut(enemy_id);
    if (e == nullptr || !e->alive) {
        return false;
    }
    e->offscreen = offscreen;
    if (offscreen && e->holds_attack_token && count_active_tokens(true) > budget_.max_offscreen_attackers) {
        e->holds_attack_token = false;
        e->token_frames_left = 0u;
    }
    return true;
}

bool VjDecompAiDirectorPacing::notify_enemy_ko(uint32_t enemy_id, uint32_t v_points_reward) {
    if (arena_state_ != AiDirArenaState::SealedCombat) {
        return false;
    }
    AiDirActiveEnemy* e = find_enemy_mut(enemy_id);
    if (e == nullptr || !e->alive) {
        return false;
    }

    e->alive = false;
    e->holds_attack_token = false;
    e->token_frames_left = 0u;
    ++total_enemies_defeated_;
    v_points_earned_ += v_points_reward;

    size_t remaining = 0u;
    for (const auto& member : active_enemies_) {
        if (member.alive) {
            ++remaining;
        }
    }

    if (remaining == 0u) {
        if ((current_wave_index_ + 1u) < waves_.size()) {
            arena_state_ = AiDirArenaState::WaveTransition;
            wave_transition_frames_ = 15u;
        } else {
            arena_state_ = AiDirArenaState::BarrierUnlocked;
        }
    }
    return true;
}

void VjDecompAiDirectorPacing::record_player_damage(uint32_t damage) noexcept {
    damage_taken_ += damage;
}

void VjDecompAiDirectorPacing::record_continue_used() noexcept {
    ++continues_used_;
}

void VjDecompAiDirectorPacing::step_frame() {
    if (arena_state_ == AiDirArenaState::Idle || arena_state_ == AiDirArenaState::BarrierUnlocked) {
        return;
    }

    ++total_frames_elapsed_;

    if (arena_state_ == AiDirArenaState::WaveTransition) {
        if (wave_transition_frames_ > 0u) {
            --wave_transition_frames_;
        }
        if (wave_transition_frames_ == 0u) {
            ++current_wave_index_;
            spawn_current_wave();
        }
        return;
    }

    for (auto& e : active_enemies_) {
        if (!e.alive) {
            continue;
        }
        if (e.holds_attack_token) {
            if (e.token_frames_left > 0u) {
                --e.token_frames_left;
            }
            if (e.token_frames_left == 0u) {
                e.holds_attack_token = false;
                e.cooldown_frames_left = budget_.token_cooldown_frames;
            }
        } else if (e.cooldown_frames_left > 0u) {
            --e.cooldown_frames_left;
        }
    }
}

ClearRank VjDecompAiDirectorPacing::grade_time(uint32_t elapsed_sec, uint32_t par_sec) noexcept {
    if (elapsed_sec <= par_sec) {
        return ClearRank::V;
    }
    if (elapsed_sec <= (par_sec * 125u) / 100u) {
        return ClearRank::A;
    }
    if (elapsed_sec <= (par_sec * 160u) / 100u) {
        return ClearRank::B;
    }
    if (elapsed_sec <= (par_sec * 200u) / 100u) {
        return ClearRank::C;
    }
    return ClearRank::D;
}

ClearRank VjDecompAiDirectorPacing::grade_defense(uint32_t damage, uint32_t continues) noexcept {
    if (continues > 0u) {
        return (continues >= 2u) ? ClearRank::D : ClearRank::C;
    }
    if (damage == 0u) {
        return ClearRank::V;
    }
    if (damage <= 20u) {
        return ClearRank::A;
    }
    if (damage <= 50u) {
        return ClearRank::B;
    }
    if (damage <= 90u) {
        return ClearRank::C;
    }
    return ClearRank::D;
}

ClearRank VjDecompAiDirectorPacing::grade_v_points(uint32_t v_pts, uint32_t par_v_pts) noexcept {
    if (v_pts >= par_v_pts) {
        return ClearRank::V;
    }
    if (v_pts >= (par_v_pts * 75u) / 100u) {
        return ClearRank::A;
    }
    if (v_pts >= (par_v_pts * 50u) / 100u) {
        return ClearRank::B;
    }
    if (v_pts >= (par_v_pts * 25u) / 100u) {
        return ClearRank::C;
    }
    return ClearRank::D;
}

ClearRank VjDecompAiDirectorPacing::combine_ranks(ClearRank t, ClearRank d, ClearRank v) noexcept {
    if (t == ClearRank::V && d == ClearRank::V && v == ClearRank::V) {
        return ClearRank::RainbowV;
    }
    const uint32_t sum = static_cast<uint32_t>(t) + static_cast<uint32_t>(d) + static_cast<uint32_t>(v);
    if (sum >= 11u) {
        return ClearRank::V;
    }
    if (sum >= 8u) {
        return ClearRank::A;
    }
    if (sum >= 5u) {
        return ClearRank::B;
    }
    if (sum >= 3u) {
        return ClearRank::C;
    }
    return ClearRank::D;
}

AiDirPacingFeedback VjDecompAiDirectorPacing::evaluate_metrics(const StageClearMetrics& metrics) const noexcept {
    AiDirPacingFeedback fb{};
    fb.elapsed_seconds = metrics.clear_time_seconds;
    fb.par_time_seconds = par_time_seconds_;
    fb.damage_taken = metrics.damage_taken;
    fb.v_points_earned = metrics.v_points;
    fb.ahead_of_par = (metrics.clear_time_seconds <= par_time_seconds_);
    fb.time_rank = grade_time(metrics.clear_time_seconds, par_time_seconds_);
    fb.defense_rank = grade_defense(metrics.damage_taken, metrics.continues_used);
    fb.v_points_rank = grade_v_points(metrics.v_points, par_v_points_);
    fb.projected_rank = combine_ranks(fb.time_rank, fb.defense_rank, fb.v_points_rank);
    return fb;
}

AiDirPacingFeedback VjDecompAiDirectorPacing::evaluate_pacing_feedback() const noexcept {
    StageClearMetrics m{};
    m.clear_time_seconds = static_cast<uint32_t>(total_frames_elapsed_ / 60ull);
    m.damage_taken = damage_taken_;
    m.v_points = v_points_earned_;
    m.continues_used = continues_used_;
    return evaluate_metrics(m);
}

AiDirSnapshot VjDecompAiDirectorPacing::snapshot() const noexcept {
    AiDirSnapshot snap{};
    snap.arena_state = arena_state_;
    snap.barrier_sealed =
        (arena_state_ == AiDirArenaState::SealedCombat || arena_state_ == AiDirArenaState::WaveTransition);
    snap.difficulty = difficulty_;
    snap.current_wave_index = current_wave_index_;
    snap.total_waves = waves_.size();
    size_t alive = 0u;
    for (const auto& e : active_enemies_) {
        if (e.alive) {
            ++alive;
        }
    }
    snap.alive_enemies = alive;
    snap.active_total_tokens = count_active_tokens(false);
    snap.active_offscreen_tokens = count_active_tokens(true);
    snap.total_enemies_defeated = total_enemies_defeated_;
    snap.total_frames_elapsed = total_frames_elapsed_;
    snap.budget = budget_;
    return snap;
}

} // namespace vj::decompiled

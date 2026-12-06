#include "vj_recomp_v8_boss_enemy_ai.hpp"

#include <algorithm>

namespace vj::decompiled {

namespace {

constexpr uint32_t kWindupFramesNormal = 24u;
constexpr uint32_t kStrikeFramesNormal = 10u;
constexpr uint32_t kBossWindupFrames = 36u;

bool is_correct_dodge(VjV8TelegraphType t, uint16_t pad_buttons, uint32_t vfx_bitmask) noexcept {
    if (t == VjV8TelegraphType::SkullHigh) {
        return (pad_buttons & kVjV8AiPadDown) != 0u;
    }
    if (t == VjV8TelegraphType::SkullLow) {
        return (pad_buttons & kVjV8AiPadUp) != 0u;
    }
    if (t == VjV8TelegraphType::BossUnblockable) {
        // Requires Slow VFX bit (0x1) + dodge direction
        const bool slow_on = (vfx_bitmask & 0x00000001u) != 0u;
        const bool any_dodge = (pad_buttons & (kVjV8AiPadDown | kVjV8AiPadUp)) != 0u;
        return slow_on && any_dodge;
    }
    return false;
}

void spawn_wave_enemies(VjV8BossEnemyAiState& state, uint8_t wave_idx) noexcept {
    for (auto& e : state.enemies) {
        e = VjV8EnemySlot{};
    }
    const uint32_t count = std::min<uint32_t>(kVjV8AiMaxEnemies, 2u + static_cast<uint32_t>(wave_idx));
    for (uint32_t i = 0u; i < count; ++i) {
        auto& e = state.enemies[i];
        e.active = true;
        e.is_boss = false;
        e.phase = VjV8EnemyAiPhase::WindupTelegraph;
        e.telegraph = ((i + wave_idx - 1u) % 2u == 0u) ? VjV8TelegraphType::SkullHigh : VjV8TelegraphType::SkullLow;
        e.hp = 60 + static_cast<int32_t>(wave_idx) * 20;
        e.max_hp = e.hp;
        e.phase_timer_frames = kWindupFramesNormal;
    }
}

} // namespace

void vj_v8_ai_init_x03_arena(VjV8BossEnemyAiState& state, uint8_t total_waves) noexcept {
    state = VjV8BossEnemyAiState{};
    state.arena.locked_in = true;
    state.arena.current_wave = 1u;
    state.arena.total_waves = std::max<uint8_t>(1u, total_waves);
    state.arena.barrier_released = false;
    spawn_wave_enemies(state, 1u);
}

void vj_v8_ai_init_boss(VjV8BossEnemyAiState& state, VjV8BossId boss_id, int32_t max_hp) noexcept {
    state = VjV8BossEnemyAiState{};
    auto& boss = state.enemies[0];
    boss.active = true;
    boss.is_boss = true;
    boss.boss_id = boss_id;
    boss.phase = VjV8EnemyAiPhase::WindupTelegraph;
    boss.telegraph = (boss_id == VjV8BossId::Stage1Charles)
        ? VjV8TelegraphType::SkullHigh
        : VjV8TelegraphType::BossUnblockable;
    boss.max_hp = std::max(100, max_hp);
    boss.hp = boss.max_hp;
    boss.phase_timer_frames = kBossWindupFrames;
}

int32_t vj_v8_ai_apply_damage(VjV8BossEnemyAiState& state, uint32_t slot_index, int32_t base_damage) noexcept {
    if (slot_index >= kVjV8AiMaxEnemies || base_damage <= 0) {
        return 0;
    }
    auto& e = state.enemies[slot_index];
    if (!e.active || e.phase == VjV8EnemyAiPhase::Defeated) {
        return 0;
    }
    const int32_t mult = (e.phase == VjV8EnemyAiPhase::Stunned && e.stun_stars == kVjV8AiMaxStunStars) ? 2 : 1;
    const int32_t dealt = base_damage * mult;
    e.hp = std::max(0, e.hp - dealt);
    if (e.hp == 0) {
        e.phase = VjV8EnemyAiPhase::Defeated;
        e.active = false;
        e.counter_window_open = false;
        ++state.arena.kills_in_wave;
        ++state.arena.total_kills;
    }
    return dealt;
}

void vj_v8_recomp_enemy_telegraph_tick(VjV8BossEnemyAiState& state, uint16_t pad_buttons, float /*dt_sec*/) noexcept {
    ++state.total_ticks;
    const bool slow_active = (state.vfx_bitmask & 0x00000001u) != 0u;
    const uint32_t step = slow_active ? 1u : 2u;

    for (auto& e : state.enemies) {
        if (!e.active || e.phase == VjV8EnemyAiPhase::Defeated) {
            continue;
        }
        if (e.phase == VjV8EnemyAiPhase::Stunned) {
            e.stun_frames_remaining = (e.stun_frames_remaining > step) ? (e.stun_frames_remaining - step) : 0u;
            if (e.stun_frames_remaining == 0u) {
                e.stun_stars = 0u;
                e.counter_window_open = false;
                e.phase = VjV8EnemyAiPhase::WindupTelegraph;
                e.phase_timer_frames = e.is_boss ? kBossWindupFrames : kWindupFramesNormal;
            }
            continue;
        }
        if (e.phase == VjV8EnemyAiPhase::WindupTelegraph) {
            e.counter_window_open = (e.phase_timer_frames <= 12u);
            if (e.counter_window_open && is_correct_dodge(e.telegraph, pad_buttons, state.vfx_bitmask)) {
                e.phase = VjV8EnemyAiPhase::Stunned;
                e.stun_stars = static_cast<uint8_t>(kVjV8AiMaxStunStars);
                e.stun_frames_remaining = kVjV8AiDefaultStunFrames;
                e.counter_window_open = true;
                ++state.perfect_dodge_count;
                continue;
            }
            if (e.phase_timer_frames > step) {
                e.phase_timer_frames -= step;
            } else {
                e.phase = VjV8EnemyAiPhase::ActiveStrike;
                e.phase_timer_frames = kStrikeFramesNormal;
                e.counter_window_open = false;
            }
            continue;
        }
        if (e.phase == VjV8EnemyAiPhase::ActiveStrike) {
            if (e.phase_timer_frames > step) {
                e.phase_timer_frames -= step;
            } else {
                e.phase = VjV8EnemyAiPhase::WindupTelegraph;
                e.telegraph = (e.telegraph == VjV8TelegraphType::SkullHigh)
                    ? VjV8TelegraphType::SkullLow
                    : VjV8TelegraphType::SkullHigh;
                e.phase_timer_frames = e.is_boss ? kBossWindupFrames : kWindupFramesNormal;
            }
        }
    }
}

void vj_v8_recomp_arena_wave_tick(VjV8BossEnemyAiState& state, uint16_t /*pad_buttons*/, float /*dt_sec*/) noexcept {
    if (!state.arena.locked_in || state.arena.barrier_released) {
        return;
    }
    uint32_t alive = 0u;
    for (const auto& e : state.enemies) {
        if (e.active && e.phase != VjV8EnemyAiPhase::Defeated) {
            ++alive;
        }
    }
    if (alive == 0u) {
        if (state.arena.current_wave < state.arena.total_waves) {
            ++state.arena.current_wave;
            state.arena.kills_in_wave = 0u;
            spawn_wave_enemies(state, state.arena.current_wave);
        } else {
            state.arena.locked_in = false;
            state.arena.barrier_released = true;
        }
    }
}

void vj_v8_recomp_boss_pattern_tick(VjV8BossEnemyAiState& state, uint16_t pad_buttons, float dt_sec) noexcept {
    auto& boss = state.enemies[0];
    if (boss.active && boss.is_boss) {
        const bool enraged = (boss.hp * 2) <= boss.max_hp;
        if (enraged && boss.phase == VjV8EnemyAiPhase::WindupTelegraph && boss.phase_timer_frames == kBossWindupFrames) {
            boss.telegraph = VjV8TelegraphType::BossUnblockable;
        }
    }
    vj_v8_recomp_enemy_telegraph_tick(state, pad_buttons, dt_sec);
}

const std::array<VjV8RecompSlice7Entry, 4>& vj_v8_get_slice7_dispatch_table() noexcept {
    static constexpr std::array<VjV8RecompSlice7Entry, 4> kTable{{
        {kVjV8AddrFiberSchedulerTick, "vj_v8_recomp_enemy_telegraph_tick", &vj_v8_recomp_enemy_telegraph_tick},
        {kVjV8AddrSceneRenderCommit,  "vj_v8_recomp_arena_wave_tick",      &vj_v8_recomp_arena_wave_tick},
        {kVjV8AddrCameraFovyUpdate,   "vj_v8_recomp_boss_pattern_tick",    &vj_v8_recomp_boss_pattern_tick},
        {kVjV8AddrVfxDispatch0,       "vj_v8_recomp_enemy_telegraph_tick", &vj_v8_recomp_enemy_telegraph_tick}
    }};
    return kTable;
}

bool vj_v8_dispatch_slice7_va(uint32_t guest_va, VjV8BossEnemyAiState& state, uint16_t pad_buttons, float dt_sec) noexcept {
    for (const auto& entry : vj_v8_get_slice7_dispatch_table()) {
        if (entry.verified_guest_va == guest_va && entry.handler != nullptr) {
            entry.handler(state, pad_buttons, dt_sec);
            return true;
        }
    }
    return false;
}

} // namespace vj::decompiled

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace vj::decompiled {

// Verified GVFJ08 Rev 0 anchors strictly from re_data/re_anchors_phase4_gameplay.json
inline constexpr uint32_t kVjV8AddrFiberSchedulerTick = 0x800E389Cu;
inline constexpr uint32_t kVjV8AddrSceneRenderCommit  = 0x800E28E8u;
inline constexpr uint32_t kVjV8AddrCameraFovyUpdate   = 0x801A8D68u;
inline constexpr uint32_t kVjV8AddrVfxDispatch0       = 0x801AA990u;

inline constexpr uint16_t kVjV8AiPadDown              = 0x0004u;
inline constexpr uint16_t kVjV8AiPadUp                = 0x0008u;
inline constexpr uint32_t kVjV8AiMaxEnemies           = 8u;
inline constexpr uint32_t kVjV8AiMaxStunStars         = 3u;
inline constexpr uint32_t kVjV8AiDefaultStunFrames    = 180u;

enum class VjV8TelegraphType : uint8_t {
    None = 0u,
    SkullHigh = 1u,      // Dodge with DOWN (0x0004)
    SkullLow = 2u,       // Dodge with UP (0x0008)
    BossUnblockable = 3u // Stage 1-3 Boss heavy strike (requires Slow or jump evade)
};

enum class VjV8EnemyAiPhase : uint8_t {
    Idle = 0u,
    WindupTelegraph = 1u,
    ActiveStrike = 2u,
    Stunned = 3u,
    Defeated = 4u
};

enum class VjV8BossId : uint8_t {
    None = 0u,
    Stage1Charles = 1u,
    Stage2HulkDavidson = 2u,
    Stage3GranBruce = 3u
};

struct VjV8EnemySlot {
    bool active = false;
    bool is_boss = false;
    VjV8BossId boss_id = VjV8BossId::None;
    VjV8EnemyAiPhase phase = VjV8EnemyAiPhase::Idle;
    VjV8TelegraphType telegraph = VjV8TelegraphType::None;
    int32_t hp = 100;
    int32_t max_hp = 100;
    uint32_t phase_timer_frames = 0u;
    uint32_t stun_frames_remaining = 0u;
    uint8_t stun_stars = 0u;
    bool counter_window_open = false;
};

struct VjV8ArenaBarrierState {
    bool locked_in = false;
    uint8_t current_wave = 0u;
    uint8_t total_waves = 3u; // x03 lock-in arena standard 3-wave encounter
    uint32_t kills_in_wave = 0u;
    uint32_t total_kills = 0u;
    bool barrier_released = false;
};

struct VjV8BossEnemyAiState {
    std::array<VjV8EnemySlot, kVjV8AiMaxEnemies> enemies{};
    VjV8ArenaBarrierState arena{};
    uint32_t vfx_bitmask = 0u;
    uint32_t perfect_dodge_count = 0u;
    uint32_t total_ticks = 0u;
};

using VjV8Slice7Handler = void (*)(VjV8BossEnemyAiState& state, uint16_t pad_buttons, float dt_sec) noexcept;

struct VjV8RecompSlice7Entry {
    uint32_t verified_guest_va = 0u;
    const char* symbol_name = "";
    VjV8Slice7Handler handler = nullptr;
};

// Initializes an x03 lock-in arena with Bia-ky wave enemies.
void vj_v8_ai_init_x03_arena(VjV8BossEnemyAiState& state, uint8_t total_waves = 3u) noexcept;

// Initializes a Stage 1-3 Boss encounter with deterministic telegraph cycle.
void vj_v8_ai_init_boss(VjV8BossEnemyAiState& state, VjV8BossId boss_id, int32_t max_hp) noexcept;

// Applies player strike damage (multiplied if enemy is in 3-star stun).
[[nodiscard]] int32_t vj_v8_ai_apply_damage(VjV8BossEnemyAiState& state, uint32_t slot_index, int32_t base_damage) noexcept;

// Clean-room C++20 handlers registered against verified GVFJ08 anchors.
void vj_v8_recomp_enemy_telegraph_tick(VjV8BossEnemyAiState& state, uint16_t pad_buttons, float dt_sec) noexcept;
void vj_v8_recomp_arena_wave_tick(VjV8BossEnemyAiState& state, uint16_t pad_buttons, float dt_sec) noexcept;
void vj_v8_recomp_boss_pattern_tick(VjV8BossEnemyAiState& state, uint16_t pad_buttons, float dt_sec) noexcept;

[[nodiscard]] const std::array<VjV8RecompSlice7Entry, 4>& vj_v8_get_slice7_dispatch_table() noexcept;
[[nodiscard]] bool vj_v8_dispatch_slice7_va(uint32_t guest_va, VjV8BossEnemyAiState& state, uint16_t pad_buttons, float dt_sec) noexcept;

} // namespace vj::decompiled

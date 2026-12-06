#include "../../src/decompiled/vj_recomp_v8_boss_enemy_ai.hpp"

#include <cassert>
#include <iostream>

int main() {
    using namespace vj::decompiled;

    VjV8BossEnemyAiState st{};
    vj_v8_ai_init_x03_arena(st, 3u);
    assert(st.arena.locked_in);
    assert(st.arena.current_wave == 1u);
    assert(st.enemies[0].active);

    // Step windup into counter window and dodge SkullHigh with DOWN (0x0004)
    for (int i = 0; i < 8; ++i) {
        assert(vj_v8_dispatch_slice7_va(kVjV8AddrFiberSchedulerTick, st, 0u, 1.0f / 60.0f));
    }
    assert(vj_v8_dispatch_slice7_va(kVjV8AddrFiberSchedulerTick, st, kVjV8AiPadDown, 1.0f / 60.0f));
    assert(st.enemies[0].phase == VjV8EnemyAiPhase::Stunned);
    assert(st.enemies[0].stun_stars == 3u);
    assert(st.perfect_dodge_count >= 1u);

    // 3-star stun doubles damage
    const int32_t dealt = vj_v8_ai_apply_damage(st, 0u, 50);
    assert(dealt == 100);
    assert(st.enemies[0].phase == VjV8EnemyAiPhase::Defeated);

    // Clear all 3 waves and verify x03 arena barrier releases
    for (uint8_t wave = 1u; wave <= 3u; ++wave) {
        for (uint32_t i = 0u; i < kVjV8AiMaxEnemies; ++i) {
            if (st.enemies[i].active) {
                (void)vj_v8_ai_apply_damage(st, i, 500);
            }
        }
        assert(vj_v8_dispatch_slice7_va(kVjV8AddrSceneRenderCommit, st, 0u, 1.0f / 60.0f));
    }
    assert(st.arena.barrier_released);
    assert(!st.arena.locked_in);

    // Stage 2 Boss enraged BossUnblockable telegraph requires Slow + dodge
    vj_v8_ai_init_boss(st, VjV8BossId::Stage2HulkDavidson, 300);
    st.vfx_bitmask = 0x00000001u; // Slow active
    for (int i = 0; i < 25; ++i) {
        assert(vj_v8_dispatch_slice7_va(kVjV8AddrCameraFovyUpdate, st, 0u, 1.0f / 60.0f));
    }
    assert(vj_v8_dispatch_slice7_va(kVjV8AddrCameraFovyUpdate, st, kVjV8AiPadUp, 1.0f / 60.0f));
    assert(st.enemies[0].phase == VjV8EnemyAiPhase::Stunned);
    assert(!vj_v8_dispatch_slice7_va(0xDEADBEEFu, st, 0u, 1.0f / 60.0f));

    std::cout << "[PASS] test_recomp_v8_boss_enemy_ai (all checks OK)\n";
    return 0;
}

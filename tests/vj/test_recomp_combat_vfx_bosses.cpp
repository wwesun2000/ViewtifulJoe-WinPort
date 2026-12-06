#include "decompiled/vj_recomp_combat_vfx_bosses.hpp"

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iostream>

namespace {

int g_pass = 0;
int g_fail = 0;

void check_impl(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_pass;
    } else {
        ++g_fail;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check_impl((expr), #expr, __LINE__)

std::filesystem::path find_symbols_manifest() {
    const std::filesystem::path candidates[] = {
        std::filesystem::path("re_data/vj_text_symbols.json"),
        std::filesystem::path("../re_data/vj_text_symbols.json"),
        std::filesystem::path("../../re_data/vj_text_symbols.json"),
        std::filesystem::path("vj_text_symbols.json")
    };
    for (const auto& p : candidates) {
        if (std::filesystem::exists(p)) {
            return p;
        }
    }
    return {};
}

} // namespace

int main() {
    using namespace vj::decompiled;
    using namespace vj::runtime;

    // 1. Verify 22 symbols are aligned & within [0x80003100, 0x801F6760)
    size_t count = 0u;
    const auto* table = recomp_combat_vfx_bosses_table(count);
    VJ_CHECK(table != nullptr && count == 22u);
    for (size_t i = 0u; i < count; ++i) {
        VJ_CHECK((table[i].ppc_va & 3u) == 0u);
        VJ_CHECK(table[i].ppc_va >= recomp_combat_addrs::kTextStart);
        VJ_CHECK(table[i].ppc_va < recomp_combat_addrs::kTextEnd);
    }

    // 2. Register against real vj_text_symbols.json and verify zero rejections
    DecompDispatchRegistry reg(recomp_combat_addrs::kTextStart, recomp_combat_addrs::kTextEnd);
    const auto manifest = find_symbols_manifest();
    const auto summary  = register_recomp_combat_vfx_bosses(reg, manifest);
    VJ_CHECK(summary.handlers_registered == 22u);
    VJ_CHECK(summary.handlers_failed == 0u);
    VJ_CHECK(summary.rejected_non_entry == 0u);
    VJ_CHECK(summary.rejected_out_of_text == 0u);
    if (!manifest.empty()) {
        VJ_CHECK(summary.manifest_loaded);
        VJ_CHECK(summary.symbols_loaded >= 5000u);
    }

    Memory mem;
    PPCContext cpu;
    cpu.reset(recomp_combat_addrs::kFnVfxPass0Dispatcher, 0x817FFF00u, abi_anchors::kR13Sda1Base, abi_anchors::kR2Sda2Base);

    RecompCombatVfxBossesContext ctx{};
    ctx.mem = &mem;
    ctx.cpu = &cpu;
    ctx.reset_state(true); // Sweet Mode enabled

    int32_t rc = 0;

    // 3. Slow / Mach / Zoom VFX dispatch + MEM1 g_sys+0xAB8 & g_sys+0x1B8C verification
    VJ_CHECK(reg.dispatch(recomp_combat_addrs::kFnVfxPass0Dispatcher, &ctx, kRecompVfxSlow, 0u, rc));
    VJ_CHECK(rc == static_cast<int32_t>(kRecompVfxSlow));
    VJ_CHECK(ctx.time_scale < 0.5f && ctx.damage_mul > 1.5f);
    const uint32_t g_sys = mem.read_u32(abi_anchors::kGSysPtrAddr);
    VJ_CHECK(mem.read_u32(g_sys + GSysView::kOffVfxActiveBitmask) == kRecompVfxSlow);

    VJ_CHECK(reg.dispatch(recomp_combat_addrs::kFnVfxPass0Dispatcher, &ctx, kRecompVfxZoom, 0u, rc));
    VJ_CHECK(ctx.v_point_mul == 2.0f);
    VJ_CHECK(mem.read_f32(g_sys + GSysView::kOffCameraFovyDeg) < 35.0f);

    VJ_CHECK(reg.dispatch(recomp_combat_addrs::kFnVfxPass0Dispatcher, &ctx, kRecompVfxMach, 0u, rc));
    VJ_CHECK(reg.dispatch(recomp_combat_addrs::kFnVfxPass1Dispatcher, &ctx, 0u, 0u, rc));
    VJ_CHECK(rc == 4); // 4 afterimage ghosts

    // 4. Combo chains (Red-Hot Kick & Viewtiful Forever) + Boss phase thresholds (Charles III, Fire Leo, King Blue)
    ctx.init_boss(RecompBossId::CharlesIII);
    ctx.set_vfx_bitmask(kRecompVfxSlow | kRecompVfxZoom);
    const int32_t d1 = ctx.execute_combo_move(RecompComboMove::RedHotKick, 40);
    VJ_CHECK(d1 > 100 && ctx.hitstop_frames_left == 4u);
    const int32_t d2 = ctx.execute_combo_move(RecompComboMove::ViewtifulForever, 60);
    VJ_CHECK(d2 > 200 && ctx.active_boss.defeated);
    VJ_CHECK(ctx.total_v_points > 0ull);

    // Fire Leo: 5 flame rings peelable via Mach Speed
    ctx.init_boss(RecompBossId::FireLeo);
    VJ_CHECK(ctx.active_boss.flame_rings_remaining == 5u);
    ctx.set_vfx_bitmask(kRecompVfxMach);
    for (int i = 0; i < 5; ++i) {
        VJ_CHECK(ctx.execute_combo_move(RecompComboMove::Punch, 20) == 0);
    }
    VJ_CHECK(ctx.active_boss.flame_rings_remaining == 0u);
    VJ_CHECK(ctx.active_boss.stunned && ctx.active_boss.phase == 2u);
    VJ_CHECK(ctx.execute_combo_move(RecompComboMove::RedHotKick, 50) > 0);
    VJ_CHECK(ctx.fire_aura_active);

    // King Blue: Cockpit shield Phase 1 -> Phase 2
    ctx.init_boss(RecompBossId::KingBlue);
    VJ_CHECK(ctx.active_boss.cockpit_shield_hp == 120);
    ctx.set_vfx_bitmask(kRecompVfxSlow);
    (void)ctx.execute_combo_move(RecompComboMove::ViewtifulForever, 40);
    VJ_CHECK(ctx.active_boss.cockpit_shield_hp == 0 && ctx.active_boss.phase == 2u);

    // 5. Sweet Mode auto-guard shields & halved damage
    VJ_CHECK(ctx.sweet_guard_shields == 3u);
    VJ_CHECK(ctx.apply_player_incoming_damage(20) == 0);
    VJ_CHECK(ctx.apply_player_incoming_damage(20) == 0);
    VJ_CHECK(ctx.apply_player_incoming_damage(20) == 0);
    VJ_CHECK(ctx.sweet_guard_shields == 0u);
    VJ_CHECK(ctx.apply_player_incoming_damage(20) == 10);
    VJ_CHECK(ctx.player_hp == 90);

    // 6. Stage 1..7 progression flags + Title FSM & difficulty flags
    for (uint8_t st = 1u; st <= 7u; ++st) {
        VJ_CHECK(ctx.advance_stage_checkpoint(st));
    }
    VJ_CHECK(ctx.stage_cleared_mask == 0x7Fu);
    VJ_CHECK(!ctx.advance_stage_checkpoint(0u));
    VJ_CHECK(!ctx.advance_stage_checkpoint(8u));

    VJ_CHECK(reg.dispatch(recomp_combat_addrs::kFnState6DifficultySelect, &ctx, 0x03u, 0u, rc));
    VJ_CHECK(mem.read_u32(g_sys + GSysView::kOffDifficultyUnlockFlags) == 0x03u);

    VJ_CHECK(reg.dispatch(recomp_combat_addrs::kFnState0BootProgScan, &ctx, 0u, 0u, rc));
    VJ_CHECK(reg.dispatch(recomp_combat_addrs::kFnTitleStateDispatcher, &ctx, 0u, 0u, rc));
    VJ_CHECK(rc == 1);

    VJ_CHECK(reg.dispatch(recomp_combat_addrs::kFnDisplayFadeOrClear, &ctx, 0x7Fu, 0u, rc));
    VJ_CHECK(mem.read_u8(g_sys + GSysView::kOffDisplayFadeOrClear) == 0x7Fu);

    VJ_CHECK(reg.dispatch(recomp_combat_addrs::kFnAudioSeqTick, &ctx, 0u, 0u, rc));
    VJ_CHECK(ctx.audio_ticks == 1u);

    std::cout << "[test_recomp_combat_vfx_bosses] passed=" << g_pass
              << " failed=" << g_fail << "\n";
    return (g_fail == 0 && g_pass >= 45) ? 0 : 1;
}

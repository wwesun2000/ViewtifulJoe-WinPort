#include "vj_decomp_gameplay_coordinator.hpp"

#include <cstdint>
#include <iostream>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check(static_cast<bool>(expr), #expr, __LINE__)

int32_t synthetic_lifted_entry_handler(void* /*ctx*/, uint32_t a0, uint32_t a1) {
    return static_cast<int32_t>(a0 + a1);
}

} // namespace

int main() {
    using namespace vj::decompiled;

    // Synthetic clean-room text section window (non-fabricated, using kGcRamBase | small offset)
    const uint32_t text_start = vj::runtime::kGcRamBase | 0x00004000u;
    const uint32_t text_end   = vj::runtime::kGcRamBase | 0x00010000u;
    const uint32_t valid_entry_va    = vj::runtime::kGcRamBase | 0x00004100u;
    const uint32_t non_entry_mid_va  = vj::runtime::kGcRamBase | 0x00004104u;
    const uint32_t unaligned_va      = vj::runtime::kGcRamBase | 0x00004102u;

    GameplayCoordinatorConfig cfg{};
    cfg.initial_v_points       = 5000u;
    cfg.include_sweet_mode     = true;
    cfg.dispatch_text_start_va = text_start;
    cfg.dispatch_text_end_va   = text_end;

    VjDecompGameplayCoordinator coordinator(cfg);

    // 1. Zero Non-Entry Hook validation on DecompDispatchRegistry
    VJ_CHECK(coordinator.register_known_entry_point(valid_entry_va, "synthetic_entry_fn"));
    VJ_CHECK(coordinator.register_lifted_handler(valid_entry_va, "lifted_ok", &synthetic_lifted_entry_handler)
             == DispatchRegisterStatus::Ok);
    VJ_CHECK(coordinator.register_lifted_handler(non_entry_mid_va, "illegal_mid_hook", &synthetic_lifted_entry_handler)
             == DispatchRegisterStatus::NonEntryHookRejected);
    VJ_CHECK(coordinator.register_lifted_handler(unaligned_va, "unaligned_hook", &synthetic_lifted_entry_handler)
             == DispatchRegisterStatus::UnalignedAddress);
    VJ_CHECK(coordinator.register_lifted_handler(valid_entry_va, "null_hook", nullptr)
             == DispatchRegisterStatus::NullHandler);

    int32_t dispatch_ret = 0;
    VJ_CHECK(coordinator.invoke_lifted_handler(valid_entry_va, nullptr, 17u, 25u, dispatch_ret));
    VJ_CHECK(dispatch_ret == 42);
    VJ_CHECK(!coordinator.invoke_lifted_handler(non_entry_mid_va, nullptr, 1u, 2u, dispatch_ret));

    const DispatchAuditReport audit = coordinator.snapshot().dispatch_audit;
    VJ_CHECK(audit.registered_handler_count == 1u);
    VJ_CHECK(audit.rejected_non_entry == 1u);
    VJ_CHECK(audit.rejected_unaligned == 1u);
    VJ_CHECK(audit.rejected_null_handler == 1u);

    // 2. Boot -> Title -> Difficulty (Sweet Mode available)
    RawTitleCtxHeader boot_hdr{};
    boot_hdr.major_state = static_cast<int8_t>(TitleMajorStage::BootProgScan);
    const DecodedTitleFsmState st_boot = coordinator.step_title_state(boot_hdr);
    VJ_CHECK(st_boot.major_stage == TitleMajorStage::BootProgScan);
    VJ_CHECK(st_boot.unlocks.sweet_available);

    RawTitleCtxHeader title_hdr{};
    title_hdr.major_state = static_cast<int8_t>(TitleMajorStage::TitleMenuInteractive);
    const DecodedTitleFsmState st_title = coordinator.step_title_state(title_hdr);
    VJ_CHECK(st_title.major_stage == TitleMajorStage::TitleMenuInteractive);
    VJ_CHECK(coordinator.snapshot().session_phase == GameplaySessionPhase::Title);

    VJ_CHECK(coordinator.enter_difficulty_select());
    VJ_CHECK(coordinator.snapshot().session_phase == GameplaySessionPhase::DifficultyPick);

    // Start on Sweet Mode
    VJ_CHECK(coordinator.select_difficulty_and_start(StageDifficulty::Sweet, EpisodeId::Episode1_TheaterAndCity));
    VJ_CHECK(coordinator.snapshot().selected_difficulty == StageDifficulty::Sweet);
    VJ_CHECK(coordinator.snapshot().session_phase == GameplaySessionPhase::InStage);

    // 3. Slow / Mach / Zoom VFX combat simulation
    CombatFrameInput slow_in{};
    slow_in.pad_held = kPadButtonSlow;
    const CombatFrameResult slow_res = coordinator.step_combat_frame(slow_in);
    VJ_CHECK(slow_res.active_mode == VfxMode::Slow);
    VJ_CHECK((slow_res.vfx_bitmask & kVfxMaskSlow) != 0u);
    VJ_CHECK(slow_res.time_dilation < 1.0f);

    CombatFrameInput mach_in{};
    mach_in.pad_held = kPadButtonMach;
    const CombatFrameResult mach_res = coordinator.step_combat_frame(mach_in);
    VJ_CHECK(mach_res.active_mode == VfxMode::MachSpeed);
    VJ_CHECK((mach_res.vfx_bitmask & kVfxMaskMachSpeed) != 0u);

    CombatFrameInput zoom_in{};
    zoom_in.pad_held = kPadButtonZoom;
    const CombatFrameResult zoom_res = coordinator.step_combat_frame(zoom_in);
    VJ_CHECK(zoom_res.active_mode == VfxMode::ZoomIn);
    VJ_CHECK((zoom_res.vfx_bitmask & kVfxMaskZoomIn) != 0u);

    // 4. Episode 1..7 clear progression + V-Watch Shop purchase
    auto cross_episode_film_gates = [&coordinator]() {
        while (coordinator.stage_fsm().trigger_film_gate()) {
            VJ_CHECK(coordinator.stage_fsm().complete_film_gate_transition());
        }
    };

    StageClearMetrics good_metrics{};
    good_metrics.clear_time_seconds = 300u;
    good_metrics.damage_taken       = 0u;
    good_metrics.v_points           = 5000u;
    good_metrics.continues_used     = 0u;

    cross_episode_film_gates();
    const auto ep1_eval = coordinator.complete_current_episode(good_metrics);
    VJ_CHECK(ep1_eval.has_value());
    VJ_CHECK(coordinator.open_shop());
    VJ_CHECK(coordinator.snapshot().session_phase == GameplaySessionPhase::Shop);

    const PurchaseResult buy_sliding = coordinator.purchase_shop_item(ShopItemId::Sliding);
    VJ_CHECK(buy_sliding.ok);
    VJ_CHECK(coordinator.shop().owned_rank(ShopItemId::Sliding) == 1u);

    const PurchaseResult rollback_res = coordinator.purchase_shop_item(ShopItemId::LifeUp, true);
    VJ_CHECK(!rollback_res.ok);
    VJ_CHECK(rollback_res.rolled_back);

    // Advance through remaining episodes 2..7
    for (uint8_t ep = 2u; ep <= kTotalEpisodes; ++ep) {
        VJ_CHECK(coordinator.advance_next_episode());
        cross_episode_film_gates();
        const auto ev = coordinator.complete_current_episode(good_metrics);
        VJ_CHECK(ev.has_value());
        VJ_CHECK(coordinator.open_shop());
    }
    VJ_CHECK(coordinator.stage_fsm().unlocks().all_episodes_cleared());

    // 5. MEM1 state mirror sync via GSysView & GTitleCtxView
    vj::runtime::Memory mem{};
    const uint32_t synthetic_gsys_va = vj::runtime::kGcRamBase | 0x00120000u;
    GSysView gsys(mem, synthetic_gsys_va);
    GTitleCtxView tctx(mem, abi_anchors::kGTitleCtxBssAddr);

    const Mem1SyncReport sync_rep = coordinator.sync_to_mem1(&gsys, &tctx);
    VJ_CHECK(sync_rep.synced_gsys);
    VJ_CHECK(sync_rep.synced_title_ctx);
    VJ_CHECK(gsys.main_loop_frame_counter() == sync_rep.mirrored_frame_counter);
    VJ_CHECK(gsys.vfx_active_bitmask() == sync_rep.mirrored_vfx_bitmask);
    VJ_CHECK(tctx.major_state() == sync_rep.mirrored_title_major);

    std::cout << "test_decomp_gameplay_coordinator: passed=" << g_passed << " failed=" << g_failed << "\n";
    return (g_failed == 0) ? 0 : 1;
}

#include "vj_decomp_gameplay_coordinator.hpp"

namespace vj::decompiled {

VjDecompGameplayCoordinator::VjDecompGameplayCoordinator(const GameplayCoordinatorConfig& cfg)
    : cfg_(cfg),
      stage_fsm_(cfg.initial_unlocks),
      combat_sim_(cfg.combat_cfg),
      shop_(cfg.initial_v_points),
      dispatch_registry_(cfg.dispatch_text_start_va, cfg.dispatch_text_end_va) {
    combat_sim_.set_gauge_level(shop_.vfx_gauge_level());
}

void VjDecompGameplayCoordinator::reset() {
    session_phase_      = GameplaySessionPhase::Boot;
    title_fsm_.reset();
    stage_fsm_          = StageFsm(cfg_.initial_unlocks);
    combat_sim_.reset();
    shop_.reset(cfg_.initial_v_points);
    combat_sim_.set_gauge_level(shop_.vfx_gauge_level());
    dispatch_registry_.clear();
    dispatch_registry_.configure_text_bounds(cfg_.dispatch_text_start_va, cfg_.dispatch_text_end_va);
    last_vfx_bitmask_   = kVfxMaskNone;
    last_title_major_   = 0;
    last_title_sub_     = 0;
    mirrored_frame_cnt_ = 0u;
}

DecodedTitleFsmState VjDecompGameplayCoordinator::step_title_state(
    const RawTitleCtxHeader& raw_title
) {
    RawTitleCtxHeader enriched = raw_title;
    if (enriched.difficulty_unlock_flags == 0u) {
        enriched.difficulty_unlock_flags = stage_fsm_.unlocks().unlock_flags;
    }

    const DecodedTitleFsmState decoded = title_fsm_.observe(enriched, cfg_.include_sweet_mode);
    last_title_major_ = enriched.major_state;
    last_title_sub_   = enriched.sub_state;

    switch (decoded.major_stage) {
        case TitleMajorStage::BootProgScan:
            session_phase_ = GameplaySessionPhase::Boot;
            break;
        case TitleMajorStage::DifficultySelect:
            session_phase_ = GameplaySessionPhase::DifficultyPick;
            break;
        case TitleMajorStage::TitleDatKickoff:
        case TitleMajorStage::TitleDatWait:
        case TitleMajorStage::LogoAndIntroMovie:
        case TitleMajorStage::TitleMenuEntrance:
        case TitleMajorStage::TitleMenuInteractive:
            session_phase_ = GameplaySessionPhase::Title;
            break;
        default:
            break;
    }

    return decoded;
}

bool VjDecompGameplayCoordinator::enter_difficulty_select() {
    RawTitleCtxHeader raw{};
    raw.major_state             = static_cast<int8_t>(TitleMajorStage::DifficultySelect);
    raw.sub_state               = 3;
    raw.difficulty_unlock_flags = stage_fsm_.unlocks().unlock_flags;
    (void)step_title_state(raw);
    session_phase_ = GameplaySessionPhase::DifficultyPick;
    return true;
}

bool VjDecompGameplayCoordinator::select_difficulty_and_start(
    StageDifficulty difficulty,
    EpisodeId start_episode
) {
    if (difficulty == StageDifficulty::Sweet && !cfg_.include_sweet_mode) {
        return false;
    }
    if (!stage_fsm_.start_campaign(difficulty, start_episode)) {
        return false;
    }
    if (stage_fsm_.phase() == StagePhase::EpisodeIntro) {
        (void)stage_fsm_.advance_from_intro();
    }
    session_phase_ = GameplaySessionPhase::InStage;
    return true;
}

CombatFrameResult VjDecompGameplayCoordinator::step_combat_frame(
    const CombatFrameInput& input
) noexcept {
    const CombatFrameResult res = combat_sim_.step_frame(input);
    last_vfx_bitmask_ = res.vfx_bitmask;
    ++mirrored_frame_cnt_;
    if (res.v_points_awarded > 0u) {
        shop_.add_v_points(res.v_points_awarded);
    }
    return res;
}

std::optional<StageClearEvaluation> VjDecompGameplayCoordinator::complete_current_episode(
    const StageClearMetrics& metrics
) noexcept {
    const std::optional<StageClearEvaluation> eval = stage_fsm_.complete_episode(metrics);
    if (!eval.has_value()) {
        return std::nullopt;
    }

    const uint32_t earned_v_points = metrics.v_points + eval->bonus_v_points_awarded;
    if (earned_v_points > 0u) {
        shop_.add_v_points(earned_v_points);
    }

    if (stage_fsm_.phase() == StagePhase::CampaignComplete) {
        session_phase_ = GameplaySessionPhase::CampaignClear;
    }
    return eval;
}

bool VjDecompGameplayCoordinator::open_shop() noexcept {
    if (!stage_fsm_.open_inter_episode_shop()) {
        return false;
    }
    session_phase_ = GameplaySessionPhase::Shop;
    return true;
}

PurchaseResult VjDecompGameplayCoordinator::purchase_shop_item(
    ShopItemId id,
    bool simulate_commit_failure
) noexcept {
    const PurchaseResult res = shop_.try_purchase(id, simulate_commit_failure);
    if (res.ok) {
        combat_sim_.set_gauge_level(shop_.vfx_gauge_level());
    }
    return res;
}

bool VjDecompGameplayCoordinator::advance_next_episode() noexcept {
    if (!stage_fsm_.advance_to_next_episode()) {
        if (stage_fsm_.phase() == StagePhase::CampaignComplete) {
            session_phase_ = GameplaySessionPhase::CampaignClear;
        }
        return false;
    }
    if (stage_fsm_.phase() == StagePhase::EpisodeIntro) {
        (void)stage_fsm_.advance_from_intro();
    }
    session_phase_ = (stage_fsm_.phase() == StagePhase::CampaignComplete)
        ? GameplaySessionPhase::CampaignClear
        : GameplaySessionPhase::InStage;
    return true;
}

void VjDecompGameplayCoordinator::configure_dispatch_bounds(
    uint32_t text_start_va,
    uint32_t text_end_va
) noexcept {
    cfg_.dispatch_text_start_va = text_start_va;
    cfg_.dispatch_text_end_va   = text_end_va;
    dispatch_registry_.configure_text_bounds(text_start_va, text_end_va);
}

bool VjDecompGameplayCoordinator::register_known_entry_point(
    uint32_t ppc_va,
    std::string_view symbol_name
) {
    return dispatch_registry_.register_known_entry_point(ppc_va, symbol_name);
}

DispatchRegisterStatus VjDecompGameplayCoordinator::register_lifted_handler(
    uint32_t ppc_va,
    std::string_view handler_label,
    LiftedDispatchFn handler,
    bool allow_override
) {
    return dispatch_registry_.register_handler(ppc_va, handler_label, handler, allow_override);
}

bool VjDecompGameplayCoordinator::invoke_lifted_handler(
    uint32_t ppc_va,
    void* user_ctx,
    uint32_t arg0,
    uint32_t arg1,
    int32_t& out_return_code
) noexcept {
    return dispatch_registry_.dispatch(ppc_va, user_ctx, arg0, arg1, out_return_code);
}

Mem1SyncReport VjDecompGameplayCoordinator::sync_to_mem1(
    GSysView* gsys,
    GTitleCtxView* title_ctx
) {
    Mem1SyncReport rep{};
    rep.mirrored_frame_counter = mirrored_frame_cnt_;
    rep.mirrored_vfx_bitmask   = last_vfx_bitmask_;
    rep.mirrored_unlock_flags  = stage_fsm_.unlocks().unlock_flags;
    rep.mirrored_title_major   = last_title_major_;

    if (gsys != nullptr && gsys->is_valid()) {
        const bool ok_frame  = gsys->set_main_loop_frame_counter(rep.mirrored_frame_counter);
        const bool ok_vfx    = gsys->set_vfx_active_bitmask(rep.mirrored_vfx_bitmask);
        const bool ok_unlock = gsys->set_difficulty_unlock_flags(rep.mirrored_unlock_flags);
        rep.synced_gsys = ok_frame && ok_vfx && ok_unlock;
    }

    if (title_ctx != nullptr && title_ctx->is_valid()) {
        const bool ok_maj = title_ctx->set_major_state(last_title_major_);
        const bool ok_sub = title_ctx->set_sub_state(last_title_sub_);
        rep.synced_title_ctx = ok_maj && ok_sub;
    }

    return rep;
}

GameplayCoordinatorSnapshot VjDecompGameplayCoordinator::snapshot() const noexcept {
    GameplayCoordinatorSnapshot snap{};
    snap.session_phase         = session_phase_;
    snap.selected_difficulty   = stage_fsm_.difficulty();
    snap.stage_phase           = stage_fsm_.phase();
    snap.current_episode       = stage_fsm_.current_episode_id();
    snap.difficulty_unlocks    = stage_fsm_.unlocks().unlock_flags;
    snap.cleared_episodes_mask = stage_fsm_.unlocks().cleared_episodes_mask;
    snap.shop_v_points         = shop_.v_points();
    snap.life_hearts           = shop_.life_hearts();
    snap.vfx_gauge_level       = shop_.vfx_gauge_level();
    snap.active_vfx_mode       = combat_sim_.active_mode();
    snap.active_vfx_bitmask    = last_vfx_bitmask_;
    snap.total_combat_frames   = combat_sim_.total_frames();
    snap.dispatch_audit        = dispatch_registry_.audit_report();
    return snap;
}

} // namespace vj::decompiled

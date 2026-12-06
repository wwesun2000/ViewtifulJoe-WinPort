#include "vj_recomp_combat_vfx_bosses.hpp"

#include <algorithm>
#include <cmath>

namespace vj::decompiled {

namespace {

struct CombatBinding {
    RecompCombatSymbolDesc desc;
    LiftedDispatchFn       fn;
};

constexpr std::array<CombatBinding, 22u> kCombatBindings{{
    {{recomp_combat_addrs::kFnVfxPass0Dispatcher,     "sub_801AA990", "recomp_vfx_pass0_dispatch"},       &recomp_vfx_pass0_dispatch},
    {{recomp_combat_addrs::kFnVfxPass1Dispatcher,     "sub_801AAA30", "recomp_vfx_pass1_dispatch"},       &recomp_vfx_pass1_dispatch},
    {{recomp_combat_addrs::kFnVfxPass2Dispatcher,     "sub_801AAAD0", "recomp_vfx_pass2_dispatch"},       &recomp_vfx_pass2_dispatch},
    {{recomp_combat_addrs::kFnVfxOrthoSetup,          "sub_801AACE8", "recomp_vfx_ortho_setup"},          &recomp_vfx_ortho_setup},
    {{recomp_combat_addrs::kFnVfxQuadEmitter,         "sub_801AB2EC", "recomp_vfx_quad_emitter"},         &recomp_vfx_quad_emitter},
    {{recomp_combat_addrs::kFnTitleFiberEntry,        "sub_8019E9F8", "recomp_title_fiber_entry"},        &recomp_title_fiber_entry},
    {{recomp_combat_addrs::kFnTitleStateDispatcher,   "sub_8019EA4C", "recomp_title_state_dispatcher"},   &recomp_title_state_dispatcher},
    {{recomp_combat_addrs::kFnState0BootProgScan,     "sub_8019ED38", "recomp_state0_boot_prog_scan"},    &recomp_state0_boot_prog_scan},
    {{recomp_combat_addrs::kFnState1TitleDatKickoff,  "sub_8019EEA4", "recomp_state1_title_dat_kickoff"}, &recomp_state1_title_dat_kickoff},
    {{recomp_combat_addrs::kFnState2TitleDatWait,     "sub_8019EF4C", "recomp_state2_title_dat_wait"},    &recomp_state2_title_dat_wait},
    {{recomp_combat_addrs::kFnState3LogoIntroMovie,   "sub_8019EFF0", "recomp_state3_logo_intro_movie"},  &recomp_state3_logo_intro_movie},
    {{recomp_combat_addrs::kFnState4TitleMenuEnter,   "sub_8019F2D0", "recomp_state4_title_menu_enter"},  &recomp_state4_title_menu_enter},
    {{recomp_combat_addrs::kFnState5TitleMenuSelect,  "sub_8019F848", "recomp_state5_title_menu_select"}, &recomp_state5_title_menu_select},
    {{recomp_combat_addrs::kFnState6DifficultySelect, "sub_8019FC1C", "recomp_state6_difficulty_select"}, &recomp_state6_difficulty_select},
    {{recomp_combat_addrs::kFnProgressiveScanFsm,     "sub_801A5390", "recomp_progressive_scan_fsm"},     &recomp_progressive_scan_fsm},
    {{recomp_combat_addrs::kFnSceneRenderCommit,      "sub_800E28E8", "recomp_scene_render_commit"},      &recomp_scene_render_commit},
    {{recomp_combat_addrs::kFnPostRenderOverlayCopy,  "sub_800E2960", "recomp_post_render_overlay_copy"}, &recomp_post_render_overlay_copy},
    {{recomp_combat_addrs::kFnXfbSwapAndPresent,      "sub_800E21D4", "recomp_xfb_swap_and_present"},     &recomp_xfb_swap_and_present},
    {{recomp_combat_addrs::kFnDisplayFadeOrClear,     "sub_800E24AC", "recomp_display_fade_or_clear"},    &recomp_display_fade_or_clear},
    {{recomp_combat_addrs::kFnAudioSeqTick,           "sub_80122FC0", "recomp_audio_seq_tick"},           &recomp_audio_seq_tick},
    {{recomp_combat_addrs::kFnDvdAramWorkerPoll,      "sub_8000B480", "recomp_dvd_aram_worker_poll"},     &recomp_dvd_aram_worker_poll},
    {{recomp_combat_addrs::kFnSubsystemInit,          "sub_800E53F0", "recomp_subsystem_init"},           &recomp_subsystem_init}
}};

constexpr std::array<RecompCombatSymbolDesc, 22u> kCombatSymbols{{
    kCombatBindings[0].desc,  kCombatBindings[1].desc,  kCombatBindings[2].desc,  kCombatBindings[3].desc,
    kCombatBindings[4].desc,  kCombatBindings[5].desc,  kCombatBindings[6].desc,  kCombatBindings[7].desc,
    kCombatBindings[8].desc,  kCombatBindings[9].desc,  kCombatBindings[10].desc, kCombatBindings[11].desc,
    kCombatBindings[12].desc, kCombatBindings[13].desc, kCombatBindings[14].desc, kCombatBindings[15].desc,
    kCombatBindings[16].desc, kCombatBindings[17].desc, kCombatBindings[18].desc, kCombatBindings[19].desc,
    kCombatBindings[20].desc, kCombatBindings[21].desc
}};

RecompCombatVfxBossesContext* as_ctx(void* p) noexcept {
    return static_cast<RecompCombatVfxBossesContext*>(p);
}

void complete_ret(RecompCombatVfxBossesContext* ctx, uint32_t r3) noexcept {
    if (ctx != nullptr && ctx->cpu != nullptr) {
        ctx->cpu->r[3] = r3;
        if (ctx->cpu->lr != 0u) {
            ctx->cpu->pc = ctx->cpu->lr;
        }
    }
}

uint32_t resolve_g_sys(RecompCombatVfxBossesContext* ctx) noexcept {
    if (ctx == nullptr || ctx->mem == nullptr) return 0u;
    uint32_t ptr = ctx->mem->read_u32(abi_anchors::kGSysPtrAddr);
    if (ptr < vj::runtime::kGcRamBase || ptr >= (vj::runtime::kGcRamBase + vj::runtime::kGcRamSize - 0x2000u)) {
        ptr = ctx->g_sys_default_va;
        (void)ctx->mem->write_u32(abi_anchors::kGSysPtrAddr, ptr);
    }
    return ptr;
}

} // namespace

void RecompCombatVfxBossesContext::reset_state(bool enable_sweet_mode) noexcept {
    active_vfx_mask      = kRecompVfxNone;
    vfx_gauge            = 100.0f;
    burned_out           = false;
    time_scale           = 1.0f;
    projectile_speed_mul = 1.0f;
    damage_mul           = 1.0f;
    v_point_mul          = 1.0f;
    camera_fovy_deg      = 45.0f;
    afterimage_ghosts    = 0u;
    fire_aura_active     = false;
    hitstop_frames_left  = 0u;
    sweet_mode           = enable_sweet_mode;
    sweet_guard_shields  = enable_sweet_mode ? 3u : 0u;
    player_hp            = 100;
    combo_hits           = 0u;
    total_v_points       = 0ull;
    last_move            = RecompComboMove::None;
    current_stage        = 1u;
    stage_cleared_mask   = 0u;
    difficulty_flags     = 0u;
    vfx_pass_ticks       = 0u;
    audio_ticks          = 0u;
    init_boss(RecompBossId::CharlesIII);
}

void RecompCombatVfxBossesContext::set_vfx_bitmask(uint32_t mask) noexcept {
    if (burned_out) {
        active_vfx_mask = kRecompVfxNone;
    } else {
        active_vfx_mask = mask & (kRecompVfxSlow | kRecompVfxMach | kRecompVfxZoom);
    }

    const bool slow = (active_vfx_mask & kRecompVfxSlow) != 0u;
    const bool mach = (active_vfx_mask & kRecompVfxMach) != 0u;
    const bool zoom = (active_vfx_mask & kRecompVfxZoom) != 0u;

    time_scale           = slow ? 0.40f : (mach ? 1.50f : 1.0f);
    projectile_speed_mul = slow ? 0.35f : 1.0f;
    damage_mul           = 1.0f * (slow ? 1.60f : 1.0f) * (zoom ? 1.50f : 1.0f);
    v_point_mul          = zoom ? 2.0f : (slow ? 1.25f : 1.0f);
    camera_fovy_deg      = zoom ? (45.0f * 0.72f) : 45.0f;
    afterimage_ghosts    = mach ? 4u : 0u;
    fire_aura_active     = mach && (combo_hits >= 4u);

    if (mem != nullptr) {
        const uint32_t g_sys = resolve_g_sys(this);
        (void)mem->write_u32(g_sys + GSysView::kOffVfxActiveBitmask, active_vfx_mask);
        (void)mem->write_f32(g_sys + GSysView::kOffCameraFovyDeg, camera_fovy_deg);
    }
}

void RecompCombatVfxBossesContext::step_vfx_and_combat_frame() noexcept {
    if (hitstop_frames_left > 0u) {
        --hitstop_frames_left;
    }
    if (active_vfx_mask != kRecompVfxNone && !burned_out) {
        float drain = 0.0f;
        if ((active_vfx_mask & kRecompVfxSlow) != 0u) drain += 1.2f;
        if ((active_vfx_mask & kRecompVfxMach) != 0u) drain += 1.0f;
        if ((active_vfx_mask & kRecompVfxZoom) != 0u) drain += 1.5f;
        vfx_gauge = std::max(0.0f, vfx_gauge - drain);
        if (vfx_gauge <= 0.0f) {
            burned_out = true;
            set_vfx_bitmask(kRecompVfxNone);
        }
    } else {
        vfx_gauge = std::min(100.0f, vfx_gauge + (burned_out ? 2.0f : 0.8f));
        if (burned_out && vfx_gauge >= 40.0f) {
            burned_out = false;
        }
    }
}

void RecompCombatVfxBossesContext::init_boss(RecompBossId boss) noexcept {
    active_boss = RecompBossRuntimeState{};
    active_boss.boss = boss;
    active_boss.phase = 1u;
    switch (boss) {
    case RecompBossId::CharlesIII:   active_boss.max_hp = 300; break;
    case RecompBossId::HulkDavidson: active_boss.max_hp = 400; break;
    case RecompBossId::GranBruce:    active_boss.max_hp = 450; break;
    case RecompBossId::AnotherJoe:   active_boss.max_hp = 500; break;
    case RecompBossId::FireLeo:
        active_boss.max_hp = 600;
        active_boss.flame_rings_remaining = 5u;
        break;
    case RecompBossId::KingBlue:
        active_boss.max_hp = 700;
        active_boss.cockpit_shield_hp = 120;
        break;
    }
    active_boss.hp = active_boss.max_hp;
}

int32_t RecompCombatVfxBossesContext::execute_combo_move(RecompComboMove move, int32_t base_damage) noexcept {
    if (move == RecompComboMove::None || base_damage <= 0 || active_boss.defeated) {
        return 0;
    }
    last_move = move;
    ++combo_hits;

    float move_mul = 1.0f;
    if (move == RecompComboMove::RedHotKick) {
        move_mul = 1.75f;
        hitstop_frames_left = 4u;
    } else if (move == RecompComboMove::ViewtifulForever) {
        move_mul = 2.50f;
        hitstop_frames_left = 8u;
    } else if (move == RecompComboMove::DodgeCounter) {
        move_mul = 1.50f;
        active_boss.stunned = true;
    }

    const bool mach = (active_vfx_mask & kRecompVfxMach) != 0u;
    const bool slow = (active_vfx_mask & kRecompVfxSlow) != 0u;
    fire_aura_active = mach && (combo_hits >= 4u);

    // Fire Leo flame ring peel requires Mach Speed or Slow dodge counter
    if (active_boss.boss == RecompBossId::FireLeo && active_boss.flame_rings_remaining > 0u) {
        if (mach || (slow && move == RecompComboMove::DodgeCounter)) {
            --active_boss.flame_rings_remaining;
            if (active_boss.flame_rings_remaining == 0u) {
                active_boss.stunned = true;
                active_boss.phase   = 2u;
            }
        }
        return 0; // Armor absorbed HP damage while rings remain
    }

    int32_t dealt = static_cast<int32_t>(std::lround(static_cast<float>(base_damage) * damage_mul * move_mul));
    if (active_boss.stunned) {
        dealt = static_cast<int32_t>(std::lround(static_cast<float>(dealt) * 1.25f));
    }

    // King Blue cockpit shield absorbs Phase 1 hits until broken
    if (active_boss.boss == RecompBossId::KingBlue && active_boss.cockpit_shield_hp > 0) {
        active_boss.cockpit_shield_hp = std::max(0, active_boss.cockpit_shield_hp - dealt);
        if (active_boss.cockpit_shield_hp == 0) {
            active_boss.phase = 2u;
            active_boss.stunned = true;
        }
        return dealt;
    }

    active_boss.hp = std::max(0, active_boss.hp - dealt);
    if (active_boss.hp == 0) {
        active_boss.defeated = true;
        active_boss.phase    = 3u;
    } else if (active_boss.hp <= active_boss.max_hp / 2 && active_boss.phase < 2u) {
        active_boss.phase = 2u;
    }

    total_v_points += static_cast<uint64_t>(std::lround(static_cast<float>(dealt) * v_point_mul * 10.0f));
    return dealt;
}

int32_t RecompCombatVfxBossesContext::apply_player_incoming_damage(int32_t raw_damage) noexcept {
    if (raw_damage <= 0) return 0;
    if (sweet_mode && sweet_guard_shields > 0u) {
        --sweet_guard_shields;
        return 0; // Sweet Mode auto-guard shield absorbs hit
    }
    const int32_t effective = sweet_mode ? std::max(1, raw_damage / 2) : raw_damage;
    player_hp = std::max(0, player_hp - effective);
    combo_hits = 0u;
    return effective;
}

bool RecompCombatVfxBossesContext::advance_stage_checkpoint(uint8_t completed_stage) noexcept {
    if (completed_stage < 1u || completed_stage > 7u) {
        return false;
    }
    stage_cleared_mask |= (1u << (completed_stage - 1u));
    if (completed_stage < 7u) {
        current_stage = static_cast<uint8_t>(completed_stage + 1u);
    }
    return true;
}

// ---- Lifted Entry-Point Handlers ----

int32_t recomp_vfx_pass0_dispatch(void* user_ctx, uint32_t vfx_mask, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    ctx->set_vfx_bitmask(vfx_mask);
    ctx->step_vfx_and_combat_frame();
    ++ctx->vfx_pass_ticks;
    complete_ret(ctx, ctx->active_vfx_mask);
    return static_cast<int32_t>(ctx->active_vfx_mask);
}

int32_t recomp_vfx_pass1_dispatch(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    ++ctx->vfx_pass_ticks;
    complete_ret(ctx, ctx->afterimage_ghosts);
    return static_cast<int32_t>(ctx->afterimage_ghosts);
}

int32_t recomp_vfx_pass2_dispatch(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    ++ctx->vfx_pass_ticks;
    complete_ret(ctx, ctx->fire_aura_active ? 1u : 0u);
    return ctx->fire_aura_active ? 1 : 0;
}

int32_t recomp_vfx_ortho_setup(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    complete_ret(ctx, 1u);
    return 1;
}

int32_t recomp_vfx_quad_emitter(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    const uint32_t quads = (ctx->active_vfx_mask != kRecompVfxNone) ? 2u : 0u;
    complete_ret(ctx, quads);
    return static_cast<int32_t>(quads);
}

int32_t recomp_title_fiber_entry(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    complete_ret(ctx, 1u);
    return 1;
}

int32_t recomp_title_state_dispatcher(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr || ctx->mem == nullptr) return -1;
    const uint8_t major = ctx->mem->read_u8(abi_anchors::kGTitleCtxBssAddr);
    complete_ret(ctx, major);
    return static_cast<int32_t>(major);
}

int32_t recomp_state0_boot_prog_scan(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr || ctx->mem == nullptr) return -1;
    (void)ctx->mem->write_u8(abi_anchors::kGTitleCtxBssAddr + 0u, 1u);
    complete_ret(ctx, 1u);
    return 1;
}

int32_t recomp_state1_title_dat_kickoff(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr || ctx->mem == nullptr) return -1;
    (void)ctx->mem->write_u8(abi_anchors::kGTitleCtxBssAddr + 0u, 2u);
    complete_ret(ctx, 2u);
    return 2;
}

int32_t recomp_state2_title_dat_wait(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr || ctx->mem == nullptr) return -1;
    (void)ctx->mem->write_u8(abi_anchors::kGTitleCtxBssAddr + 0u, 3u);
    complete_ret(ctx, 3u);
    return 3;
}

int32_t recomp_state3_logo_intro_movie(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr || ctx->mem == nullptr) return -1;
    (void)ctx->mem->write_u8(abi_anchors::kGTitleCtxBssAddr + 0u, 4u);
    complete_ret(ctx, 4u);
    return 4;
}

int32_t recomp_state4_title_menu_enter(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr || ctx->mem == nullptr) return -1;
    (void)ctx->mem->write_u8(abi_anchors::kGTitleCtxBssAddr + 0u, 5u);
    complete_ret(ctx, 5u);
    return 5;
}

int32_t recomp_state5_title_menu_select(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr || ctx->mem == nullptr) return -1;
    (void)ctx->mem->write_u8(abi_anchors::kGTitleCtxBssAddr + 0u, 6u);
    complete_ret(ctx, 6u);
    return 6;
}

int32_t recomp_state6_difficulty_select(void* user_ctx, uint32_t diff_flags, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    ctx->difficulty_flags = diff_flags;
    if (ctx->mem != nullptr) {
        const uint32_t g_sys = resolve_g_sys(ctx);
        (void)ctx->mem->write_u32(g_sys + GSysView::kOffDifficultyUnlockFlags, diff_flags);
    }
    complete_ret(ctx, diff_flags);
    return static_cast<int32_t>(diff_flags);
}

int32_t recomp_progressive_scan_fsm(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    complete_ret(ctx, 1u);
    return 1;
}

int32_t recomp_scene_render_commit(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    complete_ret(ctx, 1u);
    return 1;
}

int32_t recomp_post_render_overlay_copy(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    complete_ret(ctx, 1u);
    return 1;
}

int32_t recomp_xfb_swap_and_present(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    complete_ret(ctx, 1u);
    return 1;
}

int32_t recomp_display_fade_or_clear(void* user_ctx, uint32_t fade_val, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    if (ctx->mem != nullptr) {
        const uint32_t g_sys = resolve_g_sys(ctx);
        (void)ctx->mem->write_u8(g_sys + GSysView::kOffDisplayFadeOrClear, static_cast<uint8_t>(fade_val & 0xFFu));
    }
    complete_ret(ctx, fade_val & 0xFFu);
    return static_cast<int32_t>(fade_val & 0xFFu);
}

int32_t recomp_audio_seq_tick(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    ++ctx->audio_ticks;
    complete_ret(ctx, ctx->audio_ticks);
    return static_cast<int32_t>(ctx->audio_ticks);
}

int32_t recomp_dvd_aram_worker_poll(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    complete_ret(ctx, 1u);
    return 1;
}

int32_t recomp_subsystem_init(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    complete_ret(ctx, 1u);
    return 1;
}

const RecompCombatSymbolDesc* recomp_combat_vfx_bosses_table(size_t& out_count) noexcept {
    out_count = kCombatSymbols.size();
    return kCombatSymbols.data();
}

RecompCombatRegistrationSummary register_recomp_combat_vfx_bosses(
    DecompDispatchRegistry& reg,
    const std::filesystem::path& symbols_json_path
) {
    RecompCombatRegistrationSummary summary{};
    reg.configure_text_bounds(recomp_combat_addrs::kTextStart, recomp_combat_addrs::kTextEnd);

    if (!symbols_json_path.empty()) {
        size_t loaded = 0u;
        if (reg.load_symbol_manifest_file(symbols_json_path, loaded)) {
            summary.manifest_loaded = true;
            summary.symbols_loaded  = loaded;
        }
    }

    if (!summary.manifest_loaded) {
        for (const auto& entry : kCombatBindings) {
            if (reg.register_known_entry_point(entry.desc.ppc_va, entry.desc.symbol_name)) {
                ++summary.symbols_loaded;
            }
        }
    }

    for (const auto& entry : kCombatBindings) {
        const auto st = reg.register_handler(entry.desc.ppc_va, entry.desc.handler_label, entry.fn, true);
        if (st == DispatchRegisterStatus::Ok) {
            ++summary.handlers_registered;
        } else {
            ++summary.handlers_failed;
        }
    }

    const auto audit = reg.audit_report();
    summary.rejected_non_entry   = audit.rejected_non_entry;
    summary.rejected_out_of_text = audit.rejected_out_of_text;
    return summary;
}

} // namespace vj::decompiled

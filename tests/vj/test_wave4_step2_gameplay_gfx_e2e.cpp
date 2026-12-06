#include "vj_decomp_boss_ai_act1.hpp"
#include "vj_decomp_boss_ai_act2.hpp"
#include "vj_decomp_enemy_dodge_ai.hpp"
#include "vj_decomp_player_combat_moves.hpp"
#include "vj_widescreen_scissor_guard.hpp"
#include "vj_comic_bubble_fitter.hpp"
#include "vj_launcher_region_validator.hpp"
#include "vj_launcher_mod_preview_model.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "FAIL line " << line << ": " << expr << '\n';
    }
}

#define CHECK(x) check((x), #x, __LINE__)

bool approx_eq(float a, float b, float eps = 0.05f) {
    return std::fabs(a - b) <= eps;
}

} // namespace

int main() {
    // ------------------------------------------------------------------------
    // 1. Decomp Boss AI Act 1 (VjBossAiAct1Model)
    // ------------------------------------------------------------------------
    {
        using namespace vj::decompiled;
        VjBossAiAct1Model act1;
        act1.init_encounter(BossAct1Kind::HulkDavidson, BossAct1Difficulty::Adult);
        const auto s0 = act1.snapshot();
        CHECK(s0.boss == BossAct1Kind::HulkDavidson);
        CHECK(s0.current_hp > 0 && s0.current_hp == s0.max_hp);
        CHECK(!act1.is_defeated());
        CHECK(VjBossAiAct1Model::difficulty_aggression_scale(BossAct1Difficulty::UltraVRated) >
              VjBossAiAct1Model::difficulty_aggression_scale(BossAct1Difficulty::Sweet));

        const BossAct1VfxInput vfx_zoom_slow{true, true, false, false};
        CHECK(VjBossAiAct1Model::compute_vfx_damage_multiplier(BossAct1Phase::Stunned, vfx_zoom_slow) >=
              VjBossAiAct1Model::compute_vfx_damage_multiplier(BossAct1Phase::Idle, BossAct1VfxInput{}));

        CHECK(act1.trigger_move_telegraph(BossAct1Move::HulkRocketBarrage));
        CHECK(act1.snapshot().active_move == BossAct1Move::HulkRocketBarrage);
        CHECK(act1.snapshot().phase == BossAct1Phase::Telegraph);

        const auto s1 = act1.step_frame(BossAct1VfxInput{true, false, false, true});
        CHECK(s1.total_frames >= 1ull);

        const int32_t dmg = act1.apply_player_hit(40, vfx_zoom_slow);
        CHECK(dmg > 0);
        CHECK(act1.snapshot().current_hp < s0.max_hp);
    }

    // ------------------------------------------------------------------------
    // 2. Decomp Boss AI Act 2 (VjBossAiAct2Model)
    // ------------------------------------------------------------------------
    {
        using namespace vj::decompiled;
        VjBossAiAct2Model act2;
        act2.init_encounter(BossAct2Kind::AnotherJoe, BossAct2Difficulty::Adult);
        CHECK(act2.snapshot().boss == BossAct2Kind::AnotherJoe);
        CHECK(act2.snapshot().current_hp > 0);
        CHECK(act2.summon_another_joe_clones(2u));
        CHECK(act2.is_real_clone_slot(2u));
        CHECK(!act2.is_real_clone_slot(0u));
        CHECK(act2.trigger_six_cannon_lock());
        CHECK(act2.snapshot().six_cannon_locked);

        act2.init_encounter(BossAct2Kind::FireLeo, BossAct2Difficulty::VRated);
        CHECK(act2.snapshot().flame_rings_remaining == kBossAct2FireLeoMaxRings);
        CHECK(act2.trigger_fire_leo_magma_burst());
        CHECK(act2.snapshot().magma_burst_active);

        act2.init_encounter(BossAct2Kind::KingBlue, BossAct2Difficulty::Adult);
        CHECK(act2.raise_king_blue_lightning_barrier());
        CHECK(act2.snapshot().lightning_barrier_up);
    }

    // ------------------------------------------------------------------------
    // 3. Decomp Enemy Squadron & Dodge-Counter AI (VjDecompEnemyDodgeAi)
    // ------------------------------------------------------------------------
    {
        using namespace vj::decompiled;
        CHECK(VjDecompEnemyDodgeAi::skulls_visible_for_difficulty(EnemyDodgeDifficulty::Adult));
        CHECK(!VjDecompEnemyDodgeAi::skulls_visible_for_difficulty(EnemyDodgeDifficulty::UltraVRated));

        VjDecompEnemyDodgeAi squad;
        squad.reset(EnemyDodgeDifficulty::Adult);
        CHECK(squad.spawn_enemy(1u, EnemyDodgeArchetype::Bianky, 10.0f));
        CHECK(squad.spawn_enemy(2u, EnemyDodgeArchetype::Joker, 22.0f));
        CHECK(squad.stats().total_units == 2u);
        CHECK(squad.stats().alive_units == 2u);

        CHECK(squad.start_attack_telegraph(1u, EnemyDodgeHeight::High, 24u));
        const EnemyDodgeUnit* u1 = squad.find_unit(1u);
        CHECK(u1 != nullptr && u1->state == EnemyDodgeState::Telegraph);
        CHECK(u1 != nullptr && u1->skull_cue_visible);

        CHECK(squad.try_dodge_counter(1u, EnemyDodgeHeight::High, true));
        CHECK(squad.find_unit(1u)->state == EnemyDodgeState::Dizzy);
        CHECK(squad.stats().dodge_counters_total >= 1u);

        const auto bowl = squad.launch_knockback_bowling(1u, 14.0f, 35, true);
        CHECK(bowl.launcher_unit_id == 1u);

        squad.reset(EnemyDodgeDifficulty::UltraVRated);
        CHECK(squad.stats().skulls_suppressed);
    }

    // ------------------------------------------------------------------------
    // 4. Decomp Player Combat Moveset (VjDecompPlayerCombatMoves)
    // ------------------------------------------------------------------------
    {
        using namespace vj::decompiled;
        VjDecompPlayerCombatMoves moves;
        moves.reset();
        CHECK(moves.snapshot().active_move == PlayerMoveKind::Idle);
        CHECK(moves.is_move_unlocked(PlayerMoveKind::Punch1));
        CHECK(!moves.is_move_unlocked(PlayerMoveKind::RedHotOneHundred));

        PlayerMoveUnlockRanks ranks{};
        ranks.red_hot_one_hundred_rank = 1u;
        ranks.viewtiful_forever_rank = 1u;
        ranks.ukemi_rank = 1u;
        moves.set_unlock_ranks(ranks);
        CHECK(moves.is_move_unlocked(PlayerMoveKind::RedHotOneHundred));
        CHECK(moves.is_move_unlocked(PlayerMoveKind::ViewtifulForever));

        const auto spec = VjDecompPlayerCombatMoves::spec_for_move(PlayerMoveKind::RedHotOneHundred);
        CHECK(spec.flurry_hits >= 1u);

        const PlayerMoveVfxContext vfx_sz{true, false, true, false, false, 1u};
        CHECK(moves.compute_move_damage(PlayerMoveKind::Punch1, vfx_sz) >=
              moves.compute_move_damage(PlayerMoveKind::Punch1, PlayerMoveVfxContext{}));

        CHECK(moves.request_move(PlayerMoveKind::Punch1, PlayerMoveVfxContext{}));
        CHECK(moves.snapshot().active_move == PlayerMoveKind::Punch1);
        const auto msnap = moves.step_frame(true);
        CHECK(msnap.total_steps >= 1ull);
    }

    // ------------------------------------------------------------------------
    // 5. GFX Widescreen Projection & Scissor Guard (VjWidescreenScissorGuard)
    // ------------------------------------------------------------------------
    {
        using namespace vj::gfx;
        VjWidescreenScissorGuard guard;
        guard.set_aspect_mode(WsGuardAspectMode::Widescreen169);
        CHECK(guard.aspect_mode() == WsGuardAspectMode::Widescreen169);
        CHECK(VjWidescreenScissorGuard::target_aspect_ratio(WsGuardAspectMode::Widescreen169) >
              kWsGuardBaseAspect43);
        CHECK(VjWidescreenScissorGuard::widescreen_expand_factor(WsGuardAspectMode::Ultrawide219) >
              VjWidescreenScissorGuard::widescreen_expand_factor(WsGuardAspectMode::Widescreen169));

        const auto ortho = guard.compute_centered_hud_ortho();
        CHECK(ortho.left < 0.0f);
        CHECK(ortho.right > kWsGuardHudWidth);
        CHECK(approx_eq(ortho.hud_pixel_aspect_ratio, 1.0f));

        const auto fmv_rect = VjWidescreenScissorGuard::compute_fmv_43_rect(1920u, 1080u);
        CHECK(fmv_rect.width == 1440u && fmv_rect.height == 1080u && fmv_rect.x == 240u);

        const auto sc = guard.adapt_scissor_box(
            WsGuardRect{0u, 0u, 640u, 480u}, 1920u, 1080u, true, false);
        CHECK(sc.fmv_locked_43);
        CHECK(sc.pillarbox_active);
        CHECK(sc.clamped_rect.width <= 1440u);
    }

    // ------------------------------------------------------------------------
    // 6. L10n Comic Speech Bubble Fitter (VjComicBubbleFitter)
    // ------------------------------------------------------------------------
    {
        using namespace vj::l10n;
        const auto sb = VjComicBubbleFitter::compute_safe_bounds(
            BubbleAspectMode::Ratio16x9, BubbleKind::SpeechBubble);
        CHECK(sb.canvas_w > 640.0f && sb.width > 0.0f && sb.height > 0.0f);
        CHECK(VjComicBubbleFitter::measure_display_cols("Viewtiful乔") == 11u);

        const std::string wrapped = VjComicBubbleFitter::wrap_text_kinsoku(
            "变身吧，乔！快使用慢动作反击敌人！", 14u);
        CHECK(!wrapped.empty());

        VjComicBubbleFitter fitter;
        BubbleFitRequest req{};
        req.utf8_text = "好戏开场了！按下慢动作键即可触发电影级反击！";
        req.aspect = BubbleAspectMode::Ratio16x9;
        req.portrait.side = BubblePortraitSide::Left;
        req.portrait.rect = BubbleRect{48.0f, 260.0f, 120.0f, 150.0f};
        const auto fit = fitter.fit_bubble(req);
        CHECK(fit.line_count >= 1u);
        CHECK(fit.bubble_rect.x >= fit.safe_bounds.x - 0.1f);
        CHECK(fit.bubble_rect.right() <= fit.safe_bounds.x + fit.safe_bounds.width + 0.1f);
        CHECK(!fit.overlaps_portrait);
    }

    // ------------------------------------------------------------------------
    // 7. Static Launcher Region & Template Validator (VjLauncherRegionValidator)
    // ------------------------------------------------------------------------
    {
        using namespace vj::launcher;
        std::array<uint8_t, kRegionValMinHeaderBytes> hdr{};
        const char gid[6] = {'G', 'V', 'F', 'J', '0', '8'};
        for (std::size_t i = 0u; i < 6u; ++i) {
            hdr[i] = static_cast<uint8_t>(gid[i]);
        }
        hdr[28u] = 0xC2u;
        hdr[29u] = 0x33u;
        hdr[30u] = 0x9Fu;
        hdr[31u] = 0x3Du;

        const auto probe = VjLauncherRegionValidator::probe_header_bytes(hdr);
        CHECK(probe.valid_gc_magic);
        CHECK(probe.is_supported_vj);
        CHECK(probe.region == RegionValRegion::JapanRevival);
        CHECK(probe.game_id == "GVFJ08");
        CHECK(probe.sweet_mode_available);
        CHECK(!VjLauncherRegionValidator::format_region_badge(probe, RegionValBadgeLocale::ZhCn).empty());

        RegionValUserSettingsView clean_cfg{};
        clean_cfg.iso_path = "";
        const auto tpl_ok = VjLauncherRegionValidator::validate_clean_template(clean_cfg);
        CHECK(tpl_ok.safe_for_tracking);
        CHECK(tpl_ok.violations.empty());
        CHECK(VjLauncherRegionValidator::contains_local_absolute_path("/home/player/disc.iso"));
    }

    // ------------------------------------------------------------------------
    // 8. Static Launcher Mod Preview Model (VjLauncherModPreviewModel)
    // ------------------------------------------------------------------------
    {
        using namespace vj::launcher;
        VjLauncherModPreviewModel mod_ui;
        CHECK(mod_ui.add_mod(ModPrevEntry{"hd_hud", "HD Comic HUD", "1.0.0", true, 0}));
        CHECK(mod_ui.add_mod(ModPrevEntry{"zh_font", "Comic CJK Font", "1.1.0", true, 0}));
        CHECK(mod_ui.mod_count() == 2u);
        CHECK(mod_ui.enabled_mod_count() == 2u);

        CHECK(mod_ui.select_index(1u));
        CHECK(mod_ui.move_selected_up());
        CHECK(mod_ui.selected_index() == 0u);
        CHECK(mod_ui.selected_mod() != nullptr && mod_ui.selected_mod()->id == "zh_font");
        CHECK(mod_ui.toggle_selected_enabled());
        CHECK(mod_ui.enabled_mod_count() == 1u);

        mod_ui.set_preview_locale(ModPrevLocale::ZhCn);
        CHECK(!mod_ui.preview_sample_headline().empty());
        CHECK(VjLauncherModPreviewModel::comic_palette_swatches().size() ==
              VjLauncherModPreviewModel::kSwatchCount);
        CHECK(mod_ui.export_state_json().find("zh_font") != std::string::npos);
    }

    std::cout << "Wave4 Step 2 E2E tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0 && g_passed >= 36) ? 0 : 1;
}

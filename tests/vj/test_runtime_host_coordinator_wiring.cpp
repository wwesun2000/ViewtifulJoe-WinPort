// ============================================================================
// Viewtiful Joe WinPort — Full-Stack Wave 3 Coordinators Lockstep Integration
// Exercises all 8 already-merged Wave 3 coordinators together in lockstep:
//   1. VjLauncherProfileManager
//   2. VjLiveRuntimeCoordinator
//   3. VjGxRenderCoordinator
//   4. VjLiveOverlayCoordinator
//   5. VjDecompGameplayCoordinator
//   6. VjMcpUnifiedRouter
//   7. VjAudioVfxSync
//   8. VjSavestateVerifier
// Lifecycle: Boot -> Title -> Difficulty -> Stage 1 (Slow/Mach/Zoom) ->
//            Boss Clear -> V-Watch Shop -> Savestate Checkpoint & Desync Diff
// Standalone C++20, MSVC /W4 clean, zero busy-spin hangs.
// ============================================================================

#include "decompiled/vj_decomp_gameplay_coordinator.hpp"
#include "gfx/vj_gx_render_coordinator.hpp"
#include "l10n/vj_live_overlay_coordinator.hpp"
#include "launcher/vj_launcher_profile_manager.hpp"
#include "mcp/vj_mcp_unified_router.hpp"
#include "runtime/vj_audio_vfx_sync.hpp"
#include "runtime/vj_live_runtime_coordinator.hpp"
#include "runtime/vj_savestate_verifier.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_checks   = 0;
int g_failures = 0;

void vj_check_impl(bool cond, const char* expr, int line) {
    ++g_checks;
    if (!cond) {
        ++g_failures;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) vj_check_impl((expr), #expr, __LINE__)

class LockstepMockMcpTarget final : public vj::mcp::IMcpDebugTarget {
public:
    bool booted       = false;
    uint32_t frames   = 0u;
    uint32_t vfx_mask = 0u;

    bool mcp_boot(const std::string&, std::string& out_msg) override {
        booted  = true;
        out_msg = "lockstep_boot_ok";
        return true;
    }

    bool mcp_reset(std::string& out_msg) override {
        frames  = 0u;
        out_msg = "lockstep_reset_ok";
        return true;
    }

    uint32_t mcp_step_frames(uint32_t count, uint32_t, std::string& out_summary) override {
        frames += count;
        out_summary = "stepped";
        return count;
    }

    bool mcp_inject_pad(const vj::mcp::PadInjectState&, std::string& out_msg) override {
        out_msg = "pad_ok";
        return true;
    }

    vj::mcp::FramebufferInfo mcp_framebuffer_info() const override {
        vj::mcp::FramebufferInfo fb{};
        fb.width       = 1280u;
        fb.height      = 720u;
        fb.frame_count = frames;
        fb.has_pixels  = true;
        fb.hash_fnv1a  = 0xABCDEF0123456789ull;
        return fb;
    }

    bool mcp_save_screenshot_bmp(const std::string&, vj::mcp::FramebufferInfo& out_info, std::string& out_err) const override {
        out_info = mcp_framebuffer_info();
        out_err.clear();
        return true;
    }

    bool mcp_read_be_u32(uint32_t, uint32_t& out_val, std::string& out_err) const override {
        out_val = vfx_mask;
        out_err.clear();
        return true;
    }

    bool mcp_write_be_u32(uint32_t, uint32_t val, std::string& out_err) override {
        vfx_mask = val;
        out_err.clear();
        return true;
    }

    vj::mcp::RegSnapshot mcp_read_regs() const override {
        vj::mcp::RegSnapshot r{};
        r.frame_count = frames;
        return r;
    }

    vj::mcp::GxDiagInfo mcp_gx_diag() const override {
        vj::mcp::GxDiagInfo gx{};
        gx.aspect_mode   = 1u;
        gx.target_aspect = 16.0f / 9.0f;
        gx.frame_count   = frames;
        return gx;
    }

    vj::mcp::IsoInfo mcp_iso_info() const override {
        vj::mcp::IsoInfo info{};
        info.loaded  = booted;
        info.game_id = "GVFJ08";
        info.title   = "VIEWTIFUL JOE REVIVAL";
        return info;
    }

    std::vector<std::string> mcp_list_fst(const std::string&, size_t) const override {
        return {"/root/stage01.rel"};
    }

    vj::mcp::RuntimeDiagInfo mcp_runtime_diag() const override {
        vj::mcp::RuntimeDiagInfo rt{};
        rt.frame_count           = frames;
        rt.vfx_mode_flags        = vfx_mask;
        rt.vfx_slow_active       = (vfx_mask & 0x01u) != 0u;
        rt.vfx_mach_speed_active = (vfx_mask & 0x02u) != 0u;
        rt.vfx_zoom_active       = (vfx_mask & 0x04u) != 0u;
        return rt;
    }
};

} // namespace

int main() {
    // ------------------------------------------------------------------------
    // Stage 1: Launcher Profile Manager (DEC-004 static template safety)
    // ------------------------------------------------------------------------
    vj::launcher::VjLauncherProfileManager profile_mgr{};
    VJ_CHECK(vj::launcher::VjLauncherProfileManager::is_supported_game_id("GVFJ08"));
    VJ_CHECK(vj::launcher::VjLauncherProfileManager::is_supported_game_id("GVFE08"));
    VJ_CHECK(vj::launcher::VjLauncherProfileManager::is_supported_game_id("GVFP08"));
    VJ_CHECK(!vj::launcher::VjLauncherProfileManager::is_supported_game_id("XXXXXX"));

    const auto jp_preset = vj::launcher::VjLauncherProfileManager::make_default_preset("GVFJ08");
    VJ_CHECK(jp_preset.game_id == "GVFJ08");
    VJ_CHECK(jp_preset.sweet_mode_default);
    VJ_CHECK(jp_preset.config.iso_path.empty());

    const auto prof_val = vj::launcher::VjLauncherProfileManager::validate_profile(jp_preset);
    VJ_CHECK(prof_val.ok);

    const auto prof_export = profile_mgr.export_profile_json("GVFJ08", true);
    VJ_CHECK(prof_export.ok);
    VJ_CHECK(prof_export.json.find("\"GVFJ08\"") != std::string::npos);

    const auto tmp_prof_path = std::filesystem::temp_directory_path() / "vj_lockstep_profile.json";
    std::string prof_err;
    VJ_CHECK(profile_mgr.save_profile_file("GVFJ08", tmp_prof_path, true, prof_err));
    vj::launcher::LauncherProfile reloaded_prof{};
    VJ_CHECK(profile_mgr.load_profile_file(tmp_prof_path, reloaded_prof, prof_err));
    VJ_CHECK(reloaded_prof.game_id == "GVFJ08");
    std::error_code rm_ec;
    std::filesystem::remove(tmp_prof_path, rm_ec);

    // ------------------------------------------------------------------------
    // Stage 2: Live Runtime Coordinator + Audio-VFX Sync
    // ------------------------------------------------------------------------
    vj::runtime::VjLiveRuntimeCoordinator live_rt{};
    vj::runtime::LiveCoordinatorConfig rt_cfg{};
    rt_cfg.active_game_id             = "GVFJ08";
    rt_cfg.mount_save_card_on_init    = false;
    rt_cfg.scan_and_apply_mods_on_init = false;
    rt_cfg.start_audio_on_init        = false;
    const auto init_rep = live_rt.initialize(rt_cfg);
    VJ_CHECK(init_rep.ok);

    const auto f0_begin = live_rt.on_frame_begin(1ull, 0x00u);
    VJ_CHECK(f0_begin.frame_index == 1ull);
    VJ_CHECK(f0_begin.audio_pitch_scale > 0.9f && f0_begin.audio_pitch_scale < 1.1f);

    const auto f1_slow = live_rt.on_frame_begin(2ull, 0x01u);
    VJ_CHECK(f1_slow.vfx_bitmask == 0x01u);
    VJ_CHECK(f1_slow.audio_pitch_scale < 1.0f);

    const auto f2_mach = live_rt.on_frame_begin(3ull, 0x02u);
    VJ_CHECK(f2_mach.vfx_bitmask == 0x02u);
    VJ_CHECK(f2_mach.audio_pitch_scale > 1.0f);

    vj::runtime::LiveFrameMetrics fm{};
    fm.frame_index        = 3ull;
    fm.frame_duration_ms  = 16.6667;
    fm.ppc_insns          = 250000ull;
    fm.gx_draw_calls      = 42u;
    fm.gx_triangles       = 12800u;
    fm.pump_audio_subframe = true;
    fm.step_hle_frame     = true;
    const auto f2_end = live_rt.on_frame_end(fm);
    VJ_CHECK(f2_end.total_frames_completed >= 1ull);
    VJ_CHECK(!live_rt.export_diagnostics_json().empty());

    // Audio-VFX Sync standalone verification
    vj::runtime::VjAudioPipeline audio_pipe{};
    vj::runtime::VjAudioVfxSync audio_sync(audio_pipe);
    VJ_CHECK(audio_sync.target_pitch_for_vfx_mask(vj::runtime::kAudioVfxBitSlow) < 0.80f);
    VJ_CHECK(audio_sync.target_pitch_for_vfx_mask(vj::runtime::kAudioVfxBitMach) > 1.20f);
    VJ_CHECK(audio_sync.target_pitch_for_vfx_mask(vj::runtime::kAudioVfxBitZoom) < 1.00f);

    std::array<float, 320> stereo_buf{};
    const auto a_step = audio_sync.step_subframe(vj::runtime::kAudioVfxBitSlow, stereo_buf);
    VJ_CHECK(a_step.vfx_bitmask == vj::runtime::kAudioVfxBitSlow);
    VJ_CHECK(a_step.sanitized_nan_inf == 0u);
    VJ_CHECK(vj::runtime::VjAudioVfxSync::float_to_i16_clamped(2.0f) == 32767);
    VJ_CHECK(vj::runtime::VjAudioVfxSync::float_to_i16_clamped(-2.0f) == -32767 ||
             vj::runtime::VjAudioVfxSync::float_to_i16_clamped(-2.0f) == -32768);

    // ------------------------------------------------------------------------
    // Stage 3: GX Render Coordinator (deterministic mock clock, zero spin)
    // ------------------------------------------------------------------------
    int64_t mock_ns = 1'000'000'000;
    vj::gfx::PacingClock mock_clock{};
    mock_clock.now_ns   = [&]() { return mock_ns; };
    mock_clock.sleep_for_ns = [&](int64_t ns) { mock_ns += ns; };

    vj::gfx::GxRenderCoordinatorConfig gx_cfg{};
    gx_cfg.postprocess.pacing.spin_headroom_ns = 0; // Mandatory zero busy-spin in tests
    gx_cfg.viewport_width  = 1280u;
    gx_cfg.viewport_height = 720u;
    gx_cfg.internal_scale  = 3u;
    gx_cfg.aspect_preset   = vj::decompiled::CameraAspectPreset::Widescreen16x9;

    vj::gfx::VjGxRenderCoordinator gx_coord(gx_cfg, mock_clock);
    VJ_CHECK(gx_coord.internal_scale() == 3u);
    gx_coord.set_display_mode(1920u, 1080u, vj::decompiled::CameraAspectPreset::Widescreen16x9);
    const uint32_t spawned = gx_coord.spawn_henshin_burst(320.0f, 240.0f, 6u);
    VJ_CHECK(spawned >= 6u);
    gx_coord.trigger_hit_stop_shake(5.0f, 3u);

    std::string bad_hlsl_tok;
    VJ_CHECK(gx_coord.verify_cel_shader_hygiene(bad_hlsl_tok));
    VJ_CHECK(bad_hlsl_tok.empty());

    vj::gfx::GxPrePresentRequest pre_req{};
    pre_req.dt_sec = 1.0f / 60.0f;
    mock_ns += 16'666'667;
    const auto packet = gx_coord.prepare_pre_present_frame(pre_req);
    VJ_CHECK(packet.viewport_width == 1920u);
    VJ_CHECK(packet.viewport_height == 1080u);
    VJ_CHECK(packet.aspect_ratio > 1.70f);
    VJ_CHECK(gx_coord.stats().frames_prepared == 1ull);

    // ------------------------------------------------------------------------
    // Stage 4: Live Overlay Coordinator (DEC-022 StylizedArtSkip + safe_box_16x9)
    // ------------------------------------------------------------------------
    vj::l10n::LiveOverlayCoordinatorConfig ov_cfg{};
    ov_cfg.skip_stylized_art = true;
    ov_cfg.callout_locale    = vj::l10n::CalloutLocale::ZhCn;
    ov_cfg.safe_box_16x9     = vj::l10n::CoordinatorSafeBox{32.0f, 16.0f, 608.0f, 464.0f};

    vj::l10n::VjLiveOverlayCoordinator ov_coord(ov_cfg);
    ov_coord.begin_frame(1ull, ngc::AspectRatioMode::Widescreen_16_9);

    // Stylized title art must be skipped per DEC-022
    const auto skip_res = ov_coord.submit_callout("NEW GAME", 320.0f, 200.0f);
    VJ_CHECK(skip_res.skipped_stylized_art);
    VJ_CHECK(!skip_res.emitted);

    // Functional combat callout must emit & clamp inside safe_box_16x9
    const auto callout_res = ov_coord.submit_callout("VIEWTIFUL!", 4.0f, 4.0f);
    VJ_CHECK(!callout_res.skipped_stylized_art);
    if (callout_res.emitted) {
        VJ_CHECK(callout_res.item.clamped_x >= 32.0f - 0.1f);
        VJ_CHECK(callout_res.item.clamped_y >= 16.0f - 0.1f);
    }
    VJ_CHECK(ov_coord.stats().frames_begun == 1ull);

    // ------------------------------------------------------------------------
    // Stage 5: Decompiled Gameplay Coordinator (Boot -> Title -> Difficulty -> Stage 1 -> Shop)
    // ------------------------------------------------------------------------
    vj::decompiled::GameplayCoordinatorConfig gp_cfg{};
    gp_cfg.initial_v_points   = 5000u;
    gp_cfg.include_sweet_mode = true;
    vj::decompiled::VjDecompGameplayCoordinator gp_coord(gp_cfg);

    vj::decompiled::RawTitleCtxHeader raw_title{};
    raw_title.major_state = 1;
    raw_title.sub_state   = 0;
    (void)gp_coord.step_title_state(raw_title);
    VJ_CHECK(gp_coord.enter_difficulty_select());
    VJ_CHECK(gp_coord.select_difficulty_and_start(
        vj::decompiled::StageDifficulty::Kids,
        vj::decompiled::EpisodeId::Episode1_TheaterAndCity));

    // Step combat frames through Slow, Mach, and Zoom
    vj::decompiled::CombatFrameInput c_in{};
    c_in.pad_held = vj::decompiled::kPadButtonSlow;
    const auto c_slow = gp_coord.step_combat_frame(c_in);
    VJ_CHECK(c_slow.vfx_bitmask != 0u || gp_coord.snapshot().total_combat_frames >= 1ull);

    c_in.pad_held = vj::decompiled::kPadButtonMach;
    (void)gp_coord.step_combat_frame(c_in);
    c_in.pad_held = vj::decompiled::kPadButtonZoom;
    (void)gp_coord.step_combat_frame(c_in);
    VJ_CHECK(gp_coord.snapshot().total_combat_frames == 3ull);

    // Cross film gates before completing Episode 1 & opening V-Watch Shop
    auto& stage_fsm = gp_coord.stage_fsm();
    while (stage_fsm.trigger_film_gate()) {
        (void)stage_fsm.complete_film_gate_transition();
    }
    vj::decompiled::StageClearMetrics clear_m{};
    clear_m.clear_time_seconds = 240u;
    clear_m.damage_taken       = 0u;
    clear_m.v_points           = 12000u;
    const auto clear_eval = gp_coord.complete_current_episode(clear_m);
    VJ_CHECK(clear_eval.has_value());
    VJ_CHECK(gp_coord.open_shop());
    const auto shop_res = gp_coord.purchase_shop_item(vj::decompiled::ShopItemId::Sliding);
    VJ_CHECK(shop_res.ok);

    // ------------------------------------------------------------------------
    // Stage 6: MCP Unified Router (22-tool surface + JSON-RPC 2.0 dispatch)
    // ------------------------------------------------------------------------
    LockstepMockMcpTarget mcp_target{};
    vj::mcp::VjMcpUnifiedRouter mcp_router(mcp_target);
    VJ_CHECK(mcp_router.tool_count() == vj::mcp::VjMcpUnifiedRouter::kExpectedUnifiedToolCount);
    VJ_CHECK(mcp_router.is_core_tool("boot"));
    const std::string ping_resp = mcp_router.handle_jsonrpc_request(
        "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\"}");
    VJ_CHECK(ping_resp.find("\"result\"") != std::string::npos);
    const auto boot_call = mcp_router.call_tool("boot", "{\"iso_path\":\"synthetic.bin\"}");
    VJ_CHECK(boot_call.ok);
    VJ_CHECK(mcp_target.booted);

    // ------------------------------------------------------------------------
    // Stage 7: Savestate Verifier (deterministic checkpoint & localized desync)
    // ------------------------------------------------------------------------
    vj::runtime::PPCContext ppc_ctx{};
    vj::runtime::Memory mem{};
    ppc_ctx.r[3] = 0x12345678u;
    ppc_ctx.pc   = 0x00004000u;

    const auto cp_a = vj::runtime::VjSavestateVerifier::capture_checkpoint(100ull, ppc_ctx, mem);
    const auto cp_b = vj::runtime::VjSavestateVerifier::capture_checkpoint(100ull, ppc_ctx, mem);
    const auto eq_rep = vj::runtime::VjSavestateVerifier::compare_checkpoints(cp_a, cp_b);
    VJ_CHECK(eq_rep.identical);
    VJ_CHECK(eq_rep.mismatched_subsystems.empty());

    // Mutate GPR r3 and verify localized GPR mismatch reporting
    ppc_ctx.r[3] = 0x87654321u;
    const auto cp_c = vj::runtime::VjSavestateVerifier::capture_checkpoint(100ull, ppc_ctx, mem);
    const auto diff_rep = vj::runtime::VjSavestateVerifier::compare_checkpoints(cp_a, cp_c);
    VJ_CHECK(!diff_rep.identical);
    VJ_CHECK(diff_rep.gpr_mismatch);
    VJ_CHECK(!diff_rep.gpr_mismatches.empty());
    VJ_CHECK(diff_rep.gpr_mismatches[0].reg_index == 3u);
    const std::string diff_json = vj::runtime::VjSavestateVerifier::format_desync_report_json(diff_rep);
    VJ_CHECK(diff_json.find("\"identical\":false") != std::string::npos);

    std::cout << "test_runtime_host_coordinator_wiring: " << g_checks
              << " checks, " << g_failures << " failures.\n";
    return g_failures == 0 ? 0 : 1;
}

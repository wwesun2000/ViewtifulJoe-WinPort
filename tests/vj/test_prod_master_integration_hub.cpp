#include "runtime/vj_prod_master_integration_hub.hpp"

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_assertions_passed = 0;
int g_assertions_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_assertions_passed;
    } else {
        ++g_assertions_failed;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check((expr), #expr, __LINE__)

std::vector<uint8_t> make_valid_gvfj08_header() {
    std::vector<uint8_t> hdr(0x40u, 0u);
    const char id[6] = {'G', 'V', 'F', 'J', '0', '8'};
    for (size_t i = 0u; i < 6u; ++i) {
        hdr[i] = static_cast<uint8_t>(id[i]);
    }
    hdr[0x1Cu] = 0xC2u;
    hdr[0x1Du] = 0x33u;
    hdr[0x1Eu] = 0x9Fu;
    hdr[0x1Fu] = 0x3Du;
    return hdr;
}

} // namespace

int main() {
    using namespace vj::runtime;

    // Temporary directory for checkpoint save verification (cleaned up at exit)
    const std::filesystem::path temp_save_dir =
        std::filesystem::temp_directory_path() / "vj_prod_hub_test_saves";
    std::error_code ec{};
    std::filesystem::remove_all(temp_save_dir, ec);

    ProdHubConfig cfg{};
    cfg.active_game_id      = "GVFJ08";
    cfg.active_locale       = "zh_CN";
    cfg.surface_width       = 1920u;
    cfg.surface_height      = 1080u;
    cfg.internal_scale      = 2u;
    cfg.widescreen_16_9     = true;
    cfg.skip_stylized_art   = true;
    cfg.connected_port_mask = 0x03u; // Port 0 + Port 1 connected -> popcount == 2
    cfg.save_root_dir       = temp_save_dir;

    VjProdMasterIntegrationHub hub(cfg);

    // 1. Static compliance & pre-boot rejection checks
    constexpr auto compliance = VjProdMasterIntegrationHub::launcher_static_compliance();
    VJ_CHECK(compliance.zero_motion_static_only);
    VJ_CHECK(!compliance.uses_timers);
    VJ_CHECK(!compliance.uses_animations);
    VJ_CHECK(!compliance.uses_alpha_fades);
    VJ_CHECK(!compliance.uses_win32_headers);

    const ProdHubBootReport premature_boot = hub.boot();
    VJ_CHECK(!premature_boot.ok);
    VJ_CHECK(!premature_boot.launcher.can_launch);

    // Invalid ISO header rejected
    std::vector<uint8_t> bad_hdr(0x20u, 0u);
    VJ_CHECK(!hub.validate_launcher_iso_header(bad_hdr));

    // Valid GVFJ08 header + onboarding completion
    VJ_CHECK(hub.validate_launcher_iso_header(make_valid_gvfj08_header()));
    hub.complete_launcher_onboarding();

    const std::string clean_tpl = hub.export_clean_launcher_template_json();
    VJ_CHECK(clean_tpl.find("\"iso_path\":\"\"") != std::string::npos);
    VJ_CHECK(clean_tpl.find("\"dec004_static_only\":true") != std::string::npos);

    // Wire optional external hooks to verify callback invocation
    uint64_t hook_coord_calls = 0ull;
    uint64_t hook_gfx_calls   = 0ull;
    uint64_t hook_audio_calls = 0ull;
    ProdHubAdapterHooks hooks{};
    hooks.on_coordinator_step = [&](uint64_t, uint32_t) -> bool {
        ++hook_coord_calls;
        return true;
    };
    hooks.on_gfx_prepared = [&](uint64_t, const ProdHubGfxStageReport&) {
        ++hook_gfx_calls;
    };
    hooks.on_audio_subframe = [&](uint32_t, float, float) {
        ++hook_audio_calls;
    };
    hub.set_adapter_hooks(std::move(hooks));

    // 2. Full Boot sequence
    const ProdHubBootReport boot_rep = hub.boot();
    VJ_CHECK(boot_rep.ok);
    VJ_CHECK(boot_rep.lifecycle_state == ProdHubLifecycleState::Running);
    VJ_CHECK(boot_rep.coordinator_ok && boot_rep.hle_ok && boot_rep.gfx_ok);
    VJ_CHECK(boot_rep.l10n_ok && boot_rep.audio_ok && boot_rep.mcp_ok);

    // 3. Frame 1: Episode 1 Intro FMV (4:3 locked) + DEC-022 StylizedArtSkip
    ProdHubFrameInput f1{};
    f1.frame_index   = 1ull;
    f1.is_fmv_active = true;
    f1.dialogue_cue  = ProdHubDialogueCue{
        "SFX_HENSHIN_ART",
        {},
        "HENSHIN-A-GO-GO!",
        ProdHubL10nScope::StylizedArtSkip
    };
    const ProdHubFrameReport r1 = hub.step_frame(f1);
    VJ_CHECK(r1.ok);
    VJ_CHECK(r1.hle.polled_port_mask == 0x03u);
    VJ_CHECK(r1.hle.polled_port_count == 2u);
    VJ_CHECK(r1.gfx.fmv_43_locked);
    VJ_CHECK(std::fabs(r1.gfx.target_aspect_ratio - (4.0f / 3.0f)) < 0.001f);
    VJ_CHECK(r1.l10n.cue_processed);
    VJ_CHECK(!r1.l10n.emitted);
    VJ_CHECK(r1.l10n.skipped_stylized_art);
    VJ_CHECK(r1.l10n.quads_emitted == 0u);

    // 4. Frame 2: Episode 1 Street — Slow VFX + Attack + Dialogue Bubble (zh_CN)
    ProdHubFrameInput f2{};
    f2.frame_index               = 2ull;
    f2.pads[0u].l_trigger        = 220u;
    f2.pads[0u].attack_pressed   = true;
    f2.advance_checkpoint        = true; // IntroCinema -> MainStreet
    f2.dialogue_cue              = ProdHubDialogueCue{
        "EP1_SLOW_TUTORIAL",
        {},
        "",
        ProdHubL10nScope::DialogueBubble
    };
    const ProdHubFrameReport r2 = hub.step_frame(f2);
    VJ_CHECK(r2.ok);
    VJ_CHECK((r2.campaign.active_vfx_mask & kProdHubVfxSlow) != 0u);
    VJ_CHECK(r2.campaign.checkpoint == ProdHubEpisode1Checkpoint::MainStreet);
    VJ_CHECK(r2.campaign.vfx_gauge < 100.0f);
    VJ_CHECK(r2.campaign.v_points == 100u);
    VJ_CHECK(r2.gfx.active_lut == ProdHubGfxLutPreset::SlowSepia);
    VJ_CHECK(r2.gfx.afterimage_ghosts == 3u);
    VJ_CHECK(std::fabs(r2.gfx.target_aspect_ratio - (16.0f / 9.0f)) < 0.001f);
    VJ_CHECK(r2.l10n.emitted);
    VJ_CHECK(r2.l10n.quads_emitted >= 3u);
    VJ_CHECK(r2.audio.vfx_pitch_ratio < 0.70f);
    VJ_CHECK(r2.audio.lpf_cutoff_hz <= 3200.0f);

    // 5. Frame 3: Mach Speed VFX + Enemy Defeat + MCP JSON-RPC Status Query
    ProdHubFrameInput f3{};
    f3.frame_index               = 3ull;
    f3.pads[0u].r_trigger        = 240u;
    f3.pads[0u].attack_pressed   = true;
    f3.enemies_defeated_delta    = 2u;
    f3.mcp_jsonrpc_request       = "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"vj_status\"}";
    const ProdHubFrameReport r3 = hub.step_frame(f3);
    VJ_CHECK(r3.ok);
    VJ_CHECK((r3.campaign.active_vfx_mask & kProdHubVfxMach) != 0u);
    VJ_CHECK(r3.gfx.active_lut == ProdHubGfxLutPreset::MachFiery);
    VJ_CHECK(r3.gfx.afterimage_ghosts == 6u);
    VJ_CHECK(r3.audio.vfx_pitch_ratio > 1.20f);
    VJ_CHECK(r3.mcp.rpc_handled);
    VJ_CHECK(r3.mcp.rpc_response_json.find("EP1_STREET") != std::string::npos);

    // 6. Frame 4: Zoom VFX + Checkpoint Advance + Slot A Checkpoint Save
    ProdHubFrameInput f4{};
    f4.frame_index               = 4ull;
    f4.pads[0u].zoom_pressed     = true;
    f4.advance_checkpoint        = true; // MainStreet -> HeliAmbush
    f4.request_checkpoint_save   = true;
    const ProdHubFrameReport r4 = hub.step_frame(f4);
    VJ_CHECK(r4.ok);
    VJ_CHECK((r4.campaign.active_vfx_mask & kProdHubVfxZoom) != 0u);
    VJ_CHECK(r4.gfx.active_lut == ProdHubGfxLutPreset::ZoomDramatic);
    VJ_CHECK(r4.gfx.zoom_speedline_rays == 24u);
    VJ_CHECK(r4.save.save_attempted);
    VJ_CHECK(r4.save.save_succeeded);
    VJ_CHECK(r4.save.save_revision == 1u);
    VJ_CHECK(r4.save.crc32_checksum != 0u);
    VJ_CHECK(hub.verify_last_checkpoint_save());

    // 7. Frame 5: MCP PPC Breakpoint pause & resume
    VJ_CHECK(hub.add_ppc_breakpoint(kProdHubDefaultPatchBase));
    ProdHubFrameInput f5{};
    f5.frame_index = 5ull;
    f5.ppc_exec_pc = kProdHubDefaultPatchBase;
    const ProdHubFrameReport r5 = hub.step_frame(f5);
    VJ_CHECK(r5.ok);
    VJ_CHECK(r5.mcp.paused_on_break);
    VJ_CHECK(r5.lifecycle_state == ProdHubLifecycleState::Paused);

    // Frame while paused is rejected
    ProdHubFrameInput f_blocked{};
    f_blocked.frame_index = 6ull;
    VJ_CHECK(!hub.step_frame(f_blocked).ok);

    // Resume from MCP break, step watchdog trip, verify snapshot & diagnostics JSON
    hub.resume_from_mcp_break();
    VJ_CHECK(hub.step_watchdog_ms(3500ull));

    const ProdHubSnapshot snap = hub.snapshot();
    VJ_CHECK(snap.frames_completed == 5ull);
    VJ_CHECK(snap.watchdog_trips == 1ull);
    VJ_CHECK(snap.dialogues_emitted == 1ull);
    VJ_CHECK(snap.stylized_skipped == 1ull);
    VJ_CHECK(snap.save_revisions == 1u);
    VJ_CHECK(hook_coord_calls == 5ull && hook_gfx_calls == 5ull && hook_audio_calls == 5ull);

    const std::string diag = hub.export_diagnostics_json();
    VJ_CHECK(diag.find("\"frames_completed\":5") != std::string::npos);
    VJ_CHECK(diag.find("\"dec004_static_only\":true") != std::string::npos);

    // Ordered shutdown + cleanup
    VJ_CHECK(hub.shutdown());
    std::filesystem::remove_all(temp_save_dir, ec);

    std::cout << "test_prod_master_integration_hub: "
              << g_assertions_passed << " passed, "
              << g_assertions_failed << " failed.\n";
    return (g_assertions_failed == 0) ? 0 : 1;
}

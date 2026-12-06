// ============================================================================
// Viewtiful Joe WinPort — Wave 3 Full-Coordinator End-to-End Integration Suite
// Self-contained 8-stage synthetic playthrough loop using Wave 1/Wave 2 APIs:
//   1. Mod / DVD FST VFS Override
//   2. PPC Exec Bridge & Block Cache
//   3. Decompiled Stage FSM & VFX Combat Sim
//   4. 16:9 Post-Process Pipeline & VFX Film-Reel Overlay
//   5. L10n Pipeline (DEC-022 StylizedArtSkip + <04> Pagination)
//   6. AX 64-Voice Audio Pipeline (HeadlessNullSink)
//   7. Atomic Save & Virtual CARD Bridge (CRC32 Roundtrip)
//   8. MCP Extended Dispatcher (perf_summary "total_frames_recorded")
// Zero copyrighted assets, zero hardcoded 0x80xxxxxx addresses.
// ============================================================================

#include "decompiled/vj_decomp_stage_fsm.hpp"
#include "decompiled/vj_decomp_vfx_combat_sim.hpp"
#include "gfx/vj_gfx_postprocess_pipeline.hpp"
#include "l10n/vj_l10n_pipeline.hpp"
#include "mcp/vj_mcp_extended_dispatcher.hpp"
#include "runtime/vj_audio_pipeline.hpp"
#include "runtime/vj_dvd_fst_vfs.hpp"
#include "runtime/vj_ppc_exec_bridge.hpp"
#include "runtime/vj_save_and_card_bridge.hpp"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <system_error>
#include <unordered_map>
#include <vector>

namespace {

int g_passed = 0;
int g_failed = 0;

void check_impl(bool condition, const char* expr, int line) {
    if (condition) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check_impl(static_cast<bool>(expr), #expr, __LINE__)

void push_be32(std::vector<uint8_t>& buf, uint32_t word) {
    buf.push_back(static_cast<uint8_t>((word >> 24u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((word >> 16u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((word >> 8u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>(word & 0xFFu));
}

uint32_t read_be32(const std::vector<uint8_t>& buf, size_t off) {
    return (static_cast<uint32_t>(buf[off + 0u]) << 24u) |
           (static_cast<uint32_t>(buf[off + 1u]) << 16u) |
           (static_cast<uint32_t>(buf[off + 2u]) << 8u) |
           static_cast<uint32_t>(buf[off + 3u]);
}

void run_wave3_8stage_e2e() {
    // ------------------------------------------------------------------------
    // Stage 1: Mod / DVD FST VFS In-Memory Override
    // ------------------------------------------------------------------------
    vj::runtime::VjDvdFstVfs vfs{};
    std::vector<uint8_t> code_blob{};
    push_be32(code_blob, 0x60000000u); // nop
    push_be32(code_blob, 0x38600001u); // li r3, 1
    push_be32(code_blob, 0x4E800020u); // blr

    const std::string l10n_dict_json = R"({
        "locale": "zh-CN",
        "entries": {
            "DLG_WAVE3_INTRO": {
                "text": "红侠乔准备开拍！<04>开启慢动作华丽反击！",
                "palette": "HeroRed",
                "scope": "StoryDialogue"
            }
        }
    })";
    const std::vector<uint8_t> l10n_blob(l10n_dict_json.begin(), l10n_dict_json.end());

    VJ_CHECK(vfs.add_memory_override("/code/wave3_block.bin", code_blob, 20));
    VJ_CHECK(vfs.add_memory_override("/l10n/wave3_zh.json", l10n_blob, 20));

    const vj::runtime::DvdReadResult code_rd =
        vfs.sync_read_path("/code/wave3_block.bin", 0u, static_cast<uint32_t>(code_blob.size()));
    VJ_CHECK(code_rd.state == vj::runtime::DvdRequestState::Completed);
    VJ_CHECK(code_rd.from_override);
    VJ_CHECK(code_rd.data == code_blob);

    // ------------------------------------------------------------------------
    // Stage 2: PPC Exec Bridge & Block Cache Lookup
    // ------------------------------------------------------------------------
    vj::runtime::PpcExecBridgeConfig ppc_cfg{};
    ppc_cfg.game_id = "GVFJ08";
    ppc_cfg.auto_write_crash_file = false;
    vj::runtime::VjPpcExecBridge ppc_bridge(ppc_cfg);

    constexpr uint32_t kSyntheticCodeBase = 0x00200000u;
    std::unordered_map<uint32_t, uint32_t> code_mem{};
    for (size_t i = 0u; i + 4u <= code_rd.data.size(); i += 4u) {
        code_mem[kSyntheticCodeBase + static_cast<uint32_t>(i)] = read_be32(code_rd.data, i);
    }
    auto word_reader = [&code_mem](uint32_t va, uint32_t& out_w) -> bool {
        const auto it = code_mem.find(va);
        if (it == code_mem.end()) {
            return false;
        }
        out_w = it->second;
        return true;
    };

    const vj::runtime::PpcBlockLookupResult lk1 = ppc_bridge.lookup_or_decode_block(kSyntheticCodeBase, word_reader);
    VJ_CHECK(lk1.block != nullptr);
    VJ_CHECK(!lk1.halted_to_zero);
    const vj::runtime::PpcBlockLookupResult lk2 = ppc_bridge.lookup_or_decode_block(kSyntheticCodeBase, word_reader);
    VJ_CHECK(lk2.cache_hit);

    ppc_bridge.push_frame_metrics(1ull, 16.4, 2400000ull, 40u, 8500u, 1u, code_rd.data.size(), 1u);
    VJ_CHECK(ppc_bridge.stats().frames_pushed == 1ull);

    // ------------------------------------------------------------------------
    // Stage 3: Decompiled Stage FSM & VFX Combat Sim
    // ------------------------------------------------------------------------
    vj::decompiled::StageFsm stage_fsm{};
    VJ_CHECK(stage_fsm.start_campaign(
        vj::decompiled::StageDifficulty::Sweet,
        vj::decompiled::EpisodeId::Episode1_TheaterAndCity
    ));
    VJ_CHECK(stage_fsm.advance_from_intro());

    vj::decompiled::VfxCombatSim combat{};
    vj::decompiled::CombatFrameInput combat_in{};
    combat_in.pad_held = vj::decompiled::kPadButtonSlow;
    const vj::decompiled::CombatFrameResult combat_res = combat.step_frame(combat_in);
    VJ_CHECK(combat_res.active_mode == vj::decompiled::VfxMode::Slow);
    VJ_CHECK((combat_res.vfx_bitmask & vj::decompiled::kVfxMaskSlow) != 0u);
    VJ_CHECK(combat_res.time_dilation < 1.0f);

    // ------------------------------------------------------------------------
    // Stage 4: 16:9 GFX Post-Process Pipeline & VFX Film-Reel Overlay
    // ------------------------------------------------------------------------
    vj::gfx::GfxPostprocessConfig pp_cfg{};
    pp_cfg.pacing.spin_headroom_ns = 0; // Mandatory for deterministic mock-clock tests
    vj::gfx::VjGfxPostprocessPipeline postprocess(pp_cfg);
    postprocess.set_viewport(1280u, 720u, vj::gfx::VfxAspectMode::Ratio16x9);
    postprocess.set_internal_scale(3u);

    vj::gfx::GfxFramePlanRequest pp_req{};
    pp_req.vfx_bitmask   = vj::gfx::kVfxBitSlow;
    pp_req.frame_counter = 1u;
    pp_req.pace_frame    = false;
    const vj::gfx::GfxFramePlanResult pp_res = postprocess.plan_frame(pp_req);
    VJ_CHECK(pp_res.vfx_overlay_enabled);
    VJ_CHECK(pp_res.cel_outline_enabled);
    VJ_CHECK(postprocess.telemetry().frames_planned == 1ull);

    // ------------------------------------------------------------------------
    // Stage 5: L10n Pipeline (DEC-022 StylizedArtSkip + <04> Pagination)
    // ------------------------------------------------------------------------
    const vj::runtime::DvdReadResult l10n_rd =
        vfs.sync_read_path("/l10n/wave3_zh.json", 0u, static_cast<uint32_t>(l10n_blob.size()));
    VJ_CHECK(l10n_rd.state == vj::runtime::DvdRequestState::Completed);

    vj::l10n::VjL10nPipeline l10n{};
    l10n.set_skip_stylized_art(true);
    VJ_CHECK(l10n.load_dictionary_json_string(std::string(l10n_rd.data.begin(), l10n_rd.data.end())));
    l10n.begin_frame(1ull, ngc::AspectRatioMode::Widescreen_16_9);

    vj::l10n::L10nTransformRequest skip_req{};
    skip_req.raw_text = "PRESS START";
    const vj::l10n::L10nTransformResult skip_res = l10n.process_text_run(skip_req);
    VJ_CHECK(skip_res.skipped_stylized_art);

    vj::l10n::L10nTransformRequest dlg_req{};
    dlg_req.raw_text   = "DLG_WAVE3_INTRO";
    dlg_req.page_index = 0u;
    const vj::l10n::L10nTransformResult dlg_res = l10n.process_text_run(dlg_req);
    VJ_CHECK(!dlg_res.skipped_stylized_art);
    VJ_CHECK(dlg_res.dictionary_hit);
    VJ_CHECK(dlg_res.total_pages >= 2u);

    // ------------------------------------------------------------------------
    // Stage 6: AX 64-Voice Audio Pipeline (HeadlessNullSink)
    // ------------------------------------------------------------------------
    vj::runtime::AudioPipelineConfig audio_cfg{};
    audio_cfg.wasapi.requested_mode          = vj::runtime::AudioSinkMode::HeadlessNullSink;
    audio_cfg.wasapi.allow_headless_fallback = true;
    vj::runtime::VjAudioPipeline audio(audio_cfg);
    std::string audio_err{};
    VJ_CHECK(audio.start(audio_err));
    audio.set_vfx_time_scale(vj::runtime::VfxTimeScaleMode::Slow);
    const vj::runtime::AudioPumpResult pump = audio.pump_one_subframe();
    VJ_CHECK(pump.dsp_frames_mixed > 0u);
    VJ_CHECK(std::fabs(pump.vfx_pitch_scale - 0.5f) < 0.02f);
    audio.stop();

    // ------------------------------------------------------------------------
    // Stage 7: Atomic Save & Virtual CARD Bridge (CRC32 Roundtrip)
    // ------------------------------------------------------------------------
    std::error_code ec{};
    const std::filesystem::path save_tmp =
        std::filesystem::temp_directory_path(ec) / "vj_wave3_e2e_saves_sandbox";
    std::filesystem::remove_all(save_tmp, ec);

    vj::runtime::SaveCardBridgeConfig save_cfg{};
    save_cfg.saves_root = save_tmp;
    save_cfg.game_id    = "GVFJ08";
    {
        vj::runtime::VjSaveAndCardBridge save_bridge(save_cfg);
        const vj::runtime::SaveCardSyncReport m_rep = save_bridge.mount_and_load();
        VJ_CHECK(m_rep.ok);
        const vj::runtime::SaveCardSyncReport c_rep = save_bridge.commit_to_card();
        VJ_CHECK(c_rep.ok);
        const vj::runtime::SaveCardSyncReport v_rep = save_bridge.remount_and_verify();
        VJ_CHECK(v_rep.ok);
        VJ_CHECK(save_bridge.unmount());
    }
    std::filesystem::remove_all(save_tmp, ec);

    // ------------------------------------------------------------------------
    // Stage 8: MCP Extended Dispatcher (perf_summary -> "total_frames_recorded")
    // ------------------------------------------------------------------------
    vj::mcp::McpExtendedContext mcp_ctx{};
    mcp_ctx.perf_telemetry = &ppc_bridge.telemetry();
    vj::mcp::VjMcpExtendedDispatcher mcp_ext(mcp_ctx);
    const vj::mcp::McpToolCallResult perf_res = mcp_ext.call_tool("perf_summary", "{}");
    VJ_CHECK(perf_res.ok);
    VJ_CHECK(perf_res.result_json.find("\"total_frames_recorded\"") != std::string::npos);
}

} // namespace

int main() {
    run_wave3_8stage_e2e();
    std::cout << "test_wave3_full_coordinators_e2e: passed=" << g_passed
              << " failed=" << g_failed << "\n";
    return (g_failed == 0) ? EXIT_SUCCESS : EXIT_FAILURE;
}

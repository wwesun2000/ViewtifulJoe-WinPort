// ============================================================================
// Viewtiful Joe WinPort — Wave 2 Full-Pipeline End-to-End Integration Test
// Verifies: Synthetic FST/VFS Read -> PPC BlockCache & Disasm Trace ->
// GX Shadow & 16:9 VFX Film-Overlay Math -> L10n Overlay Tracking (DEC-022) ->
// AX DSP Voice Mix -> PerfTelemetry & MCP Memory Watch Snapshot/Diff
// Zero ISO files, zero copyrighted assets, zero hardcoded 0x80xxxxxx literals.
// ============================================================================

#include "gfx/vj_vfx_film_overlay.hpp"
#include "l10n/vj_l10n.hpp"
#include "l10n/vj_overlay_tracker.hpp"
#include "mcp/vj_mcp_memory_watch.hpp"
#include "runtime/vj_dolphin_gx_state.hpp"
#include "runtime/vj_dsp_voice_mixer.hpp"
#include "runtime/vj_dvd_fst_vfs.hpp"
#include "runtime/vj_perf_telemetry.hpp"
#include "runtime/vj_ppc_block_cache.hpp"
#include "runtime/vj_ppc_disasm.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

int g_failures = 0;

void check_impl(bool condition, const char* expr, int line) {
    if (!condition) {
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
        ++g_failures;
    }
}

#define VJ_CHECK(expr) check_impl((expr), #expr, __LINE__)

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

void run_full_wave2_e2e_pipeline() {
    // ------------------------------------------------------------------------
    // Stage 1: Synthetic DVD FST/VFS Async Read (Zero ISO Files)
    // ------------------------------------------------------------------------
    vj::runtime::VjDvdFstVfs vfs{};

    std::vector<uint8_t> code_blob;
    push_be32(code_blob, 0x60000000u); // nop
    push_be32(code_blob, 0x38600001u); // li r3, 1
    push_be32(code_blob, 0x38830002u); // addi r4, r3, 2
    push_be32(code_blob, 0x4E800020u); // blr

    const std::string l10n_json = R"({
        "locale": "zh-CN",
        "entries": {
            "DLG_EP1_INTRO": {
                "text": "红莲英雄乔登场！<04>开启慢动作准备反击！",
                "palette": "HeroRed",
                "scope": "StoryDialogue"
            }
        }
    })";
    std::vector<uint8_t> l10n_blob(l10n_json.begin(), l10n_json.end());

    VJ_CHECK(vfs.add_memory_override("/code/stage_script.bin", code_blob, 10));
    VJ_CHECK(vfs.add_memory_override("/l10n/zh_cn_patch.json", l10n_blob, 10));

    vj::runtime::DvdReadResult code_res{};
    bool code_done = false;
    (void)vfs.enqueue_read_path(
        "/code/stage_script.bin",
        0u,
        static_cast<uint32_t>(code_blob.size()),
        1,
        [&](const vj::runtime::DvdReadResult& r) {
            code_res = r;
            code_done = true;
        }
    );
    const uint32_t completed_reads = vfs.tick_cycles(100000ull);
    VJ_CHECK(completed_reads == 1u);
    VJ_CHECK(code_done);
    VJ_CHECK(code_res.state == vj::runtime::DvdRequestState::Completed);
    VJ_CHECK(code_res.data == code_blob);

    // ------------------------------------------------------------------------
    // Stage 2: PPC Block-Cache & Disassembler Context Trace
    // ------------------------------------------------------------------------
    constexpr uint32_t kSyntheticCodeBase = 0x00100000u;
    std::unordered_map<uint32_t, uint32_t> code_mem;
    for (size_t i = 0u; i + 4u <= code_res.data.size(); i += 4u) {
        code_mem[kSyntheticCodeBase + static_cast<uint32_t>(i)] = read_be32(code_res.data, i);
    }

    auto read_code_word = [&code_mem](uint32_t vaddr, uint32_t& out_word) -> bool {
        const auto it = code_mem.find(vaddr);
        if (it == code_mem.end()) {
            return false;
        }
        out_word = it->second;
        return true;
    };

    vj::runtime::VjPpcBlockCache block_cache(64u, 32u);
    const vj::runtime::DecodedBasicBlock* blk1 =
        block_cache.get_or_decode(kSyntheticCodeBase, read_code_word);
    VJ_CHECK(blk1 != nullptr);
    VJ_CHECK(blk1->insns.size() == 4u);

    // Second lookup must hit cache
    const vj::runtime::DecodedBasicBlock* blk2 =
        block_cache.get_or_decode(kSyntheticCodeBase, read_code_word);
    VJ_CHECK(blk2 == blk1);
    VJ_CHECK(block_cache.stats().hits == 1ull);

    for (const vj::runtime::PredecodedInsn& pre : blk1->insns) {
        const vj::runtime::DecodedPpcInsn dis = vj::runtime::decode_ppc_insn(pre.pc, pre.raw_word);
        VJ_CHECK(!dis.full_text.empty());
    }

    vj::runtime::CrashTraceContextOptions trace_opts{};
    trace_opts.pc = kSyntheticCodeBase + 4u;
    trace_opts.lr = kSyntheticCodeBase + 12u;
    const std::string trace_text = vj::runtime::format_crash_trace_context(trace_opts, read_code_word);
    VJ_CHECK(!trace_text.empty());

    // ------------------------------------------------------------------------
    // Stage 3: GX Shadow State & 16:9 VFX Film-Overlay Math
    // ------------------------------------------------------------------------
    vj::runtime::VjGxShadowState gx{};
    gx.write_bp_reg(0x00u, 0x00000401u); // 2 TEV stages
    gx.write_xf_reg(0x1026u, 0u);        // Perspective 3D
    const vj::runtime::TevValidationReport tev_rep = gx.validate_tev_pipeline();
    VJ_CHECK(tev_rep.valid);
    VJ_CHECK(gx.compute_pipeline_hash() != 0ull);

    vj::gfx::VfxOverlayInput vfx_in{};
    vfx_in.vfx_bitmask = vj::gfx::kVfxBitSlow | vj::gfx::kVfxBitZoom;
    vfx_in.viewport.width = 1280u;
    vfx_in.viewport.height = 720u;
    vfx_in.viewport.mode = vj::gfx::VfxAspectMode::Ratio16x9;
    vfx_in.frame_counter = 60u;

    const vj::gfx::VfxOverlayPlan vfx_plan = vj::gfx::VjVfxFilmOverlayComposer::compose(vfx_in);
    VJ_CHECK(vfx_plan.active_vfx_bits == vfx_in.vfx_bitmask);
    VJ_CHECK(!vfx_plan.quads.empty());
    VJ_CHECK(vfx_plan.covers_full_ndc_width);
    VJ_CHECK(vfx_plan.min_covered_ndc_x <= -0.99f);
    VJ_CHECK(vfx_plan.max_covered_ndc_x >= 0.99f);

    const std::array<float, 4> px = vj::gfx::VjVfxFilmOverlayComposer::evaluate_pixel_rgba(
        vfx_plan,
        0.5f,
        0.5f,
        {0.8f, 0.2f, 0.2f}
    );
    VJ_CHECK(px[3] >= 0.0f && px[3] <= 1.0f);

    // ------------------------------------------------------------------------
    // Stage 4: L10n Dictionary + OverlayTextTracker (DEC-022 Stylized Art Skip)
    // ------------------------------------------------------------------------
    const vj::runtime::DvdReadResult l10n_res =
        vfs.sync_read_path("/l10n/zh_cn_patch.json", 0u, static_cast<uint32_t>(l10n_blob.size()));
    VJ_CHECK(l10n_res.state == vj::runtime::DvdRequestState::Completed);

    vj::l10n::DictionaryStore dict{};
    const std::string loaded_json(l10n_res.data.begin(), l10n_res.data.end());
    VJ_CHECK(dict.load_from_json_string(loaded_json));

    vj::l10n::OverlayTextTracker tracker{};
    tracker.set_dictionary(&dict);
    tracker.set_skip_stylized_art(true);
    tracker.begin_frame(60ull, ngc::AspectRatioMode::Widescreen_16_9);

    tracker.observe_font_draw("DLG_EP1_INTRO", 48.0f, 340.0f, 0u);
    tracker.observe_font_draw("VIEWTIFUL JOE", 120.0f, 40.0f, 0u); // DEC-022 StylizedArtSkip

    VJ_CHECK(tracker.batches().size() == 1u);
    VJ_CHECK(tracker.skipped_stylized_art_count() >= 1ull);

    // ------------------------------------------------------------------------
    // Stage 5: AX DSP 64-Voice Audio Mix with VFX Slow (0.5x Pitch)
    // ------------------------------------------------------------------------
    vj::runtime::VjDspVoiceMixer mixer(32000u);
    mixer.set_vfx_time_scale(vj::runtime::VfxTimeScaleMode::Slow);

    vj::runtime::DspVoiceDesc voice{};
    voice.pcm_mono.resize(640u, 0.0f);
    for (size_t i = 0u; i < voice.pcm_mono.size(); ++i) {
        voice.pcm_mono[i] = 0.5f * static_cast<float>(std::sin(0.08 * static_cast<double>(i)));
    }
    voice.looped = true;
    voice.loop_end = 640u;
    const uint64_t vh = mixer.trigger_voice(voice);
    VJ_CHECK(vh != 0ull);

    std::vector<vj::runtime::DspMixerFrame> audio_buf(160u);
    mixer.mix_frames(audio_buf);
    const vj::runtime::DspVoiceSnapshot vs = mixer.voice_snapshot(vh);
    VJ_CHECK(std::fabs(vs.effective_pitch - 0.5f) < 0.02f);

    // ------------------------------------------------------------------------
    // Stage 6: PerfTelemetry + MCP Memory Watch Snapshot & Delta Diff
    // ------------------------------------------------------------------------
    vj::runtime::VjPerfTelemetry perf{};
    vj::runtime::PerfFrameSample sample{};
    sample.frame_index = 60ull;
    sample.frame_duration_ms = 16.2;
    sample.ppc_insns = 4200000ull;
    sample.gx_draw_calls = 36u;
    sample.gx_triangles = 9800u;
    sample.dvd_reads = completed_reads;
    sample.dvd_bytes_read = code_res.data.size();
    sample.active_ax_voices = 1u;
    perf.record_frame(sample);

    const vj::runtime::PerfTelemetrySummary perf_sum = perf.summarize();
    VJ_CHECK(perf_sum.total_frames_recorded == 1ull);
    VJ_CHECK(perf_sum.avg_frame_ms > 15.0 && perf_sum.avg_frame_ms < 17.0);
    const std::string perf_json = vj::runtime::VjPerfTelemetry::format_summary_json(perf_sum);
    VJ_CHECK(!perf_json.empty() && perf_json.front() == '{');

    vj::mcp::VjMcpMemoryWatch mem_watch{};
    const uint32_t vfx_state_vaddr = vj::mcp::mem_anchors::kMem1CachedBase | 0x00100AB8u;
    std::vector<uint8_t> sim_mem1 = {0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x01u};

    auto mem1_reader = [&](uint32_t vaddr, uint32_t len, std::vector<uint8_t>& out, std::string& err) -> bool {
        if (vaddr != vfx_state_vaddr || len > sim_mem1.size()) {
            err = "OOB";
            return false;
        }
        out.assign(sim_mem1.begin(), sim_mem1.begin() + static_cast<std::ptrdiff_t>(len));
        return true;
    };

    std::string wp_err;
    const uint32_t wp_id = mem_watch.add_watchpoint(
        vfx_state_vaddr,
        4u,
        vj::mcp::WatchAccessKind::Write,
        "e2e_vfx_bitmask",
        wp_err
    );
    VJ_CHECK(wp_id != 0u);

    std::string snap_err;
    VJ_CHECK(mem_watch.capture_snapshot("e2e_before", vfx_state_vaddr, 8u, 59u, mem1_reader, snap_err));

    // Mutate simulated VFX bitmask and notify watchpoint
    sim_mem1[2] = 0x80u;
    const uint32_t hits = mem_watch.notify_memory_access(
        vfx_state_vaddr,
        4u,
        vj::mcp::WatchAccessKind::Write,
        0x00000000u,
        0x00008000u,
        kSyntheticCodeBase + 4u,
        60u
    );
    VJ_CHECK(hits == 1u);
    VJ_CHECK(mem_watch.capture_snapshot("e2e_after", vfx_state_vaddr, 8u, 60u, mem1_reader, snap_err));

    vj::mcp::RangeDiffResult diff{};
    VJ_CHECK(mem_watch.diff_snapshots("e2e_before", "e2e_after", diff, snap_err));
    VJ_CHECK(diff.changed_byte_count == 1u);
    const std::string diff_json = vj::mcp::VjMcpMemoryWatch::format_diff_json(diff);
    VJ_CHECK(!diff_json.empty());
}

} // namespace

int main() {
    run_full_wave2_e2e_pipeline();

    if (g_failures != 0) {
        std::cerr << "test_wave2_full_pipeline_e2e FAILED with " << g_failures << " failure(s).\n";
        return EXIT_FAILURE;
    }

    std::cout << "test_wave2_full_pipeline_e2e PASSED (all 6 pipeline stages verified).\n";
    return EXIT_SUCCESS;
}

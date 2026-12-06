#include "runtime/vj_ax_aux_reverb_dsp.hpp"
#include "runtime/vj_ax_voice_envelope_lpf.hpp"
#include "runtime/vj_gx_cp_vertex_loader.hpp"
#include "runtime/vj_gx_display_list_decoder.hpp"
#include "runtime/vj_mcp_breakpoint_engine.hpp"
#include "runtime/vj_mcp_frame_profiler_trace.hpp"
#include "runtime/vj_ppc_alu_branch_interp.hpp"
#include "runtime/vj_ppc_fp_fpu_ieee.hpp"
#include "runtime/vj_savestate_delta_compress.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check_true(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check_true(static_cast<bool>(expr), #expr, __LINE__)

void push_be_f32(std::vector<uint8_t>& dst, float v) {
    uint32_t bits = 0u;
    std::memcpy(&bits, &v, sizeof(bits));
    dst.push_back(static_cast<uint8_t>((bits >> 24) & 0xFFu));
    dst.push_back(static_cast<uint8_t>((bits >> 16) & 0xFFu));
    dst.push_back(static_cast<uint8_t>((bits >> 8)  & 0xFFu));
    dst.push_back(static_cast<uint8_t>(bits & 0xFFu));
}

void push_be_u16(std::vector<uint8_t>& dst, uint16_t v) {
    dst.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    dst.push_back(static_cast<uint8_t>(v & 0xFFu));
}

} // namespace

int main() {
    using namespace vj::runtime;
    using namespace vj::mcp;

    // ------------------------------------------------------------------------
    // 1. VjMcpFrameProfilerTrace + VjMcpBreakpointEngine setup
    // ------------------------------------------------------------------------
    VjMcpFrameProfilerTrace profiler(64u);
    std::string err;
    VJ_CHECK(profiler.capacity() == 64u);
    VJ_CHECK(profiler.begin_span(ProfilerSpanCategory::PPC, "frame_0_ppc", 1000ull, 0u, err));
    VJ_CHECK(err.empty());

    VjMcpBreakpointEngine bp_engine;
    const uint32_t base_pc = kGcRamBase + 0x00001000u;
    const uint32_t bp_id = bp_engine.add_exec_breakpoint(base_pc, "ppc_alu_entry", err, 1ull, false);
    VJ_CHECK(bp_id != 0u);
    VJ_CHECK(err.empty());

    const uint32_t watch_addr = kGcRamBase + 0x00002000u;
    const uint32_t wp_id = bp_engine.add_data_watchpoint(
        watch_addr, 4u, McpBpWatchAccess::Write, 0x0000FFFFu, "hp_watch", err, true, 1ull, std::nullopt, false);
    VJ_CHECK(wp_id != 0u);
    VJ_CHECK(err.empty());

    const auto bp_hit = bp_engine.evaluate_exec(base_pc, 1u);
    VJ_CHECK(bp_hit.has_value());
    VJ_CHECK(bp_hit->reason == McpBpBreakReason::ExecBreakpoint);
    VJ_CHECK(bp_hit->entry_id == bp_id);

    const auto wp_hits = bp_engine.evaluate_memory_access(
        watch_addr, 4u, McpBpWatchAccess::Write, 0x00010010u, 0x00010020u, base_pc, 1u);
    VJ_CHECK(wp_hits.size() == 1u);
    VJ_CHECK(wp_hits[0].reason == McpBpBreakReason::DataWatchpoint);

    VJ_CHECK(bp_engine.arm_single_step(2u, err));
    VJ_CHECK(bp_engine.is_single_step_armed());
    VJ_CHECK(bp_engine.single_step_remaining() == 2u);
    const auto step1_hit = bp_engine.evaluate_exec(base_pc + 4u, 1u);
    VJ_CHECK(!step1_hit.has_value());
    VJ_CHECK(bp_engine.single_step_remaining() == 1u);
    const auto step_hit = bp_engine.evaluate_exec(base_pc + 8u, 1u);
    VJ_CHECK(step_hit.has_value());
    VJ_CHECK(step_hit->reason == McpBpBreakReason::SingleStep);
    VJ_CHECK(bp_engine.serialize_state_json().find("ppc_alu_entry") != std::string::npos);

    // ------------------------------------------------------------------------
    // 2. VjPpcAluBranchInterp
    // ------------------------------------------------------------------------
    VjPpcAluBranchInterp alu;
    alu.reset_predictor();
    PPCContext ctx{};
    ctx.reset(base_pc);

    VJ_CHECK(VjPpcAluBranchInterp::make_ppc_mask(0u, 31u) == 0xFFFFFFFFu);
    VJ_CHECK(VjPpcAluBranchInterp::make_ppc_mask(24u, 31u) == 0x000000FFu);
    VJ_CHECK(VjPpcAluBranchInterp::predict_static_branch(0x0Cu, -16, false));

    VjPpcAluBranchInterp::set_xer_ov(ctx, true);
    VJ_CHECK(VjPpcAluBranchInterp::get_xer_ov(ctx));
    VJ_CHECK((ctx.xer & kPpcXerSoBit) != 0u);
    VjPpcAluBranchInterp::set_xer_ov(ctx, false);
    VJ_CHECK(!VjPpcAluBranchInterp::get_xer_ov(ctx));
    VJ_CHECK((ctx.xer & kPpcXerSoBit) != 0u); // SO stays latched

    // Execute addi r3, r0, 42 (opcode 14: 0x3860002A) and unconditional relative branch b +8 (0x48000008)
    const auto res_addi = alu.execute(ctx, 0x3860002Au);
    VJ_CHECK(res_addi.status == AluBranchExecStatus::Executed);
    VJ_CHECK(ctx.r[3] == 42u);

    const auto res_b = alu.execute(ctx, 0x48000008u);
    VJ_CHECK(res_b.status == AluBranchExecStatus::Executed);
    VJ_CHECK(res_b.branch.is_branch);
    VJ_CHECK(res_b.branch.actual_taken);
    VJ_CHECK(alu.stats().total_executed >= 2ull);

    // ------------------------------------------------------------------------
    // 3. VjPpcFpFpuIeee
    // ------------------------------------------------------------------------
    VjPpcFpFpuIeee fpu;
    VjPpcFpFpuIeee::clear_fpscr_exceptions(ctx);
    VjPpcFpFpuIeee::set_rounding_mode(ctx, FpuIeeeRoundingMode::Nearest);
    VJ_CHECK(VjPpcFpFpuIeee::get_rounding_mode(ctx) == FpuIeeeRoundingMode::Nearest);

    const auto r_add = fpu.fadd(ctx, 1.5, 2.25, false, false);
    VJ_CHECK(std::fabs(r_add.value - 3.75) < 1e-9);
    VJ_CHECK(r_add.fprf == FpuIeeeFprfClass::PosNormal);

    const auto r_fma = fpu.fmadd(ctx, 3.0, 4.0, 5.0, false, false);
    VJ_CHECK(std::fabs(r_fma.value - 17.0) < 1e-9);

    const auto r_fres = fpu.fres(ctx, 4.0, false);
    VJ_CHECK(std::fabs(r_fres.value - 0.25) < 0.02);

    const auto r_rsqrt = fpu.frsqrte(ctx, 4.0, false);
    VJ_CHECK(std::fabs(r_rsqrt.value - 0.5) < 0.02);

    const auto r_int = fpu.fctiwz(ctx, -7.9, false);
    VJ_CHECK(r_int.int_value == -7);
    VJ_CHECK(!r_int.invalid_conversion);
    VJ_CHECK(VjPpcFpFpuIeee::is_qnan_bits(VjPpcFpFpuIeee::kCanonicalQNaNBits));

    VJ_CHECK(profiler.end_span(1450ull, err));

    // ------------------------------------------------------------------------
    // 4. VjGxDisplayListDecoder + VjGxCpVertexLoader
    // ------------------------------------------------------------------------
    VJ_CHECK(profiler.begin_span(ProfilerSpanCategory::GX, "frame_0_gx", 1500ull, 0u, err));

    VjGxDisplayListDecoder dl_dec(4u);
    dl_dec.reset_state();
    dl_dec.reserve_buffers(16u, 4u);

    GxDlVcdState vcd{};
    vcd.pos  = GxDlAttrMode::Direct;
    vcd.nrm  = GxDlAttrMode::None;
    vcd.clr0 = GxDlAttrMode::None;
    vcd.tex0 = GxDlAttrMode::None;
    dl_dec.set_vcd(vcd);

    GxDlVatEntry vat0{};
    vat0.pos = GxDlAttrFormat{3u, GxDlCompType::F32, 0u};
    VJ_CHECK(dl_dec.set_vat(0u, vat0));
    VJ_CHECK(VjGxDisplayListDecoder::comp_byte_size(GxDlCompType::F32) == 4u);
    VJ_CHECK(VjGxDisplayListDecoder::attr_byte_size(GxDlAttrMode::Direct, vat0.pos) == 12u);

    std::vector<uint8_t> fifo;
    fifo.push_back(0x90u); // GX_TRIANGLES | VAT 0
    push_be_u16(fifo, 3u);
    push_be_f32(fifo, 0.0f); push_be_f32(fifo, 1.0f); push_be_f32(fifo, 0.0f);
    push_be_f32(fifo, -1.0f); push_be_f32(fifo, -1.0f); push_be_f32(fifo, 0.0f);
    push_be_f32(fifo, 1.0f); push_be_f32(fifo, -1.0f); push_be_f32(fifo, 0.0f);

    const auto dl_res = dl_dec.decode(fifo, [](uint32_t, uint8_t*, size_t) { return false; });
    VJ_CHECK(dl_res.status == GxDlDecodeStatus::Ok);
    VJ_CHECK(dl_dec.batches().size() == 1u);
    VJ_CHECK(dl_dec.vertices().size() == 3u);
    VJ_CHECK(std::fabs(dl_dec.vertices()[0].py - 1.0f) < 1e-5f);

    GxCpVtxLayout cp_layout{};
    cp_layout.pos    = GxCpVtxAttrDesc{true, 3u, GxCpVtxCompType::F32, 0u};
    cp_layout.nrm    = GxCpVtxAttrDesc{false, 3u, GxCpVtxCompType::S8, 6u};
    cp_layout.color0 = GxCpVtxColorFmt::Rgba8888;
    cp_layout.uv0    = GxCpVtxAttrDesc{false, 2u, GxCpVtxCompType::U16, 8u};
    VJ_CHECK(VjGxCpVertexLoader::compute_vertex_stride(cp_layout) == 16u);

    std::vector<uint8_t> cp_stream;
    push_be_f32(cp_stream, 2.0f); push_be_f32(cp_stream, 3.0f); push_be_f32(cp_stream, 4.0f);
    cp_stream.push_back(0xFFu); cp_stream.push_back(0x80u); cp_stream.push_back(0x00u); cp_stream.push_back(0xFFu);

    std::vector<vj::GXVertex> cp_out;
    const auto cp_res = VjGxCpVertexLoader::decode_stream(cp_stream, cp_layout, 1u, cp_out);
    VJ_CHECK(cp_res.ok);
    VJ_CHECK(cp_res.vertices_decoded == 1u);
    VJ_CHECK(cp_out.size() == 1u);
    VJ_CHECK(std::fabs(cp_out[0].pos[0] - 2.0f) < 1e-5f);
    VJ_CHECK(cp_out[0].color0[0] > 0.99f);

    VJ_CHECK(profiler.end_span(2100ull, err));

    // ------------------------------------------------------------------------
    // 5. VjAxVoiceEnvelopeLpf + VjAxAuxReverbDsp
    // ------------------------------------------------------------------------
    VJ_CHECK(profiler.begin_span(ProfilerSpanCategory::Audio, "frame_0_ax", 2200ull, 0u, err));

    VjAxVoiceEnvelopeLpf env_lpf(2u, 32000u);
    VJ_CHECK(VjAxVoiceEnvelopeLpf::compute_lpf_alpha(4000.0f, 32000u) > 0.0f);

    std::vector<float> sine_pcm(256u, 0.5f);
    AxEnvVoiceConfig low_cfg{};
    low_cfg.priority = 5u;
    low_cfg.lpf_enabled = true;
    low_cfg.lpf_cutoff_hz = 2000.0f;
    low_cfg.loop = true;

    AxEnvVoiceConfig high_cfg = low_cfg;
    high_cfg.priority = 30u;

    bool stole = false;
    const uint64_t h1 = env_lpf.acquire_voice(low_cfg, sine_pcm, &stole);
    const uint64_t h2 = env_lpf.acquire_voice(low_cfg, sine_pcm, &stole);
    const uint64_t h3 = env_lpf.acquire_voice(high_cfg, sine_pcm, &stole);
    VJ_CHECK(h1 != 0u && h2 != 0u && h3 != 0u);
    VJ_CHECK(stole);
    VJ_CHECK(env_lpf.stats().voices_stolen >= 1ull);

    std::vector<float> mono_l(160u, 0.0f);
    env_lpf.render_mix(mono_l);
    std::vector<float> mono_r = mono_l;
    VJ_CHECK(env_lpf.trigger_release(h3));

    VjAxAuxReverbDsp aux_dsp(32000u);
    AxAuxReverbParams rev_params{};
    rev_params.mode = AxAuxEffectMode::ReverbStd;
    rev_params.wet_mix = 0.5f;
    aux_dsp.configure_bus(AxAuxBusId::AuxA, rev_params);

    bool cb_invoked = false;
    aux_dsp.register_aux_callback(AxAuxBusId::AuxA, [&](std::span<float>, std::span<float>) {
        cb_invoked = true;
    });
    aux_dsp.process_bus(AxAuxBusId::AuxA, mono_l, mono_r);
    VJ_CHECK(cb_invoked);
    VJ_CHECK(aux_dsp.bus_stats(AxAuxBusId::AuxA).frames_processed == 160ull);
    VJ_CHECK(std::fabs(VjAxAuxReverbDsp::soft_clip(5.0f)) <= 1.0f);

    VJ_CHECK(profiler.end_span(2600ull, err));

    // ------------------------------------------------------------------------
    // 6. VjSavestateDeltaCompress
    // ------------------------------------------------------------------------
    constexpr size_t kRegionBytes = 16384u;
    VjSavestateDeltaCompress delta(kRegionBytes);
    std::vector<uint8_t> mem_buf(kRegionBytes, uint8_t{0x11u});
    const std::vector<uint8_t> frame0_truth = mem_buf;

    VJ_CHECK(delta.capture_keyframe(0ull, mem_buf));
    mem_buf[128u]  = 0xAAu;
    mem_buf[5000u] = 0x55u;
    delta.clear_dirty_flags();
    delta.mark_dirty_range(128u, 1u);
    delta.mark_dirty_range(5000u, 1u);
    VJ_CHECK(delta.capture_delta(1ull, mem_buf, false));
    VJ_CHECK(delta.current_frame() == 1ull);

    VJ_CHECK(delta.rewind_to_frame(0ull, mem_buf));
    VJ_CHECK(mem_buf == frame0_truth);
    VJ_CHECK(delta.stats().region_bytes == kRegionBytes);

    // ------------------------------------------------------------------------
    // 7. Final Chrome trace_event JSON export verification
    // ------------------------------------------------------------------------
    VJ_CHECK(profiler.record_complete_span(ProfilerSpanCategory::Present, "swapchain_present", 2700ull, 200ull, 0u, 0u, err));
    const auto p_stats = profiler.stats();
    VJ_CHECK(p_stats.total_recorded_spans == 4ull);
    const std::string trace_json = profiler.export_chrome_trace_json();
    VJ_CHECK(trace_json.find("traceEvents") != std::string::npos);
    VJ_CHECK(trace_json.find("frame_0_ppc") != std::string::npos);
    VJ_CHECK(trace_json.find("swapchain_present") != std::string::npos);

    std::cout << "work85 test_wave5_heavy_sdk_lift_e2e: "
              << g_assertions << " assertions, " << g_failures << " failures\n";
    return (g_failures == 0 && g_assertions >= 45) ? 0 : 1;
}

// ============================================================================
// Viewtiful Joe WinPort — Headless Unit Tests for VjPpcExecBridge
// ============================================================================

#include "runtime/vj_ppc_exec_bridge.hpp"

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <system_error>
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

using vj::runtime::CrashTraceContextOptions;
using vj::runtime::GuestPpcCrashState;
using vj::runtime::PerfFrameSample;
using vj::runtime::PerfTelemetrySummary;
using vj::runtime::PpcBlockLookupResult;
using vj::runtime::PpcDisasmSnapshot;
using vj::runtime::PpcExecBridgeConfig;
using vj::runtime::PpcExecBridgeStats;
using vj::runtime::PpcHaltSynthesisResult;
using vj::runtime::VjPpcExecBridge;

// Synthetic PowerPC instruction memory at non-0x80xxxxxx aligned addresses
std::unordered_map<uint32_t, uint32_t> make_sample_code_memory() {
    std::unordered_map<uint32_t, uint32_t> mem;
    // Block A at 0x00100000: nop; li r3, 1; blr
    mem[0x00100000u] = 0x60000000u; // nop
    mem[0x00100004u] = 0x38600001u; // li r3, 1
    mem[0x00100008u] = 0x4E800020u; // blr

    // Block B at 0x00100020: addi r4, r3, 4; blr
    mem[0x00100020u] = 0x38830004u; // addi r4, r3, 4
    mem[0x00100024u] = 0x4E800020u; // blr
    return mem;
}

void test_block_cache_lookup_and_invalidation() {
    PpcExecBridgeConfig cfg{};
    cfg.block_cache_capacity = 32u;
    cfg.max_block_insns = 16u;
    VjPpcExecBridge bridge(cfg);

    auto mem = make_sample_code_memory();
    auto read_word = [&mem](uint32_t vaddr, uint32_t& out_word) -> bool {
        const auto it = mem.find(vaddr);
        if (it == mem.end()) {
            return false;
        }
        out_word = it->second;
        return true;
    };

    // First lookup: cache miss -> decodes 3-insn block
    const PpcBlockLookupResult first = bridge.lookup_or_decode_block(0x00100000u, read_word);
    VJ_CHECK(first.block != nullptr);
    VJ_CHECK(!first.cache_hit);
    VJ_CHECK(!first.halted_to_zero);
    VJ_CHECK(first.requested_pc == 0x00100000u);
    VJ_CHECK(first.insn_count == 3u);

    // Second lookup: cache hit
    const PpcBlockLookupResult second = bridge.lookup_or_decode_block(0x00100000u, read_word);
    VJ_CHECK(second.block != nullptr);
    VJ_CHECK(second.cache_hit);
    VJ_CHECK(second.insn_count == 3u);
    VJ_CHECK(bridge.find_cached_block(0x00100000u) != nullptr);

    // Range invalidation evicts Block A
    const size_t evicted = bridge.invalidate_code_range(0x00100004u, 4u);
    VJ_CHECK(evicted >= 1u);
    VJ_CHECK(bridge.find_cached_block(0x00100000u) == nullptr);

    // Lookup after invalidation is a miss again
    const PpcBlockLookupResult third = bridge.lookup_or_decode_block(0x00100000u, read_word);
    VJ_CHECK(third.block != nullptr);
    VJ_CHECK(!third.cache_hit);

    // Unreadable address returns nullptr without halting to zero
    const PpcBlockLookupResult missing = bridge.lookup_or_decode_block(0x00200000u, read_word);
    VJ_CHECK(missing.block == nullptr);
    VJ_CHECK(!missing.halted_to_zero);
}

void test_zero_pc_lookup_flags_halt() {
    VjPpcExecBridge bridge{};
    bool read_called = false;
    auto read_word = [&read_called](uint32_t, uint32_t&) -> bool {
        read_called = true;
        return false;
    };

    const PpcBlockLookupResult zero_res = bridge.lookup_or_decode_block(0u, read_word);
    VJ_CHECK(zero_res.block == nullptr);
    VJ_CHECK(zero_res.halted_to_zero);
    VJ_CHECK(!read_called);

    const PpcExecBridgeStats st = bridge.stats();
    VJ_CHECK(st.lookup_requests == 1ull);
    VJ_CHECK(st.zero_pc_halts == 1ull);

    const std::vector<uint32_t> recent = bridge.crash_handler().snapshot_recent_pcs();
    VJ_CHECK(!recent.empty());
    VJ_CHECK(recent.back() == 0u);
}

void test_disasm_snapshot_and_block_disasm() {
    VjPpcExecBridge bridge{};
    auto mem = make_sample_code_memory();
    auto read_be32 = [&mem](uint32_t vaddr, uint32_t& out_word) -> bool {
        const auto it = mem.find(vaddr);
        if (it == mem.end()) {
            return false;
        }
        out_word = it->second;
        return true;
    };

    CrashTraceContextOptions opts{};
    opts.pc = 0x00100004u;
    opts.lr = 0x00100024u;
    opts.words_before = 1u;
    opts.words_after = 1u;

    const PpcDisasmSnapshot snap = bridge.capture_disasm_snapshot(opts, read_be32);
    VJ_CHECK(snap.pc == 0x00100004u);
    VJ_CHECK(snap.lr == 0x00100024u);
    VJ_CHECK(snap.insns.size() == 3u);
    VJ_CHECK(!snap.formatted_trace.empty());

    const PpcDisasmSnapshot blk_snap = bridge.capture_block_disasm(0x00100020u, read_be32);
    VJ_CHECK(blk_snap.pc == 0x00100020u);
    VJ_CHECK(blk_snap.insns.size() == 2u);
    VJ_CHECK(!blk_snap.formatted_trace.empty());
}

void test_perf_telemetry_push_and_summary() {
    VjPpcExecBridge bridge{};

    PerfFrameSample s1{};
    s1.frame_index = 1ull;
    s1.frame_duration_ms = 16.0;
    s1.ppc_insns = 4000000ull;
    s1.gx_draw_calls = 42u;
    s1.gx_triangles = 12000u;
    s1.dvd_reads = 2u;
    s1.dvd_bytes_read = 65536ull;
    s1.active_ax_voices = 8u;
    bridge.push_frame_sample(s1);

    bridge.push_frame_metrics(2ull, 17.5, 4500000ull, 55u, 15000u, 1u, 32768ull, 12u);
    bridge.push_frame_metrics(3ull, 15.5, 4200000ull, 48u, 13000u, 0u, 0ull, 10u);

    const PerfTelemetrySummary summary = bridge.summarize_telemetry();
    VJ_CHECK(summary.total_frames_recorded == 3ull);
    VJ_CHECK(summary.window_sample_count == 3u);
    VJ_CHECK(summary.max_gx_draw_calls == 55u);
    VJ_CHECK(summary.max_ax_voices == 12u);
    VJ_CHECK(summary.avg_frame_ms > 15.0 && summary.avg_frame_ms < 18.0);

    const std::string json = bridge.format_telemetry_json();
    VJ_CHECK(!json.empty());
    VJ_CHECK(json.front() == '{');

    const PpcExecBridgeStats st = bridge.stats();
    VJ_CHECK(st.frames_pushed == 3ull);
}

void test_halted_to_zero_crash_dump_synthesis_and_file_write() {
    PpcExecBridgeConfig cfg{};
    cfg.gpu_backend = "D3D11";
    cfg.aspect_mode = "16:9";
    cfg.game_id = "GVFJ08";
    cfg.game_revision = 0u;
    cfg.build_tag = "vj-wave2-test";
    cfg.auto_write_crash_file = false;
    VjPpcExecBridge bridge(cfg);

    auto mem = make_sample_code_memory();
    auto read_be32 = [&mem](uint32_t vaddr, uint32_t& out_word) -> bool {
        const auto it = mem.find(vaddr);
        if (it == mem.end()) {
            return false;
        }
        out_word = it->second;
        return true;
    };

    // Simulate execution history prior to Jump-to-Zero
    (void)bridge.lookup_or_decode_block(0x00100000u, read_be32);
    (void)bridge.lookup_or_decode_block(0x00100020u, read_be32);

    GuestPpcCrashState crash_state{};
    crash_state.pc = 0u;
    crash_state.lr = 0x00100008u;
    crash_state.ctr = 0u;
    crash_state.sp = 0x001FFF00u;
    crash_state.frame_count = 120u;
    crash_state.insn_count = 987654ull;

    const std::filesystem::path tmp_report =
        std::filesystem::temp_directory_path() / "vj_ppc_exec_bridge_test_crash.txt";
    std::error_code pre_ec;
    std::filesystem::remove(tmp_report, pre_ec);

    const std::vector<uint32_t> callstack = {0x00100008u, 0x00100024u};
    const PpcHaltSynthesisResult res = bridge.handle_halted_to_zero(
        crash_state,
        read_be32,
        "Synthetic jump-to-zero from C:\\Users\\dev\\private\\disc_image.iso", // ngc-audit: allow-drive-path
        callstack,
        tmp_report.string()
    );

    VJ_CHECK(res.synthesized);
    VJ_CHECK(res.halted_to_zero);
    VJ_CHECK(res.crash_context.native_exception_code == VjPpcExecBridge::kGuestHaltedToZeroFaultCode);
    VJ_CHECK(res.crash_context.ppc.pc == 0u);
    VJ_CHECK(res.crash_context.ppc.lr == 0x00100008u);
    VJ_CHECK(!res.disasm_trace.empty());
    VJ_CHECK(!res.sanitized_report.empty());
    VJ_CHECK(res.wrote_file);
    VJ_CHECK(res.file_error.empty());
    VJ_CHECK(res.output_file_path == tmp_report.string());

    // Read file back inside an inner scope and close before removing (Windows-safe)
    std::string disk_text;
    {
        std::ifstream in(tmp_report, std::ios::binary);
        VJ_CHECK(in.is_open());
        disk_text.assign(
            std::istreambuf_iterator<char>(in),
            std::istreambuf_iterator<char>()
        );
        in.close();
    }
    VJ_CHECK(!disk_text.empty());

    std::error_code rm_ec;
    std::filesystem::remove(tmp_report, rm_ec);
    VJ_CHECK(!rm_ec);

    const PpcExecBridgeStats st = bridge.stats();
    VJ_CHECK(st.crash_dumps_synthesized == 1ull);
    VJ_CHECK(st.zero_pc_halts == 1ull);
}

void test_reset_clears_all_subsystems() {
    VjPpcExecBridge bridge{};
    auto mem = make_sample_code_memory();
    auto read_word = [&mem](uint32_t vaddr, uint32_t& out_word) -> bool {
        const auto it = mem.find(vaddr);
        if (it == mem.end()) {
            return false;
        }
        out_word = it->second;
        return true;
    };

    (void)bridge.lookup_or_decode_block(0x00100000u, read_word);
    bridge.push_frame_metrics(1ull, 16.6, 1000000ull);
    bridge.reset();

    const PpcExecBridgeStats st = bridge.stats();
    VJ_CHECK(st.lookup_requests == 0ull);
    VJ_CHECK(st.zero_pc_halts == 0ull);
    VJ_CHECK(st.crash_dumps_synthesized == 0ull);
    VJ_CHECK(st.frames_pushed == 0ull);
    VJ_CHECK(st.block_cache.cached_blocks == 0u);
    VJ_CHECK(st.telemetry.total_frames_recorded == 0ull);
    VJ_CHECK(bridge.crash_handler().snapshot_recent_pcs().empty());
}

} // namespace

int main() {
    test_block_cache_lookup_and_invalidation();
    test_zero_pc_lookup_flags_halt();
    test_disasm_snapshot_and_block_disasm();
    test_perf_telemetry_push_and_summary();
    test_halted_to_zero_crash_dump_synthesis_and_file_write();
    test_reset_clears_all_subsystems();

    if (g_failures != 0) {
        std::cerr << "test_ppc_exec_bridge FAILED with " << g_failures << " failure(s).\n";
        return EXIT_FAILURE;
    }

    std::cout << "test_ppc_exec_bridge PASSED (all 6 test suites).\n";
    return EXIT_SUCCESS;
}

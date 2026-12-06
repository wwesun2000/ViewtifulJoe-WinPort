// ============================================================================
// Viewtiful Joe WinPort — Headless JSON-RPC 2.0 Roundtrip Unit Tests for
// VjMcpExtendedDispatcher
// ============================================================================

#include "mcp/vj_mcp_extended_dispatcher.hpp"

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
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

using vj::mcp::GxDrawCallInput;
using vj::mcp::GxPrimKind;
using vj::mcp::GxProjTag;
using vj::mcp::McpExtendedContext;
using vj::mcp::VjMcpExtendedDispatcher;
using vj::mcp::VjMcpGxInspector;
using vj::mcp::VjMcpMemoryWatch;
using vj::mcp::mem_anchors::kMem1CachedBase;
using vj::runtime::PerfFrameSample;
using vj::runtime::TasMovie;
using vj::runtime::TasPadFrame;
using vj::runtime::VjPerfTelemetry;
using vj::runtime::VjTasPlayer;
using vj::runtime::VjTasRecorder;

void test_tools_list_roundtrip() {
    VjMcpExtendedDispatcher disp{};
    const std::string resp = disp.handle_jsonrpc_request(
        R"({"jsonrpc":"2.0","id":1,"method":"tools/list","params":{}})"
    );
    VJ_CHECK(resp.find("\"jsonrpc\":\"2.0\"") != std::string::npos);
    VJ_CHECK(resp.find("\"id\":1") != std::string::npos);
    VJ_CHECK(resp.find("\"mem_watch_add\"") != std::string::npos);
    VJ_CHECK(resp.find("\"mem_watch_list\"") != std::string::npos);
    VJ_CHECK(resp.find("\"mem_watch_diff\"") != std::string::npos);
    VJ_CHECK(resp.find("\"gx_inspect_frame\"") != std::string::npos);
    VJ_CHECK(resp.find("\"perf_summary\"") != std::string::npos);
    VJ_CHECK(resp.find("\"tas_replay_status\"") != std::string::npos);
}

void test_mem_watch_add_list_and_diff_roundtrip() {
    VjMcpMemoryWatch mem_watch{};
    std::vector<uint8_t> mock_mem = {0x00u, 0x00u, 0x00u, 0x10u, 0xAAu, 0xBBu, 0xCCu, 0xDDu};
    const uint32_t test_vaddr = kMem1CachedBase | 0x00100000u;

    auto reader = [&](uint32_t vaddr, uint32_t len, std::vector<uint8_t>& out, std::string& err) -> bool {
        if (vaddr != test_vaddr || len > mock_mem.size()) {
            err = "OOB";
            return false;
        }
        out.assign(mock_mem.begin(), mock_mem.begin() + static_cast<std::ptrdiff_t>(len));
        return true;
    };

    McpExtendedContext ctx{};
    ctx.mem_watch = &mem_watch;
    ctx.mem_reader = reader;
    VjMcpExtendedDispatcher disp(ctx);

    // 1. mem_watch_add via tools/call
    const std::string add_req =
        "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/call\",\"params\":{"
        "\"name\":\"mem_watch_add\",\"arguments\":{"
        "\"vaddr\":" + std::to_string(test_vaddr) +
        ",\"size_bytes\":4,\"access\":\"write\",\"label\":\"vfx_gauge\"}}}";
    const std::string add_resp = disp.handle_jsonrpc_request(add_req);
    VJ_CHECK(add_resp.find("\"ok\":true") != std::string::npos);
    VJ_CHECK(add_resp.find("\"vfx_gauge\"") != std::string::npos);

    // 2. mem_watch_list via tools/call
    const std::string list_resp = disp.handle_jsonrpc_request(
        R"({"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"mem_watch_list","arguments":{}}})"
    );
    VJ_CHECK(list_resp.find("\"count\":1") != std::string::npos);
    VJ_CHECK(list_resp.find("\"vfx_gauge\"") != std::string::npos);

    // 3. Capture before/after snapshots and run mem_watch_diff
    std::string cap_err;
    VJ_CHECK(mem_watch.capture_snapshot("snap_before", test_vaddr, 8u, 10u, reader, cap_err));
    mock_mem[3] = 0x20u;
    VJ_CHECK(mem_watch.capture_snapshot("snap_after", test_vaddr, 8u, 11u, reader, cap_err));

    const std::string diff_resp = disp.handle_jsonrpc_request(
        R"({"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"mem_watch_diff","arguments":{"before_name":"snap_before","after_name":"snap_after"}}})"
    );
    VJ_CHECK(diff_resp.find("\"error\"") == std::string::npos);
    VJ_CHECK(diff_resp.find("\"changed_byte_count\":1") != std::string::npos);
}

void test_gx_perf_and_tas_tools_roundtrip() {
    VjMcpGxInspector gx_inspector{};
    gx_inspector.begin_frame(42u, 640.0f, 480.0f);
    GxDrawCallInput draw{};
    draw.primitive_type = GxPrimKind::Triangles;
    draw.vertex_count = 30u;
    draw.projection_tag = GxProjTag::Perspective3D;
    gx_inspector.record_draw_call(draw);
    gx_inspector.end_frame();

    VjPerfTelemetry perf{};
    PerfFrameSample s{};
    s.frame_index = 1ull;
    s.frame_duration_ms = 16.5;
    s.ppc_insns = 4000000ull;
    perf.record_frame(s);

    VjTasRecorder rec{};
    rec.begin(vj::runtime::TasMovieMetadata{});
    TasPadFrame pad{};
    pad.buttons = 0x0100u;
    rec.record_frames(pad, 10u);

    VjTasPlayer player{};
    VJ_CHECK(player.load_movie(rec.movie()));
    TasPadFrame out_pad{};
    uint32_t out_idx = 0u;
    VJ_CHECK(player.next_frame(out_pad, out_idx));
    VJ_CHECK(player.next_frame(out_pad, out_idx));
    VJ_CHECK(player.next_frame(out_pad, out_idx));

    McpExtendedContext ctx{};
    ctx.gx_inspector = &gx_inspector;
    ctx.perf_telemetry = &perf;
    ctx.tas_player = &player;
    VjMcpExtendedDispatcher disp(ctx);

    const std::string gx_resp = disp.handle_jsonrpc_request(
        R"({"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"gx_inspect_frame","arguments":{"summary_only":true}}})"
    );
    VJ_CHECK(gx_resp.find("\"error\"") == std::string::npos);
    VJ_CHECK(gx_resp.find("\"total_draws\":1") != std::string::npos);

    const std::string perf_resp = disp.handle_jsonrpc_request(
        R"({"jsonrpc":"2.0","id":6,"method":"tools/call","params":{"name":"perf_summary","arguments":{}}})"
    );
    VJ_CHECK(perf_resp.find("\"error\"") == std::string::npos);
    VJ_CHECK(perf_resp.find("\"total_frames_recorded\":1") != std::string::npos);

    const std::string tas_resp = disp.handle_jsonrpc_request(
        R"({"jsonrpc":"2.0","id":7,"method":"tools/call","params":{"name":"tas_replay_status","arguments":{}}})"
    );
    VJ_CHECK(tas_resp.find("\"loaded\":true") != std::string::npos);
    VJ_CHECK(tas_resp.find("\"current_frame\":3") != std::string::npos);
    VJ_CHECK(tas_resp.find("\"total_frames\":10") != std::string::npos);
    VJ_CHECK(tas_resp.find("\"is_finished\":false") != std::string::npos);
}

void test_jsonrpc_error_paths() {
    VjMcpMemoryWatch mem_watch{};
    McpExtendedContext ctx{};
    ctx.mem_watch = &mem_watch;
    VjMcpExtendedDispatcher disp(ctx);

    const std::string unknown = disp.handle_jsonrpc_request(
        R"({"jsonrpc":"2.0","id":8,"method":"tools/call","params":{"name":"no_such_tool","arguments":{}}})"
    );
    VJ_CHECK(unknown.find("\"code\":-32601") != std::string::npos);

    const std::string bad_params = disp.handle_jsonrpc_request(
        R"({"jsonrpc":"2.0","id":9,"method":"tools/call","params":{"name":"mem_watch_add","arguments":{}}})"
    );
    VJ_CHECK(bad_params.find("\"code\":-32602") != std::string::npos);
}

} // namespace

int main() {
    test_tools_list_roundtrip();
    test_mem_watch_add_list_and_diff_roundtrip();
    test_gx_perf_and_tas_tools_roundtrip();
    test_jsonrpc_error_paths();

    if (g_failures != 0) {
        std::cerr << "test_mcp_extended_dispatcher FAILED with " << g_failures << " failure(s).\n";
        return EXIT_FAILURE;
    }

    std::cout << "test_mcp_extended_dispatcher PASSED (all 4 test suites).\n";
    return EXIT_SUCCESS;
}

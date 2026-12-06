#pragma once

// ============================================================================
// Viewtiful Joe WinPort -- Production --mcp-stdio Master Session Adapter
// Consolidates:
//   - VjMcpUnifiedRouter (22 core + extended JSON-RPC 2.0 tools)
//   - VjMcpStructInspector (GVFJ08 g_sys / g_title_ctx / Port 0 PAD decode)
//   - VjMcpBreakpointEngine (exec breakpoints, masked watchpoints, single-step)
//   - VjMcpFrameProfilerTrace (Chrome/Perfetto trace_event JSON export)
//   - VjMcpGxDrawCapturer (per-frame 3D/2D/FMV drawcall capture & filtering)
//   - VjMcpL10nLiveDebugger (DEC-022 StylizedArtSkip & safe-box diagnostics)
//   - VjMcpBatchStdioHarness (Content-Length / NDJSON / batch JSON-RPC framer)
// Standalone C++20, zero external JSON deps, zero <windows.h> dependency.
// ============================================================================

#include "mcp/vj_mcp_server.hpp"
#include "mcp/vj_mcp_struct_inspector.hpp"
#include "mcp/vj_mcp_unified_router.hpp"
#include "runtime/vj_mcp_batch_stdio_harness.hpp"
#include "runtime/vj_mcp_breakpoint_engine.hpp"
#include "runtime/vj_mcp_frame_profiler_trace.hpp"
#include "runtime/vj_mcp_gx_draw_capturer.hpp"
#include "runtime/vj_mcp_l10n_live_debugger.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vj::mcp {

struct HostMcpSessionConfig {
    size_t         profiler_ring_capacity = VjMcpFrameProfilerTrace::kDefaultRingCapacity;
    size_t         max_draws_per_frame    = VjMcpGxDrawCapturer::kDefaultMaxDrawsPerFrame;
    size_t         max_frame_history      = VjMcpGxDrawCapturer::kDefaultMaxFrameHistory;
    L10nDbgSafeBox l10n_safe_box{};
    size_t         max_l10n_events        = VjMcpL10nLiveDebugger::kDefaultMaxEvents;
    size_t         max_stdio_payload_bytes = VjMcpBatchStdioHarness::kDefaultMaxPayloadBytes;
};

struct HostMcpSessionStatus {
    size_t   unified_tool_count   = 0u;
    bool     paused_on_break      = false;
    uint64_t total_rpc_requests   = 0ull;
    uint64_t master_tool_requests = 0ull;
    uint64_t router_requests      = 0ull;
    uint64_t total_exec_breaks    = 0ull;
    uint64_t total_watch_breaks   = 0ull;
    size_t   profiler_spans       = 0u;
    size_t   captured_frames      = 0u;
    size_t   l10n_events          = 0u;
};

class VjHostMcpMasterAdapter {
public:
    explicit VjHostMcpMasterAdapter(
        IMcpDebugTarget& target,
        const HostMcpSessionConfig& cfg = HostMcpSessionConfig{}
    );
    ~VjHostMcpMasterAdapter() = default;

    VjHostMcpMasterAdapter(const VjHostMcpMasterAdapter&) = delete;
    VjHostMcpMasterAdapter& operator=(const VjHostMcpMasterAdapter&) = delete;

    void reset_session() noexcept;

    // ---- Stdio framing & JSON-RPC 2.0 dispatch ----
    [[nodiscard]] std::vector<std::string> feed_stdio_chunk(std::string_view chunk);
    [[nodiscard]] std::string handle_jsonrpc_request(std::string_view request_json);

    // ---- Runtime debug/pause hooks ----
    [[nodiscard]] std::optional<McpBreakNotification> on_ppc_exec(
        uint32_t pc,
        uint32_t frame_index
    );
    [[nodiscard]] std::vector<McpBreakNotification> on_memory_access(
        uint32_t access_addr,
        uint32_t access_size,
        McpBpWatchAccess access_kind,
        uint32_t old_value,
        uint32_t new_value,
        uint32_t pc,
        uint32_t frame_index
    );

    [[nodiscard]] bool is_paused() const noexcept { return paused_on_break_; }
    [[nodiscard]] const std::optional<McpBreakNotification>& last_break() const noexcept {
        return last_break_;
    }
    void resume_execution() noexcept;

    // ---- Session status & subsystem accessors ----
    [[nodiscard]] HostMcpSessionStatus status() const noexcept;
    [[nodiscard]] std::string format_status_json() const;

    [[nodiscard]] VjMcpUnifiedRouter& router() noexcept { return router_; }
    [[nodiscard]] const VjMcpUnifiedRouter& router() const noexcept { return router_; }

    [[nodiscard]] VjMcpStructInspector& struct_inspector() noexcept { return struct_inspector_; }
    [[nodiscard]] const VjMcpStructInspector& struct_inspector() const noexcept { return struct_inspector_; }

    [[nodiscard]] VjMcpBreakpointEngine& breakpoints() noexcept { return breakpoints_; }
    [[nodiscard]] const VjMcpBreakpointEngine& breakpoints() const noexcept { return breakpoints_; }

    [[nodiscard]] VjMcpFrameProfilerTrace& profiler() noexcept { return profiler_; }
    [[nodiscard]] const VjMcpFrameProfilerTrace& profiler() const noexcept { return profiler_; }

    [[nodiscard]] VjMcpGxDrawCapturer& draw_capturer() noexcept { return draw_capturer_; }
    [[nodiscard]] const VjMcpGxDrawCapturer& draw_capturer() const noexcept { return draw_capturer_; }

    [[nodiscard]] VjMcpL10nLiveDebugger& l10n_debugger() noexcept { return l10n_debugger_; }
    [[nodiscard]] const VjMcpL10nLiveDebugger& l10n_debugger() const noexcept { return l10n_debugger_; }

    [[nodiscard]] VjMcpBatchStdioHarness& stdio_harness() noexcept { return stdio_harness_; }
    [[nodiscard]] const VjMcpBatchStdioHarness& stdio_harness() const noexcept { return stdio_harness_; }

private:
    static StructInspReadFn make_target_reader(IMcpDebugTarget& target);
    static bool extract_json_string_field(
        std::string_view json,
        std::string_view key,
        std::string& out_val
    );
    static std::string extract_json_id_raw(std::string_view json);
    static std::string wrap_jsonrpc_result(std::string_view id_raw, std::string_view result_json);

    IMcpDebugTarget&                    target_;
    VjMcpUnifiedRouter                  router_;
    VjMcpStructInspector                struct_inspector_;
    VjMcpBreakpointEngine               breakpoints_{};
    VjMcpFrameProfilerTrace             profiler_;
    VjMcpGxDrawCapturer                 draw_capturer_;
    VjMcpL10nLiveDebugger               l10n_debugger_;
    VjMcpBatchStdioHarness              stdio_harness_;
    bool                                paused_on_break_      = false;
    std::optional<McpBreakNotification> last_break_{};
    uint64_t                            total_rpc_requests_   = 0ull;
    uint64_t                            master_tool_requests_ = 0ull;
    uint64_t                            router_requests_      = 0ull;
};

} // namespace vj::mcp

#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Production `--mcp-stdio` Live Session Supervisor,
// Breakpoint/Watchpoint Pause Hub, Perfetto Trace Dumper & 16:9 Ortho/VFX
// Regression Runner
// Standalone C++20, zero external JSON deps, zero <windows.h>, MSVC /W4 clean.
// ============================================================================

#include "mcp/vj_mcp_server.hpp"
#include "runtime/vj_mcp_breakpoint_engine.hpp"
#include "runtime/vj_mcp_frame_profiler_trace.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vj::mcp {

enum class ProdMcpRunMode : uint8_t {
    InteractiveStdio = 0u,
    HeadlessBatch    = 1u
};

struct ProdMcpSupervisorConfig {
    ProdMcpRunMode mode                    = ProdMcpRunMode::HeadlessBatch;
    size_t         profiler_ring_capacity  = 1024u;
    size_t         max_stdio_payload_bytes = 262144u;
    bool           pause_on_breakpoint     = true;
    bool           record_rpc_spans        = true;
};

struct ProdMcpOrthoCheckSpec {
    uint32_t    aspect_mode      = 1u; // 0=4:3, 1=16:9, 2=21:9
    std::string label            = "16:9";
    float       min_aspect       = 1.70f;
    float       max_aspect       = 1.85f;
    float       min_ortho_width  = 600.0f;
    float       max_ortho_width  = 960.0f;
    float       min_ortho_height = 440.0f;
    float       max_ortho_height = 520.0f;
};

struct ProdMcpOrthoCheckResult {
    bool        passed        = false;
    uint32_t    aspect_mode   = 0u;
    float       target_aspect = 0.0f;
    float       ortho_width   = 0.0f;
    float       ortho_height  = 0.0f;
    std::string diagnostic{};
};

struct ProdMcpVfxScenarioConfig {
    std::string           iso_path{};
    uint32_t              warmup_frames    = 4u;
    uint32_t              vfx_hold_frames  = 2u;
    uint16_t              pad_bit_slow     = 0x0040u; // L
    uint16_t              pad_bit_mach     = 0x0020u; // R
    uint16_t              pad_bit_zoom     = 0x0010u; // Z
    ProdMcpOrthoCheckSpec ortho_spec{};
};

struct ProdMcpVfxScenarioReport {
    bool                    all_passed        = false;
    bool                    boot_ok           = false;
    bool                    step_ok           = false;
    bool                    ortho_ok          = false;
    bool                    slow_verified     = false;
    bool                    mach_verified     = false;
    bool                    zoom_verified     = false;
    uint32_t                total_frames      = 0u;
    ProdMcpOrthoCheckResult ortho_result{};
    RuntimeDiagInfo         final_runtime_diag{};
    std::string             failure_reason{};
};

struct ProdMcpSupervisorStatus {
    ProdMcpRunMode mode                   = ProdMcpRunMode::HeadlessBatch;
    bool           paused_on_break        = false;
    uint64_t       total_rpc_requests     = 0ull;
    uint64_t       supervisor_rpc_handled = 0ull;
    uint64_t       server_rpc_forwarded   = 0ull;
    uint64_t       total_exec_breaks      = 0ull;
    uint64_t       total_watch_breaks     = 0ull;
    size_t         active_exec_bps        = 0u;
    size_t         active_watchpoints     = 0u;
    size_t         stored_trace_spans     = 0u;
    uint32_t       last_stepped_frame     = 0u;
};

class VjProdMcpLiveSessionSupervisor {
public:
    explicit VjProdMcpLiveSessionSupervisor(
        IMcpDebugTarget& target,
        const ProdMcpSupervisorConfig& cfg = ProdMcpSupervisorConfig{}
    );
    ~VjProdMcpLiveSessionSupervisor() = default;

    VjProdMcpLiveSessionSupervisor(const VjProdMcpLiveSessionSupervisor&)            = delete;
    VjProdMcpLiveSessionSupervisor& operator=(const VjProdMcpLiveSessionSupervisor&) = delete;

    void reset_session() noexcept;

    // ---- Stdio framing (Content-Length & NDJSON) + JSON-RPC 2.0 dispatch ----
    [[nodiscard]] std::vector<std::string> feed_stdio_chunk(std::string_view chunk);
    [[nodiscard]] std::string handle_jsonrpc_message(std::string_view request_json);
    [[nodiscard]] static std::string frame_content_length(std::string_view payload);

    // ---- Breakpoint & Masked Watchpoint Management ----
    [[nodiscard]] uint32_t add_exec_breakpoint(
        uint32_t pc,
        const std::string& label,
        uint64_t required_hits = 1ull,
        bool one_shot = false
    );
    bool remove_exec_breakpoint(uint32_t id);

    [[nodiscard]] uint32_t add_data_watchpoint(
        uint32_t addr,
        uint32_t size_bytes,
        McpBpWatchAccess access,
        uint32_t value_mask,
        const std::string& label,
        bool only_on_masked_change = true,
        uint64_t required_hits = 1ull
    );
    bool remove_data_watchpoint(uint32_t id);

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

    // ---- Perfetto / Chrome trace_event Profiler ----
    void record_trace_span(
        ProfilerSpanCategory category,
        std::string_view name,
        uint64_t start_us,
        uint64_t duration_us,
        uint32_t frame_index,
        uint32_t tid = 1u
    );
    [[nodiscard]] std::string export_perfetto_trace_json(size_t max_events = 0u) const;
    [[nodiscard]] size_t stored_trace_span_count() const noexcept { return trace_spans_.size(); }

    // ---- 16:9 Ortho Bounds & Scripted Stage 1 VFX Regression ----
    [[nodiscard]] ProdMcpOrthoCheckResult verify_ortho_bounds(
        const ProdMcpOrthoCheckSpec& spec
    ) const;

    [[nodiscard]] ProdMcpVfxScenarioReport run_stage1_vfx_regression(
        const ProdMcpVfxScenarioConfig& cfg
    );

    [[nodiscard]] ProdMcpSupervisorStatus status() const noexcept;
    [[nodiscard]] std::string format_status_json() const;

    [[nodiscard]] McpStdioServer& server() noexcept { return server_; }
    [[nodiscard]] const McpStdioServer& server() const noexcept { return server_; }

private:
    static std::string json_escape(std::string_view raw);
    static std::string category_to_string(ProfilerSpanCategory cat) noexcept;
    static std::string extract_json_id_raw(std::string_view json);
    static bool extract_json_string_field(
        std::string_view json,
        std::string_view key,
        std::string& out_val
    );
    static bool parse_content_length_header(std::string_view header, size_t& out_len) noexcept;
    static bool access_matches(McpBpWatchAccess watch_kind, McpBpWatchAccess event_kind) noexcept;
    static bool ranges_overlap(
        uint32_t a_addr, uint32_t a_size, uint32_t b_addr, uint32_t b_size
    ) noexcept;

    std::string wrap_jsonrpc_result(std::string_view id_raw, std::string_view result_json) const;
    bool try_handle_supervisor_tool(
        std::string_view request_json,
        std::string_view id_raw,
        std::string& out_response
    );

    IMcpDebugTarget&                  target_;
    McpStdioServer                    server_;
    ProdMcpSupervisorConfig           cfg_{};

    std::string                       stdio_rx_buffer_{};
    bool                              paused_on_break_        = false;
    std::optional<McpBreakNotification> last_break_{};

    uint32_t                          next_exec_id_           = 1u;
    uint32_t                          next_watch_id_          = 1u;
    uint64_t                          next_break_seq_         = 1ull;
    std::vector<McpExecBreakpoint>    exec_bps_{};
    std::vector<McpMaskedWatchpoint>  watchpoints_{};
    uint64_t                          total_exec_breaks_      = 0ull;
    uint64_t                          total_watch_breaks_     = 0ull;

    uint64_t                          next_trace_seq_         = 1ull;
    std::vector<ProfilerTraceSpan>    trace_spans_{};

    uint64_t                          total_rpc_requests_     = 0ull;
    uint64_t                          supervisor_rpc_handled_ = 0ull;
    uint64_t                          server_rpc_forwarded_   = 0ull;
    uint32_t                          last_stepped_frame_     = 0u;
    uint64_t                          synthetic_clock_us_     = 0ull;
};

} // namespace vj::mcp

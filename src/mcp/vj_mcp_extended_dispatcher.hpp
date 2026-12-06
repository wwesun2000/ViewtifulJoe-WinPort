#pragma once

// ============================================================================
// Viewtiful Joe WinPort — JSON-RPC 2.0 Extended MCP Tool Sub-Dispatcher
// Exposes schemas and handlers for:
//   - mem_watch_add
//   - mem_watch_list
//   - mem_watch_diff
//   - gx_inspect_frame
//   - perf_summary
//   - tas_replay_status
// Standalone C++20, zero external JSON deps, zero <windows.h> dependency.
// ============================================================================

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "runtime/vj_perf_telemetry.hpp"
#include "runtime/vj_tas_replay.hpp"
#include "vj_mcp_gx_inspector.hpp"
#include "vj_mcp_memory_watch.hpp"

namespace vj::mcp {

inline constexpr int32_t kJsonRpcParseError     = -32700;
inline constexpr int32_t kJsonRpcInvalidRequest = -32600;
inline constexpr int32_t kJsonRpcMethodNotFound = -32601;
inline constexpr int32_t kJsonRpcInvalidParams  = -32602;
inline constexpr int32_t kJsonRpcInternalError  = -32603;

struct McpToolSchema {
    std::string name{};
    std::string description{};
    std::string input_schema_json{};
};

struct McpToolCallResult {
    bool        ok         = false;
    int32_t     error_code = 0;
    std::string error_message{};
    std::string result_json{};
};

struct McpExtendedContext {
    VjMcpMemoryWatch*             mem_watch      = nullptr;
    MemReadCallback               mem_reader{};
    VjMcpGxInspector*             gx_inspector   = nullptr;
    vj::runtime::VjPerfTelemetry* perf_telemetry = nullptr;
    vj::runtime::VjTasPlayer*     tas_player     = nullptr;
};

class VjMcpExtendedDispatcher {
public:
    explicit VjMcpExtendedDispatcher(McpExtendedContext ctx = {});
    ~VjMcpExtendedDispatcher() = default;

    void set_context(McpExtendedContext ctx);
    [[nodiscard]] const McpExtendedContext& context() const noexcept { return ctx_; }

    // Tool schema catalog
    [[nodiscard]] const std::vector<McpToolSchema>& tool_schemas() const noexcept { return schemas_; }
    [[nodiscard]] std::string format_tools_list_json() const;

    // Direct tool invocation by name + JSON object arguments
    [[nodiscard]] McpToolCallResult call_tool(
        std::string_view tool_name,
        std::string_view arguments_json
    );

    // Full JSON-RPC 2.0 request router supporting "tools/list", "tools/call", and direct tool methods
    [[nodiscard]] std::string handle_jsonrpc_request(std::string_view request_json);

private:
    McpToolCallResult handle_mem_watch_add(std::string_view args_json);
    McpToolCallResult handle_mem_watch_list(std::string_view args_json) const;
    McpToolCallResult handle_mem_watch_diff(std::string_view args_json) const;
    McpToolCallResult handle_gx_inspect_frame(std::string_view args_json) const;
    McpToolCallResult handle_perf_summary(std::string_view args_json) const;
    McpToolCallResult handle_tas_replay_status(std::string_view args_json) const;

    static std::vector<McpToolSchema> build_schemas();
    static std::string json_escape(std::string_view raw);
    static std::string format_hex_u32(uint32_t val);
    static std::string format_jsonrpc_success(std::string_view id_raw, std::string_view result_json);
    static std::string format_jsonrpc_error(std::string_view id_raw, int32_t code, std::string_view message);

    static bool extract_raw_field(std::string_view json, std::string_view key, std::string& out_raw);
    static bool extract_string_field(std::string_view json, std::string_view key, std::string& out_str);
    static bool extract_u32_field(std::string_view json, std::string_view key, uint32_t& out_val);
    static bool extract_bool_field(std::string_view json, std::string_view key, bool& out_val);

    McpExtendedContext         ctx_{};
    std::vector<McpToolSchema> schemas_{};
};

} // namespace vj::mcp

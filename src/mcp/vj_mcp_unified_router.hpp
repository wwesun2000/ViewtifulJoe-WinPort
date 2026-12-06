#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Unified MCP Router
// Merges 16 core IMcpDebugTarget tools and 6 VjMcpExtendedDispatcher tools
// into a single deduplicated 22-tool JSON-RPC 2.0 surface.
// Standalone C++20, zero external JSON deps, zero Win32 header dependency.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "vj_mcp_extended_dispatcher.hpp"
#include "vj_mcp_server.hpp"

namespace vj::mcp {

class VjMcpUnifiedRouter {
public:
    static constexpr size_t kExpectedUnifiedToolCount = 22u;

    explicit VjMcpUnifiedRouter(IMcpDebugTarget& target, McpExtendedContext ext_ctx = {});
    ~VjMcpUnifiedRouter() = default;

    VjMcpUnifiedRouter(const VjMcpUnifiedRouter&) = delete;
    VjMcpUnifiedRouter& operator=(const VjMcpUnifiedRouter&) = delete;

    // Updates the attached extended dispatcher context.
    void set_extended_context(McpExtendedContext ext_ctx);
    [[nodiscard]] const McpExtendedContext& extended_context() const noexcept {
        return extended_.context();
    }

    // Merged, deduplicated 22-tool schema catalog (16 core + 6 extended).
    [[nodiscard]] const std::vector<McpToolSchema>& tool_schemas() const noexcept {
        return merged_schemas_;
    }
    [[nodiscard]] size_t tool_count() const noexcept { return merged_schemas_.size(); }
    [[nodiscard]] std::string format_tools_list_json() const;

    [[nodiscard]] bool is_core_tool(std::string_view tool_name) const noexcept;
    [[nodiscard]] bool is_extended_tool(std::string_view tool_name) const noexcept;

    // Direct structured tool invocation.
    [[nodiscard]] McpToolCallResult call_tool(
        std::string_view tool_name,
        std::string_view args_json
    );

    // Deterministic JSON-RPC 2.0 response wrapper for a single tool invocation.
    [[nodiscard]] std::string dispatch_tool_call(
        std::string_view tool_name,
        std::string_view args_json,
        std::string_view request_id_raw = "1"
    );

    // Full JSON-RPC 2.0 router ("initialize", "ping", "tools/list", "tools/call", or direct tool name).
    [[nodiscard]] std::string handle_jsonrpc_request(std::string_view request_json);

    [[nodiscard]] VjMcpExtendedDispatcher& extended_dispatcher() noexcept { return extended_; }
    [[nodiscard]] const VjMcpExtendedDispatcher& extended_dispatcher() const noexcept { return extended_; }

private:
    McpToolCallResult dispatch_core_tool(std::string_view tool_name, std::string_view args_json);

    McpToolCallResult handle_boot(std::string_view args_json);
    McpToolCallResult handle_reset(std::string_view args_json);
    McpToolCallResult handle_step_frames(std::string_view args_json);
    McpToolCallResult handle_inject_pad(std::string_view args_json);
    McpToolCallResult handle_framebuffer_info() const;
    McpToolCallResult handle_save_screenshot_bmp(std::string_view args_json) const;
    McpToolCallResult handle_read_be_u32(std::string_view args_json) const;
    McpToolCallResult handle_write_be_u32(std::string_view args_json);
    McpToolCallResult handle_read_regs() const;
    McpToolCallResult handle_gx_diag() const;
    McpToolCallResult handle_iso_info() const;
    McpToolCallResult handle_list_fst(std::string_view args_json) const;
    McpToolCallResult handle_read_be_range(std::string_view args_json) const;
    McpToolCallResult handle_l10n_diag() const;
    McpToolCallResult handle_audio_diag() const;
    McpToolCallResult handle_runtime_diag() const;

    void rebuild_merged_schemas();
    [[nodiscard]] static std::vector<McpToolSchema> build_core_schemas();

    [[nodiscard]] static std::string json_escape(std::string_view raw);
    [[nodiscard]] static std::string format_hex_u32(uint32_t val);
    [[nodiscard]] static std::string format_hex_u64(uint64_t val);
    [[nodiscard]] static std::string format_float(float val);
    [[nodiscard]] static std::string format_jsonrpc_success(
        std::string_view id_raw,
        std::string_view result_json
    );
    [[nodiscard]] static std::string format_jsonrpc_error(
        std::string_view id_raw,
        int32_t code,
        std::string_view message
    );

    [[nodiscard]] static bool is_valid_json_object_envelope(std::string_view json) noexcept;
    [[nodiscard]] static bool extract_raw_field(
        std::string_view json,
        std::string_view key,
        std::string& out_raw
    );
    [[nodiscard]] static bool extract_string_field(
        std::string_view json,
        std::string_view key,
        std::string& out_str
    );
    [[nodiscard]] static bool extract_u32_field(
        std::string_view json,
        std::string_view key,
        uint32_t& out_val
    );
    [[nodiscard]] static bool extract_i32_field(
        std::string_view json,
        std::string_view key,
        int32_t& out_val
    );

    IMcpDebugTarget&           target_;
    VjMcpExtendedDispatcher    extended_;
    std::vector<McpToolSchema> core_schemas_{};
    std::vector<McpToolSchema> merged_schemas_{};
};

} // namespace vj::mcp

#include "vj_mcp_unified_router.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <unordered_set>

namespace vj::mcp {

namespace {

std::string_view trim_ws(std::string_view sv) noexcept {
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.front())) != 0) {
        sv.remove_prefix(1u);
    }
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.back())) != 0) {
        sv.remove_suffix(1u);
    }
    return sv;
}

bool parse_u32_token(std::string_view raw, uint32_t& out_val) noexcept {
    raw = trim_ws(raw);
    if (raw.empty()) {
        return false;
    }
    if (raw.size() >= 2u && raw.front() == '"' && raw.back() == '"') {
        raw.remove_prefix(1u);
        raw.remove_suffix(1u);
        raw = trim_ws(raw);
    }
    if (raw.empty() || raw.front() == '-') {
        return false;
    }

    const std::string buf(raw);
    char* end_ptr = nullptr;
    const unsigned long parsed = std::strtoul(buf.c_str(), &end_ptr, 0);
    if (end_ptr == nullptr || end_ptr == buf.c_str() || *end_ptr != '\0') {
        return false;
    }
    if (parsed > 0xFFFFFFFFul) {
        return false;
    }
    out_val = static_cast<uint32_t>(parsed);
    return true;
}

bool parse_i32_token(std::string_view raw, int32_t& out_val) noexcept {
    raw = trim_ws(raw);
    if (raw.empty()) {
        return false;
    }
    if (raw.size() >= 2u && raw.front() == '"' && raw.back() == '"') {
        raw.remove_prefix(1u);
        raw.remove_suffix(1u);
        raw = trim_ws(raw);
    }
    if (raw.empty()) {
        return false;
    }

    const std::string buf(raw);
    char* end_ptr = nullptr;
    const long parsed = std::strtol(buf.c_str(), &end_ptr, 0);
    if (end_ptr == nullptr || end_ptr == buf.c_str() || *end_ptr != '\0') {
        return false;
    }
    if (parsed < -2147483648l || parsed > 2147483647l) {
        return false;
    }
    out_val = static_cast<int32_t>(parsed);
    return true;
}

McpToolCallResult make_error_result(int32_t code, std::string_view msg) {
    McpToolCallResult r{};
    r.ok            = false;
    r.error_code    = code;
    r.error_message = std::string(msg);
    return r;
}

McpToolCallResult make_ok_result(std::string result_json) {
    McpToolCallResult r{};
    r.ok          = true;
    r.error_code  = 0;
    r.result_json = std::move(result_json);
    return r;
}

} // namespace

VjMcpUnifiedRouter::VjMcpUnifiedRouter(IMcpDebugTarget& target, McpExtendedContext ext_ctx)
    : target_(target),
      extended_(std::move(ext_ctx)),
      core_schemas_(build_core_schemas()) {
    rebuild_merged_schemas();
}

void VjMcpUnifiedRouter::set_extended_context(McpExtendedContext ext_ctx) {
    extended_.set_context(std::move(ext_ctx));
    rebuild_merged_schemas();
}

void VjMcpUnifiedRouter::rebuild_merged_schemas() {
    merged_schemas_.clear();
    std::unordered_set<std::string> seen{};
    merged_schemas_.reserve(core_schemas_.size() + extended_.tool_schemas().size());

    for (const McpToolSchema& schema : core_schemas_) {
        if (seen.insert(schema.name).second) {
            merged_schemas_.push_back(schema);
        }
    }
    for (const McpToolSchema& schema : extended_.tool_schemas()) {
        if (seen.insert(schema.name).second) {
            merged_schemas_.push_back(schema);
        }
    }
}

std::vector<McpToolSchema> VjMcpUnifiedRouter::build_core_schemas() {
    return {
        {
            "boot",
            "Boots a user-supplied disc image path on the target runtime.",
            "{\"type\":\"object\",\"properties\":{\"iso_path\":{\"type\":\"string\"}},\"required\":[\"iso_path\"]}"
        },
        {
            "reset",
            "Resets the guest runtime state to initial boot conditions.",
            "{\"type\":\"object\",\"properties\":{}}"
        },
        {
            "step_frames",
            "Advances the runtime deterministically by count frames.",
            "{\"type\":\"object\",\"properties\":{\"count\":{\"type\":\"integer\"},\"max_insns_per_frame\":{\"type\":\"integer\"}}}"
        },
        {
            "inject_pad",
            "Injects GameCube controller state for a specified port.",
            "{\"type\":\"object\",\"properties\":{\"port\":{\"type\":\"integer\"},\"buttons\":{\"type\":\"integer\"},\"stick_x\":{\"type\":\"integer\"},\"stick_y\":{\"type\":\"integer\"},\"cstick_x\":{\"type\":\"integer\"},\"cstick_y\":{\"type\":\"integer\"},\"trigger_l\":{\"type\":\"integer\"},\"trigger_r\":{\"type\":\"integer\"}}}"
        },
        {
            "framebuffer_info",
            "Returns current framebuffer dimensions, format, frame count, and FNV-1a hash.",
            "{\"type\":\"object\",\"properties\":{}}"
        },
        {
            "save_screenshot_bmp",
            "Saves the current framebuffer to a BMP file on disk.",
            "{\"type\":\"object\",\"properties\":{\"out_path\":{\"type\":\"string\"}},\"required\":[\"out_path\"]}"
        },
        {
            "read_be_u32",
            "Reads a big-endian 32-bit word from guest virtual address vaddr.",
            "{\"type\":\"object\",\"properties\":{\"vaddr\":{\"type\":\"integer\"}},\"required\":[\"vaddr\"]}"
        },
        {
            "write_be_u32",
            "Writes a big-endian 32-bit word to guest virtual address vaddr.",
            "{\"type\":\"object\",\"properties\":{\"vaddr\":{\"type\":\"integer\"},\"val\":{\"type\":\"integer\"}},\"required\":[\"vaddr\",\"val\"]}"
        },
        {
            "read_regs",
            "Returns a snapshot of guest PowerPC registers and counters.",
            "{\"type\":\"object\",\"properties\":{}}"
        },
        {
            "gx_diag",
            "Returns GX FIFO, viewport, aspect mode, and overlay diagnostics.",
            "{\"type\":\"object\",\"properties\":{}}"
        },
        {
            "iso_info",
            "Returns loaded disc metadata including GameID, revision, and FST count.",
            "{\"type\":\"object\",\"properties\":{}}"
        },
        {
            "list_fst",
            "Lists FST entries matching an optional substring filter up to limit.",
            "{\"type\":\"object\",\"properties\":{\"filter\":{\"type\":\"string\"},\"limit\":{\"type\":\"integer\"}}}"
        },
        {
            "read_be_range",
            "Reads up to 256 big-endian bytes starting at guest virtual address vaddr.",
            "{\"type\":\"object\",\"properties\":{\"vaddr\":{\"type\":\"integer\"},\"length\":{\"type\":\"integer\"}},\"required\":[\"vaddr\",\"length\"]}"
        },
        {
            "l10n_diag",
            "Returns localization overlay status, active locale, and dictionary entry count.",
            "{\"type\":\"object\",\"properties\":{}}"
        },
        {
            "audio_diag",
            "Returns audio mixer sample rate, active voices, mixed frames, and mute state.",
            "{\"type\":\"object\",\"properties\":{}}"
        },
        {
            "runtime_diag",
            "Returns OS thread list, arena bounds, DVD callbacks, and VFX mode flags.",
            "{\"type\":\"object\",\"properties\":{}}"
        }
    };
}

std::string VjMcpUnifiedRouter::format_tools_list_json() const {
    std::string out = "{\"tools\":[";
    for (size_t i = 0u; i < merged_schemas_.size(); ++i) {
        if (i > 0u) {
            out += ",";
        }
        const McpToolSchema& s = merged_schemas_[i];
        out += "{\"name\":\"";
        out += json_escape(s.name);
        out += "\",\"description\":\"";
        out += json_escape(s.description);
        out += "\",\"inputSchema\":";
        out += s.input_schema_json.empty() ? "{}" : s.input_schema_json;
        out += "}";
    }
    out += "]}";
    return out;
}

bool VjMcpUnifiedRouter::is_core_tool(std::string_view tool_name) const noexcept {
    for (const McpToolSchema& s : core_schemas_) {
        if (s.name == tool_name) {
            return true;
        }
    }
    return false;
}

bool VjMcpUnifiedRouter::is_extended_tool(std::string_view tool_name) const noexcept {
    for (const McpToolSchema& s : extended_.tool_schemas()) {
        if (s.name == tool_name) {
            return true;
        }
    }
    return false;
}

McpToolCallResult VjMcpUnifiedRouter::call_tool(
    std::string_view tool_name,
    std::string_view args_json
) {
    if (tool_name.empty()) {
        return make_error_result(kJsonRpcInvalidParams, "tool_name must not be empty");
    }

    const std::string_view trimmed_args = trim_ws(args_json);
    const std::string_view effective_args = trimmed_args.empty() ? std::string_view("{}") : trimmed_args;
    if (!is_valid_json_object_envelope(effective_args)) {
        return make_error_result(kJsonRpcInvalidParams, "tool arguments must be a JSON object");
    }

    if (is_core_tool(tool_name)) {
        return dispatch_core_tool(tool_name, effective_args);
    }
    if (is_extended_tool(tool_name)) {
        return extended_.call_tool(tool_name, effective_args);
    }

    return make_error_result(kJsonRpcMethodNotFound, "unknown MCP tool: " + std::string(tool_name));
}

std::string VjMcpUnifiedRouter::dispatch_tool_call(
    std::string_view tool_name,
    std::string_view args_json,
    std::string_view request_id_raw
) {
    const std::string_view id = trim_ws(request_id_raw).empty() ? std::string_view("1") : trim_ws(request_id_raw);
    const McpToolCallResult res = call_tool(tool_name, args_json);
    if (!res.ok) {
        const int32_t code = (res.error_code != 0) ? res.error_code : kJsonRpcInternalError;
        return format_jsonrpc_error(id, code, res.error_message);
    }
    return format_jsonrpc_success(id, res.result_json.empty() ? "{}" : res.result_json);
}

std::string VjMcpUnifiedRouter::handle_jsonrpc_request(std::string_view request_json) {
    const std::string_view trimmed = trim_ws(request_json);
    if (!is_valid_json_object_envelope(trimmed)) {
        return format_jsonrpc_error("null", kJsonRpcParseError, "malformed JSON-RPC 2.0 request");
    }

    std::string id_raw = "null";
    (void)extract_raw_field(trimmed, "id", id_raw);
    if (trim_ws(id_raw).empty()) {
        id_raw = "null";
    }

    std::string method{};
    if (!extract_string_field(trimmed, "method", method) || method.empty()) {
        return format_jsonrpc_error(id_raw, kJsonRpcInvalidRequest, "missing required JSON-RPC method");
    }

    if (method == "initialize") {
        return format_jsonrpc_success(
            id_raw,
            "{\"protocolVersion\":\"2024-11-05\",\"capabilities\":{\"tools\":{}},"
            "\"serverInfo\":{\"name\":\"vj-mcp-unified-router\",\"version\":\"1.0.0\"}}"
        );
    }
    if (method == "ping") {
        return format_jsonrpc_success(id_raw, "{}");
    }
    if (method == "tools/list") {
        return format_jsonrpc_success(id_raw, format_tools_list_json());
    }

    if (method == "tools/call") {
        std::string params_raw{};
        if (!extract_raw_field(trimmed, "params", params_raw) || !is_valid_json_object_envelope(params_raw)) {
            return format_jsonrpc_error(id_raw, kJsonRpcInvalidParams, "tools/call requires params object");
        }

        std::string tool_name{};
        if (!extract_string_field(params_raw, "name", tool_name) || tool_name.empty()) {
            return format_jsonrpc_error(id_raw, kJsonRpcInvalidParams, "tools/call requires params.name");
        }

        std::string args_raw = "{}";
        if (!extract_raw_field(params_raw, "arguments", args_raw)) {
            args_raw = "{}";
        }
        return dispatch_tool_call(tool_name, args_raw, id_raw);
    }

    // Direct tool invocation shortcut (method == tool_name).
    if (is_core_tool(method) || is_extended_tool(method)) {
        std::string params_raw = "{}";
        if (!extract_raw_field(trimmed, "params", params_raw)) {
            params_raw = "{}";
        }
        return dispatch_tool_call(method, params_raw, id_raw);
    }

    return format_jsonrpc_error(id_raw, kJsonRpcMethodNotFound, "unknown method: " + method);
}

McpToolCallResult VjMcpUnifiedRouter::dispatch_core_tool(
    std::string_view tool_name,
    std::string_view args_json
) {
    if (tool_name == "boot")                return handle_boot(args_json);
    if (tool_name == "reset")               return handle_reset(args_json);
    if (tool_name == "step_frames")         return handle_step_frames(args_json);
    if (tool_name == "inject_pad")          return handle_inject_pad(args_json);
    if (tool_name == "framebuffer_info")    return handle_framebuffer_info();
    if (tool_name == "save_screenshot_bmp") return handle_save_screenshot_bmp(args_json);
    if (tool_name == "read_be_u32")         return handle_read_be_u32(args_json);
    if (tool_name == "write_be_u32")        return handle_write_be_u32(args_json);
    if (tool_name == "read_regs")           return handle_read_regs();
    if (tool_name == "gx_diag")             return handle_gx_diag();
    if (tool_name == "iso_info")            return handle_iso_info();
    if (tool_name == "list_fst")            return handle_list_fst(args_json);
    if (tool_name == "read_be_range")       return handle_read_be_range(args_json);
    if (tool_name == "l10n_diag")           return handle_l10n_diag();
    if (tool_name == "audio_diag")          return handle_audio_diag();
    if (tool_name == "runtime_diag")        return handle_runtime_diag();
    return make_error_result(kJsonRpcMethodNotFound, "unknown core tool");
}

McpToolCallResult VjMcpUnifiedRouter::handle_boot(std::string_view args_json) {
    std::string iso_path{};
    if (!extract_string_field(args_json, "iso_path", iso_path) || iso_path.empty()) {
        return make_error_result(kJsonRpcInvalidParams, "boot requires non-empty string field 'iso_path'");
    }
    std::string msg{};
    const bool ok = target_.mcp_boot(iso_path, msg);
    if (!ok) {
        return make_error_result(kJsonRpcInternalError, msg.empty() ? "boot failed" : msg);
    }
    return make_ok_result("{\"ok\":true,\"message\":\"" + json_escape(msg) + "\"}");
}

McpToolCallResult VjMcpUnifiedRouter::handle_reset(std::string_view /*args_json*/) {
    std::string msg{};
    const bool ok = target_.mcp_reset(msg);
    if (!ok) {
        return make_error_result(kJsonRpcInternalError, msg.empty() ? "reset failed" : msg);
    }
    return make_ok_result("{\"ok\":true,\"message\":\"" + json_escape(msg) + "\"}");
}

McpToolCallResult VjMcpUnifiedRouter::handle_step_frames(std::string_view args_json) {
    uint32_t count = 1u;
    uint32_t max_insns = 500000u;
    std::string raw_count{};
    if (extract_raw_field(args_json, "count", raw_count)) {
        if (!parse_u32_token(raw_count, count)) {
            return make_error_result(kJsonRpcInvalidParams, "step_frames 'count' must be unsigned integer");
        }
    }
    std::string raw_max{};
    if (extract_raw_field(args_json, "max_insns_per_frame", raw_max)) {
        if (!parse_u32_token(raw_max, max_insns)) {
            return make_error_result(kJsonRpcInvalidParams, "step_frames 'max_insns_per_frame' must be unsigned integer");
        }
    }

    std::string summary{};
    const uint32_t stepped = target_.mcp_step_frames(count, max_insns, summary);
    return make_ok_result(
        "{\"frames_stepped\":" + std::to_string(stepped) +
        ",\"summary\":\"" + json_escape(summary) + "\"}"
    );
}

McpToolCallResult VjMcpUnifiedRouter::handle_inject_pad(std::string_view args_json) {
    PadInjectState pad{};
    uint32_t u32_tmp = 0u;
    int32_t i32_tmp = 0;

    if (extract_u32_field(args_json, "port", u32_tmp)) {
        if (u32_tmp > 3u) {
            return make_error_result(kJsonRpcInvalidParams, "inject_pad 'port' must be 0..3");
        }
        pad.port = u32_tmp;
    }
    if (extract_u32_field(args_json, "buttons", u32_tmp)) {
        pad.buttons = static_cast<uint16_t>(u32_tmp & 0xFFFFu);
    }
    if (extract_i32_field(args_json, "stick_x", i32_tmp)) {
        pad.stick_x = static_cast<int8_t>(std::clamp(i32_tmp, -128, 127));
    }
    if (extract_i32_field(args_json, "stick_y", i32_tmp)) {
        pad.stick_y = static_cast<int8_t>(std::clamp(i32_tmp, -128, 127));
    }
    if (extract_i32_field(args_json, "cstick_x", i32_tmp)) {
        pad.cstick_x = static_cast<int8_t>(std::clamp(i32_tmp, -128, 127));
    }
    if (extract_i32_field(args_json, "cstick_y", i32_tmp)) {
        pad.cstick_y = static_cast<int8_t>(std::clamp(i32_tmp, -128, 127));
    }
    if (extract_u32_field(args_json, "trigger_l", u32_tmp)) {
        pad.trigger_l = static_cast<uint8_t>(std::min(u32_tmp, 255u));
    }
    if (extract_u32_field(args_json, "trigger_r", u32_tmp)) {
        pad.trigger_r = static_cast<uint8_t>(std::min(u32_tmp, 255u));
    }

    std::string msg{};
    if (!target_.mcp_inject_pad(pad, msg)) {
        return make_error_result(kJsonRpcInternalError, msg.empty() ? "inject_pad failed" : msg);
    }
    return make_ok_result("{\"ok\":true,\"port\":" + std::to_string(pad.port) +
                          ",\"buttons\":" + std::to_string(pad.buttons) +
                          ",\"message\":\"" + json_escape(msg) + "\"}");
}

McpToolCallResult VjMcpUnifiedRouter::handle_framebuffer_info() const {
    const FramebufferInfo fb = target_.mcp_framebuffer_info();
    std::string out = "{";
    out += "\"width\":" + std::to_string(fb.width);
    out += ",\"height\":" + std::to_string(fb.height);
    out += ",\"format\":\"" + json_escape(fb.format) + "\"";
    out += ",\"frame_count\":" + std::to_string(fb.frame_count);
    out += ",\"hash_fnv1a\":\"" + format_hex_u64(fb.hash_fnv1a) + "\"";
    out += ",\"has_pixels\":";
    out += fb.has_pixels ? "true" : "false";
    out += "}";
    return make_ok_result(std::move(out));
}

McpToolCallResult VjMcpUnifiedRouter::handle_save_screenshot_bmp(std::string_view args_json) const {
    std::string out_path{};
    if (!extract_string_field(args_json, "out_path", out_path) || out_path.empty()) {
        return make_error_result(kJsonRpcInvalidParams, "save_screenshot_bmp requires 'out_path'");
    }
    FramebufferInfo info{};
    std::string err{};
    if (!target_.mcp_save_screenshot_bmp(out_path, info, err)) {
        return make_error_result(kJsonRpcInternalError, err.empty() ? "save_screenshot_bmp failed" : err);
    }
    return make_ok_result(
        "{\"ok\":true,\"out_path\":\"" + json_escape(out_path) +
        "\",\"width\":" + std::to_string(info.width) +
        ",\"height\":" + std::to_string(info.height) +
        ",\"frame_count\":" + std::to_string(info.frame_count) + "}"
    );
}

McpToolCallResult VjMcpUnifiedRouter::handle_read_be_u32(std::string_view args_json) const {
    uint32_t vaddr = 0u;
    if (!extract_u32_field(args_json, "vaddr", vaddr)) {
        return make_error_result(kJsonRpcInvalidParams, "read_be_u32 requires unsigned 'vaddr'");
    }
    uint32_t val = 0u;
    std::string err{};
    if (!target_.mcp_read_be_u32(vaddr, val, err)) {
        return make_error_result(kJsonRpcInternalError, err.empty() ? "read_be_u32 failed" : err);
    }
    return make_ok_result(
        "{\"vaddr\":\"" + format_hex_u32(vaddr) +
        "\",\"value\":" + std::to_string(val) +
        ",\"hex\":\"" + format_hex_u32(val) + "\"}"
    );
}

McpToolCallResult VjMcpUnifiedRouter::handle_write_be_u32(std::string_view args_json) {
    uint32_t vaddr = 0u;
    uint32_t val = 0u;
    if (!extract_u32_field(args_json, "vaddr", vaddr) || !extract_u32_field(args_json, "val", val)) {
        return make_error_result(kJsonRpcInvalidParams, "write_be_u32 requires unsigned 'vaddr' and 'val'");
    }
    std::string err{};
    if (!target_.mcp_write_be_u32(vaddr, val, err)) {
        return make_error_result(kJsonRpcInternalError, err.empty() ? "write_be_u32 failed" : err);
    }
    return make_ok_result(
        "{\"ok\":true,\"vaddr\":\"" + format_hex_u32(vaddr) +
        "\",\"val\":\"" + format_hex_u32(val) + "\"}"
    );
}

McpToolCallResult VjMcpUnifiedRouter::handle_read_regs() const {
    const RegSnapshot r = target_.mcp_read_regs();
    std::string out = "{";
    out += "\"pc\":\"" + format_hex_u32(r.pc) + "\"";
    out += ",\"lr\":\"" + format_hex_u32(r.lr) + "\"";
    out += ",\"ctr\":\"" + format_hex_u32(r.ctr) + "\"";
    out += ",\"xer\":\"" + format_hex_u32(r.xer) + "\"";
    out += ",\"msr\":\"" + format_hex_u32(r.msr) + "\"";
    out += ",\"cr\":\"" + format_hex_u32(r.cr) + "\"";
    out += ",\"tb_ticks\":" + std::to_string(r.tb_ticks);
    out += ",\"insn_count\":" + std::to_string(r.insn_count);
    out += ",\"frame_count\":" + std::to_string(r.frame_count);
    out += ",\"gpr\":[";
    for (size_t i = 0u; i < 32u; ++i) {
        if (i > 0u) {
            out += ",";
        }
        out += "\"" + format_hex_u32(r.r[i]) + "\"";
    }
    out += "]}";
    return make_ok_result(std::move(out));
}

McpToolCallResult VjMcpUnifiedRouter::handle_gx_diag() const {
    const GxDiagInfo g = target_.mcp_gx_diag();
    std::string out = "{";
    out += "\"fifo_bytes\":" + std::to_string(g.fifo_bytes);
    out += ",\"fifo_writes\":" + std::to_string(g.fifo_writes);
    out += ",\"frame_count\":" + std::to_string(g.frame_count);
    out += ",\"aspect_mode\":" + std::to_string(g.aspect_mode);
    out += ",\"target_aspect\":" + format_float(g.target_aspect);
    out += ",\"ortho_left\":" + format_float(g.ortho_left);
    out += ",\"ortho_right\":" + format_float(g.ortho_right);
    out += ",\"ortho_top\":" + format_float(g.ortho_top);
    out += ",\"ortho_bottom\":" + format_float(g.ortho_bottom);
    out += ",\"overlay_text_count\":" + std::to_string(g.overlay_text_count);
    out += "}";
    return make_ok_result(std::move(out));
}

McpToolCallResult VjMcpUnifiedRouter::handle_iso_info() const {
    const IsoInfo info = target_.mcp_iso_info();
    std::string out = "{";
    out += "\"loaded\":";
    out += info.loaded ? "true" : "false";
    out += ",\"path\":\"" + json_escape(info.path) + "\"";
    out += ",\"game_id\":\"" + json_escape(info.game_id) + "\"";
    out += ",\"title\":\"" + json_escape(info.title) + "\"";
    out += ",\"revision\":" + std::to_string(static_cast<uint32_t>(info.revision));
    out += ",\"dol_offset\":" + std::to_string(info.dol_offset);
    out += ",\"entry_point\":\"" + format_hex_u32(info.entry_point) + "\"";
    out += ",\"fst_file_count\":" + std::to_string(info.fst_file_count);
    out += "}";
    return make_ok_result(std::move(out));
}

McpToolCallResult VjMcpUnifiedRouter::handle_list_fst(std::string_view args_json) const {
    std::string filter{};
    (void)extract_string_field(args_json, "filter", filter);

    uint32_t limit = 64u;
    std::string raw_limit{};
    if (extract_raw_field(args_json, "limit", raw_limit)) {
        if (!parse_u32_token(raw_limit, limit)) {
            return make_error_result(kJsonRpcInvalidParams, "list_fst 'limit' must be unsigned integer");
        }
    }

    const std::vector<std::string> entries = target_.mcp_list_fst(filter, static_cast<size_t>(limit));
    std::string out = "{\"count\":" + std::to_string(entries.size()) + ",\"entries\":[";
    for (size_t i = 0u; i < entries.size(); ++i) {
        if (i > 0u) {
            out += ",";
        }
        out += "\"" + json_escape(entries[i]) + "\"";
    }
    out += "]}";
    return make_ok_result(std::move(out));
}

McpToolCallResult VjMcpUnifiedRouter::handle_read_be_range(std::string_view args_json) const {
    uint32_t vaddr = 0u;
    uint32_t length = 0u;
    if (!extract_u32_field(args_json, "vaddr", vaddr) || !extract_u32_field(args_json, "length", length)) {
        return make_error_result(kJsonRpcInvalidParams, "read_be_range requires unsigned 'vaddr' and 'length'");
    }
    if (length == 0u || length > McpStdioServer::kMaxReadRangeBytes) {
        return make_error_result(kJsonRpcInvalidParams, "read_be_range 'length' must be in 1..256");
    }

    std::vector<uint8_t> bytes{};
    std::string err{};
    if (!target_.mcp_read_be_range(vaddr, length, bytes, err)) {
        return make_error_result(kJsonRpcInternalError, err.empty() ? "read_be_range failed" : err);
    }

    std::string hex_str;
    hex_str.reserve(bytes.size() * 2u);
    static constexpr char kHex[] = "0123456789ABCDEF";
    for (const uint8_t b : bytes) {
        hex_str.push_back(kHex[(b >> 4u) & 0x0Fu]);
        hex_str.push_back(kHex[b & 0x0Fu]);
    }
    return make_ok_result(
        "{\"vaddr\":\"" + format_hex_u32(vaddr) +
        "\",\"length\":" + std::to_string(bytes.size()) +
        ",\"hex\":\"" + hex_str + "\"}"
    );
}

McpToolCallResult VjMcpUnifiedRouter::handle_l10n_diag() const {
    const L10nDiagInfo l = target_.mcp_l10n_diag();
    std::string out = "{";
    out += "\"overlay_enabled\":";
    out += l.overlay_enabled ? "true" : "false";
    out += ",\"active_locale\":\"" + json_escape(l.active_locale) + "\"";
    out += ",\"overlay_text_count\":" + std::to_string(l.overlay_text_count);
    out += ",\"dictionary_entries\":" + std::to_string(l.dictionary_entries);
    out += ",\"frame_count\":" + std::to_string(l.frame_count);
    out += "}";
    return make_ok_result(std::move(out));
}

McpToolCallResult VjMcpUnifiedRouter::handle_audio_diag() const {
    const AudioDiagInfo a = target_.mcp_audio_diag();
    std::string out = "{";
    out += "\"sample_rate_hz\":" + std::to_string(a.sample_rate_hz);
    out += ",\"active_voices\":" + std::to_string(a.active_voices);
    out += ",\"mixed_frames\":" + std::to_string(a.mixed_frames);
    out += ",\"muted\":";
    out += a.muted ? "true" : "false";
    out += ",\"master_volume\":" + format_float(a.master_volume);
    out += "}";
    return make_ok_result(std::move(out));
}

McpToolCallResult VjMcpUnifiedRouter::handle_runtime_diag() const {
    const RuntimeDiagInfo rt = target_.mcp_runtime_diag();
    std::string out = "{";
    out += "\"pc\":\"" + format_hex_u32(rt.pc) + "\"";
    out += ",\"frame_count\":" + std::to_string(rt.frame_count);
    out += ",\"insn_count\":" + std::to_string(rt.insn_count);
    out += ",\"active_thread_count\":" + std::to_string(rt.active_thread_count);
    out += ",\"arena_lo\":\"" + format_hex_u32(rt.arena_lo) + "\"";
    out += ",\"arena_hi\":\"" + format_hex_u32(rt.arena_hi) + "\"";
    out += ",\"free_arena_bytes\":" + std::to_string(rt.free_arena_bytes);
    out += ",\"pending_dvd_callbacks\":" + std::to_string(rt.pending_dvd_callbacks);
    out += ",\"submitted_gx_draw_batches\":" + std::to_string(rt.submitted_gx_draw_batches);
    out += ",\"vfx_mode_flags\":" + std::to_string(rt.vfx_mode_flags);
    out += ",\"vfx_slow_active\":";
    out += rt.vfx_slow_active ? "true" : "false";
    out += ",\"vfx_mach_speed_active\":";
    out += rt.vfx_mach_speed_active ? "true" : "false";
    out += ",\"vfx_zoom_active\":";
    out += rt.vfx_zoom_active ? "true" : "false";
    out += ",\"threads\":[";
    for (size_t i = 0u; i < rt.threads.size(); ++i) {
        if (i > 0u) {
            out += ",";
        }
        const OsThreadDiagEntry& t = rt.threads[i];
        out += "{\"thread_va\":\"" + format_hex_u32(t.thread_va) + "\"";
        out += ",\"priority\":" + std::to_string(t.priority);
        out += ",\"state\":\"" + json_escape(t.state) + "\"";
        out += ",\"pc\":\"" + format_hex_u32(t.pc) + "\"";
        out += ",\"stack_ptr\":\"" + format_hex_u32(t.stack_ptr) + "\"}";
    }
    out += "]}";
    return make_ok_result(std::move(out));
}

std::string VjMcpUnifiedRouter::json_escape(std::string_view raw) {
    std::string escaped;
    escaped.reserve(raw.size() + 8u);
    for (const char ch : raw) {
        switch (ch) {
            case '\"': escaped += "\\\""; break;
            case '\\': escaped += "\\\\"; break;
            case '\b': escaped += "\\b"; break;
            case '\f': escaped += "\\f"; break;
            case '\n': escaped += "\\n"; break;
            case '\r': escaped += "\\r"; break;
            case '\t': escaped += "\\t"; break;
            default: {
                const unsigned char uch = static_cast<unsigned char>(ch);
                if (uch < 0x20u) {
                    char buf[8]{};
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(uch));
                    escaped += buf;
                } else {
                    escaped.push_back(ch);
                }
                break;
            }
        }
    }
    return escaped;
}

std::string VjMcpUnifiedRouter::format_hex_u32(uint32_t val) {
    char buf[16]{};
    std::snprintf(buf, sizeof(buf), "0x%08X", val);
    return std::string(buf);
}

std::string VjMcpUnifiedRouter::format_hex_u64(uint64_t val) {
    char buf[24]{};
    std::snprintf(buf, sizeof(buf), "0x%016llX", static_cast<unsigned long long>(val));
    return std::string(buf);
}

std::string VjMcpUnifiedRouter::format_float(float val) {
    if (!std::isfinite(val)) {
        return "0.0";
    }
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%.4f", static_cast<double>(val));
    return std::string(buf);
}

std::string VjMcpUnifiedRouter::format_jsonrpc_success(
    std::string_view id_raw,
    std::string_view result_json
) {
    return "{\"jsonrpc\":\"2.0\",\"id\":" + std::string(id_raw) +
           ",\"result\":" + std::string(result_json) + "}";
}

std::string VjMcpUnifiedRouter::format_jsonrpc_error(
    std::string_view id_raw,
    int32_t code,
    std::string_view message
) {
    return "{\"jsonrpc\":\"2.0\",\"id\":" + std::string(id_raw) +
           ",\"error\":{\"code\":" + std::to_string(code) +
           ",\"message\":\"" + json_escape(message) + "\"}}";
}

bool VjMcpUnifiedRouter::is_valid_json_object_envelope(std::string_view json) noexcept {
    json = trim_ws(json);
    if (json.size() < 2u || json.front() != '{' || json.back() != '}') {
        return false;
    }
    int depth = 0;
    bool in_str = false;
    bool escape = false;
    for (size_t i = 0u; i < json.size(); ++i) {
        const char ch = json[i];
        if (in_str) {
            if (escape) {
                escape = false;
            } else if (ch == '\\') {
                escape = true;
            } else if (ch == '"') {
                in_str = false;
            }
            continue;
        }
        if (ch == '"') {
            in_str = true;
        } else if (ch == '{' || ch == '[') {
            ++depth;
        } else if (ch == '}' || ch == ']') {
            --depth;
            if (depth < 0) {
                return false;
            }
            if (depth == 0 && i + 1u < json.size()) {
                return false;
            }
        }
    }
    return !in_str && depth == 0;
}

bool VjMcpUnifiedRouter::extract_raw_field(
    std::string_view json,
    std::string_view key,
    std::string& out_raw
) {
    json = trim_ws(json);
    if (json.size() < 2u || json.front() != '{' || json.back() != '}') {
        return false;
    }

    size_t i = 1u;
    const size_t n = json.size() - 1u;

    while (i < n) {
        while (i < n && (std::isspace(static_cast<unsigned char>(json[i])) != 0 || json[i] == ',')) {
            ++i;
        }
        if (i >= n || json[i] != '"') {
            return false;
        }
        ++i;
        std::string cur_key;
        while (i < n && json[i] != '"') {
            if (json[i] == '\\' && i + 1u < n) {
                ++i;
            }
            cur_key.push_back(json[i]);
            ++i;
        }
        if (i >= n || json[i] != '"') {
            return false;
        }
        ++i;

        while (i < n && std::isspace(static_cast<unsigned char>(json[i])) != 0) {
            ++i;
        }
        if (i >= n || json[i] != ':') {
            return false;
        }
        ++i;
        while (i < n && std::isspace(static_cast<unsigned char>(json[i])) != 0) {
            ++i;
        }
        if (i >= n) {
            return false;
        }

        const size_t val_start = i;
        if (json[i] == '"') {
            ++i;
            while (i < n) {
                if (json[i] == '\\' && i + 1u < n) {
                    i += 2u;
                    continue;
                }
                if (json[i] == '"') {
                    ++i;
                    break;
                }
                ++i;
            }
        } else if (json[i] == '{' || json[i] == '[') {
            int depth = 0;
            bool in_str = false;
            bool esc = false;
            while (i < n) {
                const char c = json[i];
                if (in_str) {
                    if (esc) {
                        esc = false;
                    } else if (c == '\\') {
                        esc = true;
                    } else if (c == '"') {
                        in_str = false;
                    }
                } else {
                    if (c == '"') {
                        in_str = true;
                    } else if (c == '{' || c == '[') {
                        ++depth;
                    } else if (c == '}' || c == ']') {
                        --depth;
                        if (depth == 0) {
                            ++i;
                            break;
                        }
                    }
                }
                ++i;
            }
        } else {
            while (i < n && json[i] != ',' && json[i] != '}') {
                ++i;
            }
        }

        const std::string_view val_sv = trim_ws(json.substr(val_start, i - val_start));
        if (cur_key == key) {
            out_raw = std::string(val_sv);
            return true;
        }
    }
    return false;
}

bool VjMcpUnifiedRouter::extract_string_field(
    std::string_view json,
    std::string_view key,
    std::string& out_str
) {
    std::string raw{};
    if (!extract_raw_field(json, key, raw)) {
        return false;
    }
    if (raw.size() < 2u || raw.front() != '"' || raw.back() != '"') {
        return false;
    }

    std::string unescaped;
    unescaped.reserve(raw.size() - 2u);
    for (size_t i = 1u; i + 1u < raw.size(); ++i) {
        if (raw[i] == '\\' && i + 2u < raw.size()) {
            ++i;
            switch (raw[i]) {
                case '"':  unescaped.push_back('"'); break;
                case '\\': unescaped.push_back('\\'); break;
                case 'n':  unescaped.push_back('\n'); break;
                case 'r':  unescaped.push_back('\r'); break;
                case 't':  unescaped.push_back('\t'); break;
                default:   unescaped.push_back(raw[i]); break;
            }
        } else {
            unescaped.push_back(raw[i]);
        }
    }
    out_str = std::move(unescaped);
    return true;
}

bool VjMcpUnifiedRouter::extract_u32_field(
    std::string_view json,
    std::string_view key,
    uint32_t& out_val
) {
    std::string raw{};
    if (!extract_raw_field(json, key, raw)) {
        return false;
    }
    return parse_u32_token(raw, out_val);
}

bool VjMcpUnifiedRouter::extract_i32_field(
    std::string_view json,
    std::string_view key,
    int32_t& out_val
) {
    std::string raw{};
    if (!extract_raw_field(json, key, raw)) {
        return false;
    }
    return parse_i32_token(raw, out_val);
}

} // namespace vj::mcp

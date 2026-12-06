#include "vj_mcp_extended_dispatcher.hpp"

#include <cctype>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <utility>

namespace vj::mcp {

VjMcpExtendedDispatcher::VjMcpExtendedDispatcher(McpExtendedContext ctx)
    : ctx_(std::move(ctx)),
      schemas_(build_schemas()) {}

void VjMcpExtendedDispatcher::set_context(McpExtendedContext ctx) {
    ctx_ = std::move(ctx);
}

std::vector<McpToolSchema> VjMcpExtendedDispatcher::build_schemas() {
    return {
        McpToolSchema{
            "mem_watch_add",
            "Registers a MEM1 read/write watchpoint on a guest virtual address range.",
            R"({"type":"object","required":["vaddr"],"properties":{"vaddr":{"type":["integer","string"]},"size_bytes":{"type":"integer","default":4},"access":{"type":"string","enum":["read","write","readwrite"],"default":"write"},"label":{"type":"string","default":""},"only_on_value_change":{"type":"boolean","default":false}}})"
        },
        McpToolSchema{
            "mem_watch_list",
            "Lists all registered MEM1 watchpoints and their hit counts.",
            R"({"type":"object","properties":{}})"
        },
        McpToolSchema{
            "mem_watch_diff",
            "Diffs two named MEM1 snapshots or compares a snapshot against live MEM1 memory.",
            R"({"type":"object","required":["before_name"],"properties":{"before_name":{"type":"string"},"after_name":{"type":"string"},"max_entries":{"type":"integer","default":64}}})"
        },
        McpToolSchema{
            "gx_inspect_frame",
            "Returns the latest captured GX frame draw-call report or summary.",
            R"({"type":"object","properties":{"summary_only":{"type":"boolean","default":false},"max_draws":{"type":"integer","default":128},"max_anomalies":{"type":"integer","default":64}}})"
        },
        McpToolSchema{
            "perf_summary",
            "Returns P50/P95/P99 frame-time, PPC MIPS, GX, DVD, and AX telemetry summary.",
            R"({"type":"object","properties":{}})"
        },
        McpToolSchema{
            "tas_replay_status",
            "Returns deterministic .vjrec TAS replay progress and frame cursor status.",
            R"({"type":"object","properties":{}})"
        },
    };
}

std::string VjMcpExtendedDispatcher::json_escape(std::string_view raw) {
    std::string out;
    out.reserve(raw.size() + 8u);
    for (char c : raw) {
        switch (c) {
            case '\\': out.append("\\\\"); break;
            case '"':  out.append("\\\""); break;
            case '\n': out.append("\\n");  break;
            case '\r': out.append("\\r");  break;
            case '\t': out.append("\\t");  break;
            default:   out.push_back(c);   break;
        }
    }
    return out;
}

std::string VjMcpExtendedDispatcher::format_hex_u32(uint32_t val) {
    char buf[16]{};
    std::snprintf(buf, sizeof(buf), "0x%08X", val);
    return std::string(buf);
}

std::string VjMcpExtendedDispatcher::format_jsonrpc_success(
    std::string_view id_raw,
    std::string_view result_json
) {
    const std::string_view eff_id = id_raw.empty() ? std::string_view("null") : id_raw;
    std::string out;
    out.reserve(eff_id.size() + result_json.size() + 40u);
    out += "{\"jsonrpc\":\"2.0\",\"id\":";
    out.append(eff_id);
    out += ",\"result\":";
    out.append(result_json);
    out += "}";
    return out;
}

std::string VjMcpExtendedDispatcher::format_jsonrpc_error(
    std::string_view id_raw,
    int32_t code,
    std::string_view message
) {
    const std::string_view eff_id = id_raw.empty() ? std::string_view("null") : id_raw;
    char code_buf[24]{};
    std::snprintf(code_buf, sizeof(code_buf), "%d", code);
    std::string out;
    out.reserve(eff_id.size() + message.size() + 80u);
    out += "{\"jsonrpc\":\"2.0\",\"id\":";
    out.append(eff_id);
    out += ",\"error\":{\"code\":";
    out += code_buf;
    out += ",\"message\":\"";
    out += json_escape(message);
    out += "\"}}";
    return out;
}

bool VjMcpExtendedDispatcher::extract_raw_field(
    std::string_view json,
    std::string_view key,
    std::string& out_raw
) {
    const std::string quoted_key = "\"" + std::string(key) + "\"";
    size_t search_pos = 0u;
    while (search_pos < json.size()) {
        const size_t kpos = json.find(quoted_key, search_pos);
        if (kpos == std::string_view::npos) {
            return false;
        }
        size_t pos = kpos + quoted_key.size();
        while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos])) != 0) {
            ++pos;
        }
        if (pos >= json.size() || json[pos] != ':') {
            search_pos = kpos + quoted_key.size();
            continue;
        }
        ++pos;
        while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos])) != 0) {
            ++pos;
        }
        if (pos >= json.size()) {
            return false;
        }

        const char first = json[pos];
        if (first == '"') {
            size_t end = pos + 1u;
            while (end < json.size()) {
                if (json[end] == '\\' && end + 1u < json.size()) {
                    end += 2u;
                    continue;
                }
                if (json[end] == '"') {
                    out_raw = std::string(json.substr(pos, end - pos + 1u));
                    return true;
                }
                ++end;
            }
            return false;
        }
        if (first == '{' || first == '[') {
            const char open_ch = first;
            const char close_ch = (first == '{') ? '}' : ']';
            int depth = 0;
            bool in_str = false;
            size_t end = pos;
            while (end < json.size()) {
                const char c = json[end];
                if (in_str) {
                    if (c == '\\' && end + 1u < json.size()) {
                        end += 2u;
                        continue;
                    }
                    if (c == '"') {
                        in_str = false;
                    }
                } else {
                    if (c == '"') {
                        in_str = true;
                    } else if (c == open_ch) {
                        ++depth;
                    } else if (c == close_ch) {
                        --depth;
                        if (depth == 0) {
                            out_raw = std::string(json.substr(pos, end - pos + 1u));
                            return true;
                        }
                    }
                }
                ++end;
            }
            return false;
        }

        size_t end = pos;
        while (end < json.size() && json[end] != ',' && json[end] != '}' && json[end] != ']' &&
               std::isspace(static_cast<unsigned char>(json[end])) == 0) {
            ++end;
        }
        out_raw = std::string(json.substr(pos, end - pos));
        return !out_raw.empty();
    }
    return false;
}

bool VjMcpExtendedDispatcher::extract_string_field(
    std::string_view json,
    std::string_view key,
    std::string& out_str
) {
    std::string raw;
    if (!extract_raw_field(json, key, raw) || raw.size() < 2u || raw.front() != '"' || raw.back() != '"') {
        return false;
    }
    std::string decoded;
    decoded.reserve(raw.size() - 2u);
    for (size_t i = 1u; i + 1u < raw.size(); ++i) {
        if (raw[i] == '\\' && i + 2u < raw.size()) {
            const char esc = raw[i + 1u];
            switch (esc) {
                case '\\': decoded.push_back('\\'); break;
                case '"':  decoded.push_back('"');  break;
                case 'n':  decoded.push_back('\n'); break;
                case 'r':  decoded.push_back('\r'); break;
                case 't':  decoded.push_back('\t'); break;
                default:   decoded.push_back(esc);  break;
            }
            ++i;
            continue;
        }
        decoded.push_back(raw[i]);
    }
    out_str = std::move(decoded);
    return true;
}

bool VjMcpExtendedDispatcher::extract_u32_field(
    std::string_view json,
    std::string_view key,
    uint32_t& out_val
) {
    std::string raw;
    if (!extract_raw_field(json, key, raw) || raw.empty()) {
        return false;
    }
    std::string_view sv = raw;
    if (sv.size() >= 2u && sv.front() == '"' && sv.back() == '"') {
        sv = sv.substr(1u, sv.size() - 2u);
    }
    if (sv.empty()) {
        return false;
    }

    int base = 10;
    if (sv.size() > 2u && sv[0] == '0' && (sv[1] == 'x' || sv[1] == 'X')) {
        sv = sv.substr(2u);
        base = 16;
    }

    uint32_t parsed = 0u;
    const auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), parsed, base);
    if (ec != std::errc{} || ptr != sv.data() + sv.size()) {
        return false;
    }
    out_val = parsed;
    return true;
}

bool VjMcpExtendedDispatcher::extract_bool_field(
    std::string_view json,
    std::string_view key,
    bool& out_val
) {
    std::string raw;
    if (!extract_raw_field(json, key, raw)) {
        return false;
    }
    if (raw == "true") {
        out_val = true;
        return true;
    }
    if (raw == "false") {
        out_val = false;
        return true;
    }
    return false;
}

std::string VjMcpExtendedDispatcher::format_tools_list_json() const {
    std::string out = "{\"tools\":[";
    for (size_t i = 0u; i < schemas_.size(); ++i) {
        if (i > 0u) {
            out.push_back(',');
        }
        const McpToolSchema& s = schemas_[i];
        out += "{\"name\":\"" + json_escape(s.name) + "\",";
        out += "\"description\":\"" + json_escape(s.description) + "\",";
        out += "\"inputSchema\":" + s.input_schema_json + "}";
    }
    out += "]}";
    return out;
}

McpToolCallResult VjMcpExtendedDispatcher::handle_mem_watch_add(std::string_view args_json) {
    McpToolCallResult res{};
    if (ctx_.mem_watch == nullptr) {
        res.error_code = kJsonRpcInternalError;
        res.error_message = "Memory watch subsystem is not attached.";
        return res;
    }

    uint32_t vaddr = 0u;
    if (!extract_u32_field(args_json, "vaddr", vaddr)) {
        res.error_code = kJsonRpcInvalidParams;
        res.error_message = "Missing or invalid required parameter: vaddr";
        return res;
    }

    uint32_t size_bytes = 4u;
    (void)extract_u32_field(args_json, "size_bytes", size_bytes);

    WatchAccessKind access = WatchAccessKind::Write;
    std::string access_str;
    if (extract_string_field(args_json, "access", access_str)) {
        if (access_str == "read") {
            access = WatchAccessKind::Read;
        } else if (access_str == "readwrite") {
            access = WatchAccessKind::ReadWrite;
        } else if (access_str == "write") {
            access = WatchAccessKind::Write;
        } else {
            res.error_code = kJsonRpcInvalidParams;
            res.error_message = "Invalid access mode; expected read, write, or readwrite.";
            return res;
        }
    }

    std::string label;
    (void)extract_string_field(args_json, "label", label);

    bool only_on_change = false;
    (void)extract_bool_field(args_json, "only_on_value_change", only_on_change);

    std::string err;
    const uint32_t id = ctx_.mem_watch->add_watchpoint(
        vaddr,
        size_bytes,
        access,
        label,
        err,
        only_on_change
    );
    if (id == 0u) {
        res.error_code = kJsonRpcInvalidParams;
        res.error_message = err.empty() ? std::string("Failed to register watchpoint.") : err;
        return res;
    }

    char buf[128]{};
    std::snprintf(buf, sizeof(buf), "{\"ok\":true,\"watchpoint_id\":%u,\"vaddr\":\"%s\",\"size_bytes\":%u",
                  id, format_hex_u32(vaddr).c_str(), size_bytes);
    res.ok = true;
    res.result_json = std::string(buf) + ",\"label\":\"" + json_escape(label) + "\"}";
    return res;
}

McpToolCallResult VjMcpExtendedDispatcher::handle_mem_watch_list(std::string_view) const {
    McpToolCallResult res{};
    if (ctx_.mem_watch == nullptr) {
        res.error_code = kJsonRpcInternalError;
        res.error_message = "Memory watch subsystem is not attached.";
        return res;
    }

    const auto& wps = ctx_.mem_watch->watchpoints();
    char hdr[64]{};
    std::snprintf(hdr, sizeof(hdr), "{\"count\":%zu,\"watchpoints\":[", wps.size());
    std::string out(hdr);

    for (size_t i = 0u; i < wps.size(); ++i) {
        if (i > 0u) {
            out.push_back(',');
        }
        const WatchpointEntry& w = wps[i];
        const char* access_name =
            (w.access == WatchAccessKind::Read) ? "read" :
            (w.access == WatchAccessKind::ReadWrite) ? "readwrite" : "write";
        char item[192]{};
        std::snprintf(
            item,
            sizeof(item),
            "{\"id\":%u,\"vaddr\":\"%s\",\"size_bytes\":%u,\"access\":\"%s\",\"enabled\":%s,\"hit_count\":%llu,\"label\":\"",
            w.id,
            format_hex_u32(w.vaddr).c_str(),
            w.size_bytes,
            access_name,
            w.enabled ? "true" : "false",
            static_cast<unsigned long long>(w.hit_count)
        );
        out += item;
        out += json_escape(w.label);
        out += "\"}";
    }
    out += "]}";

    res.ok = true;
    res.result_json = std::move(out);
    return res;
}

McpToolCallResult VjMcpExtendedDispatcher::handle_mem_watch_diff(std::string_view args_json) const {
    McpToolCallResult res{};
    if (ctx_.mem_watch == nullptr) {
        res.error_code = kJsonRpcInternalError;
        res.error_message = "Memory watch subsystem is not attached.";
        return res;
    }

    std::string before_name;
    if (!extract_string_field(args_json, "before_name", before_name) || before_name.empty()) {
        res.error_code = kJsonRpcInvalidParams;
        res.error_message = "Missing required parameter: before_name";
        return res;
    }

    std::string after_name;
    const bool has_after = extract_string_field(args_json, "after_name", after_name) && !after_name.empty();

    uint32_t max_entries = 64u;
    (void)extract_u32_field(args_json, "max_entries", max_entries);

    RangeDiffResult diff{};
    std::string err;
    bool ok = false;
    if (has_after) {
        ok = ctx_.mem_watch->diff_snapshots(before_name, after_name, diff, err);
    } else if (ctx_.mem_reader) {
        ok = ctx_.mem_watch->diff_snapshot_against_live(before_name, ctx_.mem_reader, diff, err);
    } else {
        res.error_code = kJsonRpcInvalidParams;
        res.error_message = "Missing after_name and no live mem_reader is attached.";
        return res;
    }

    if (!ok) {
        res.error_code = kJsonRpcInvalidParams;
        res.error_message = err.empty() ? std::string("Snapshot diff failed.") : err;
        return res;
    }

    res.ok = true;
    res.result_json = VjMcpMemoryWatch::format_diff_json(diff, max_entries);
    return res;
}

McpToolCallResult VjMcpExtendedDispatcher::handle_gx_inspect_frame(std::string_view args_json) const {
    McpToolCallResult res{};
    if (ctx_.gx_inspector == nullptr) {
        res.error_code = kJsonRpcInternalError;
        res.error_message = "GX inspector subsystem is not attached.";
        return res;
    }

    bool summary_only = false;
    (void)extract_bool_field(args_json, "summary_only", summary_only);

    uint32_t max_draws = 128u;
    uint32_t max_anomalies = 64u;
    (void)extract_u32_field(args_json, "max_draws", max_draws);
    (void)extract_u32_field(args_json, "max_anomalies", max_anomalies);

    const GxFrameCapture* frame = ctx_.gx_inspector->last_completed_frame();
    if (frame == nullptr && ctx_.gx_inspector->frame_in_progress()) {
        frame = &ctx_.gx_inspector->active_frame();
    }

    if (frame == nullptr) {
        res.ok = true;
        res.result_json = "{\"has_frame\":false,\"message\":\"No GX frame captured yet\"}";
        return res;
    }

    res.ok = true;
    res.result_json = summary_only
                          ? VjMcpGxInspector::export_summary_json(*frame)
                          : VjMcpGxInspector::export_frame_json(*frame, max_draws, max_anomalies);
    return res;
}

McpToolCallResult VjMcpExtendedDispatcher::handle_perf_summary(std::string_view) const {
    McpToolCallResult res{};
    if (ctx_.perf_telemetry == nullptr) {
        res.error_code = kJsonRpcInternalError;
        res.error_message = "Perf telemetry subsystem is not attached.";
        return res;
    }

    res.ok = true;
    res.result_json = vj::runtime::VjPerfTelemetry::format_summary_json(ctx_.perf_telemetry->summarize());
    return res;
}

McpToolCallResult VjMcpExtendedDispatcher::handle_tas_replay_status(std::string_view) const {
    McpToolCallResult res{};
    if (ctx_.tas_player == nullptr) {
        res.error_code = kJsonRpcInternalError;
        res.error_message = "TAS replay subsystem is not attached.";
        return res;
    }

    const uint32_t cur = ctx_.tas_player->current_frame();
    const uint32_t total = ctx_.tas_player->total_frames();
    const bool finished = ctx_.tas_player->is_finished();
    const bool loaded = (total > 0u);
    const double progress = (total > 0u) ? (static_cast<double>(cur) / static_cast<double>(total)) : 0.0;

    char buf[192]{};
    std::snprintf(
        buf,
        sizeof(buf),
        "{\"loaded\":%s,\"current_frame\":%u,\"total_frames\":%u,\"is_finished\":%s,\"progress_ratio\":%.4f}",
        loaded ? "true" : "false",
        cur,
        total,
        finished ? "true" : "false",
        progress
    );
    res.ok = true;
    res.result_json = buf;
    return res;
}

McpToolCallResult VjMcpExtendedDispatcher::call_tool(
    std::string_view tool_name,
    std::string_view arguments_json
) {
    if (tool_name == "mem_watch_add") {
        return handle_mem_watch_add(arguments_json);
    }
    if (tool_name == "mem_watch_list") {
        return handle_mem_watch_list(arguments_json);
    }
    if (tool_name == "mem_watch_diff") {
        return handle_mem_watch_diff(arguments_json);
    }
    if (tool_name == "gx_inspect_frame") {
        return handle_gx_inspect_frame(arguments_json);
    }
    if (tool_name == "perf_summary") {
        return handle_perf_summary(arguments_json);
    }
    if (tool_name == "tas_replay_status") {
        return handle_tas_replay_status(arguments_json);
    }

    McpToolCallResult err{};
    err.ok = false;
    err.error_code = kJsonRpcMethodNotFound;
    err.error_message = "Unknown MCP extended tool: " + std::string(tool_name);
    return err;
}

std::string VjMcpExtendedDispatcher::handle_jsonrpc_request(std::string_view request_json) {
    std::string id_raw = "null";
    (void)extract_raw_field(request_json, "id", id_raw);

    std::string method;
    if (!extract_string_field(request_json, "method", method) || method.empty()) {
        return format_jsonrpc_error(id_raw, kJsonRpcInvalidRequest, "Missing JSON-RPC method field.");
    }

    if (method == "tools/list") {
        return format_jsonrpc_success(id_raw, format_tools_list_json());
    }

    std::string params_raw = "{}";
    (void)extract_raw_field(request_json, "params", params_raw);

    if (method == "tools/call") {
        std::string tool_name;
        if (!extract_string_field(params_raw, "name", tool_name) || tool_name.empty()) {
            return format_jsonrpc_error(id_raw, kJsonRpcInvalidParams, "Missing params.name in tools/call.");
        }
        std::string args_raw = "{}";
        (void)extract_raw_field(params_raw, "arguments", args_raw);

        const McpToolCallResult res = call_tool(tool_name, args_raw);
        if (!res.ok) {
            return format_jsonrpc_error(id_raw, res.error_code, res.error_message);
        }
        return format_jsonrpc_success(id_raw, res.result_json);
    }

    // Direct method dispatch fallback (e.g., method == "perf_summary")
    const McpToolCallResult res = call_tool(method, params_raw);
    if (!res.ok) {
        return format_jsonrpc_error(id_raw, res.error_code, res.error_message);
    }
    return format_jsonrpc_success(id_raw, res.result_json);
}

} // namespace vj::mcp

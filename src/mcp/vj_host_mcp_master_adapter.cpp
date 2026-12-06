#include "mcp/vj_host_mcp_master_adapter.hpp"

#include <cctype>
#include <sstream>

namespace vj::mcp {

StructInspReadFn VjHostMcpMasterAdapter::make_target_reader(IMcpDebugTarget& target) {
    return [&target](uint32_t vaddr, uint32_t length, std::vector<uint8_t>& out_bytes) -> bool {
        std::string err;
        return target.mcp_read_be_range(vaddr, length, out_bytes, err);
    };
}

VjHostMcpMasterAdapter::VjHostMcpMasterAdapter(
    IMcpDebugTarget& target,
    const HostMcpSessionConfig& cfg
)
    : target_(target),
      router_(target),
      struct_inspector_(make_target_reader(target)),
      profiler_(cfg.profiler_ring_capacity),
      draw_capturer_(cfg.max_draws_per_frame, cfg.max_frame_history),
      l10n_debugger_(cfg.l10n_safe_box, cfg.max_l10n_events),
      stdio_harness_(cfg.max_stdio_payload_bytes) {}

void VjHostMcpMasterAdapter::reset_session() noexcept {
    breakpoints_.reset_all();
    profiler_.reset();
    draw_capturer_.reset();
    l10n_debugger_.reset();
    stdio_harness_.reset();
    paused_on_break_ = false;
    last_break_.reset();
    total_rpc_requests_ = 0ull;
    master_tool_requests_ = 0ull;
    router_requests_ = 0ull;
}

bool VjHostMcpMasterAdapter::extract_json_string_field(
    std::string_view json,
    std::string_view key,
    std::string& out_val
) {
    const std::string needle = "\"" + std::string(key) + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string_view::npos) return false;
    pos += needle.size();
    while (pos < json.size() && (std::isspace(static_cast<unsigned char>(json[pos])) || json[pos] == ':')) {
        ++pos;
    }
    if (pos >= json.size() || json[pos] != '"') return false;
    ++pos;
    out_val.clear();
    while (pos < json.size() && json[pos] != '"') {
        if (json[pos] == '\\' && pos + 1u < json.size()) {
            ++pos;
        }
        out_val.push_back(json[pos++]);
    }
    return pos < json.size() && json[pos] == '"';
}

std::string VjHostMcpMasterAdapter::extract_json_id_raw(std::string_view json) {
    const std::string_view needle = "\"id\"";
    size_t pos = json.find(needle);
    if (pos == std::string_view::npos) return "null";
    pos += needle.size();
    while (pos < json.size() && (std::isspace(static_cast<unsigned char>(json[pos])) || json[pos] == ':')) {
        ++pos;
    }
    if (pos >= json.size()) return "null";
    if (json[pos] == '"') {
        const size_t start = pos++;
        while (pos < json.size() && json[pos] != '"') {
            if (json[pos] == '\\' && pos + 1u < json.size()) ++pos;
            ++pos;
        }
        if (pos < json.size()) ++pos;
        return std::string(json.substr(start, pos - start));
    }
    const size_t start = pos;
    while (pos < json.size() && json[pos] != ',' && json[pos] != '}' &&
           !std::isspace(static_cast<unsigned char>(json[pos]))) {
        ++pos;
    }
    return (pos > start) ? std::string(json.substr(start, pos - start)) : "null";
}

std::string VjHostMcpMasterAdapter::wrap_jsonrpc_result(
    std::string_view id_raw,
    std::string_view result_json
) {
    std::ostringstream ss;
    ss << "{\"jsonrpc\":\"2.0\",\"id\":" << id_raw << ",\"result\":" << result_json << "}";
    return ss.str();
}

std::vector<std::string> VjHostMcpMasterAdapter::feed_stdio_chunk(std::string_view chunk) {
    return stdio_harness_.feed_and_dispatch(
        chunk,
        [this](std::string_view req_json) -> std::string {
            return handle_jsonrpc_request(req_json);
        }
    );
}

std::string VjHostMcpMasterAdapter::handle_jsonrpc_request(std::string_view request_json) {
    ++total_rpc_requests_;
    std::string method;
    if (extract_json_string_field(request_json, "method", method)) {
        const std::string id_raw = extract_json_id_raw(request_json);
        if (method == "session/status" || method == "vj_session_status") {
            ++master_tool_requests_;
            return wrap_jsonrpc_result(id_raw, format_status_json());
        }
        if (method == "debug/inspect_structs" || method == "vj_inspect_structs") {
            ++master_tool_requests_;
            return wrap_jsonrpc_result(id_raw, struct_inspector_.inspect_all_json());
        }
        if (method == "debug/breakpoints_state" || method == "vj_breakpoints_state") {
            ++master_tool_requests_;
            return wrap_jsonrpc_result(id_raw, breakpoints_.serialize_state_json());
        }
        if (method == "debug/resume" || method == "vj_debug_resume") {
            ++master_tool_requests_;
            resume_execution();
            return wrap_jsonrpc_result(id_raw, "{\"resumed\":true,\"paused_on_break\":false}");
        }
        if (method == "profile/export_trace" || method == "vj_export_trace") {
            ++master_tool_requests_;
            return wrap_jsonrpc_result(id_raw, profiler_.export_chrome_trace_json());
        }
        if (method == "gfx/last_draw_summary" || method == "vj_last_draw_summary") {
            ++master_tool_requests_;
            const DrawCapFrameRecord* last = draw_capturer_.last_completed_frame();
            if (last == nullptr) {
                return wrap_jsonrpc_result(id_raw, "{\"has_frame\":false,\"total_draws\":0}");
            }
            return wrap_jsonrpc_result(id_raw, VjMcpGxDrawCapturer::export_summary_json(last->summary));
        }
        if (method == "l10n/diagnostics" || method == "vj_l10n_diagnostics") {
            ++master_tool_requests_;
            return wrap_jsonrpc_result(id_raw, l10n_debugger_.export_diagnostics_json());
        }
    }

    ++router_requests_;
    return router_.handle_jsonrpc_request(request_json);
}

std::optional<McpBreakNotification> VjHostMcpMasterAdapter::on_ppc_exec(
    uint32_t pc,
    uint32_t frame_index
) {
    auto notif = breakpoints_.evaluate_exec(pc, frame_index);
    if (notif.has_value()) {
        paused_on_break_ = true;
        last_break_ = notif;
    }
    return notif;
}

std::vector<McpBreakNotification> VjHostMcpMasterAdapter::on_memory_access(
    uint32_t access_addr,
    uint32_t access_size,
    McpBpWatchAccess access_kind,
    uint32_t old_value,
    uint32_t new_value,
    uint32_t pc,
    uint32_t frame_index
) {
    auto notifs = breakpoints_.evaluate_memory_access(
        access_addr, access_size, access_kind, old_value, new_value, pc, frame_index
    );
    if (!notifs.empty()) {
        paused_on_break_ = true;
        last_break_ = notifs.back();
    }
    return notifs;
}

void VjHostMcpMasterAdapter::resume_execution() noexcept {
    paused_on_break_ = false;
}

HostMcpSessionStatus VjHostMcpMasterAdapter::status() const noexcept {
    HostMcpSessionStatus s{};
    const McpBpEngineStats bps = breakpoints_.stats();
    s.unified_tool_count = router_.tool_count();
    s.paused_on_break = paused_on_break_;
    s.total_rpc_requests = total_rpc_requests_;
    s.master_tool_requests = master_tool_requests_;
    s.router_requests = router_requests_;
    s.total_exec_breaks = bps.total_exec_breaks;
    s.total_watch_breaks = bps.total_watch_breaks;
    s.profiler_spans = profiler_.stored_span_count();
    s.captured_frames = draw_capturer_.completed_frames().size();
    s.l10n_events = l10n_debugger_.events().size();
    return s;
}

std::string VjHostMcpMasterAdapter::format_status_json() const {
    const HostMcpSessionStatus s = status();
    std::ostringstream ss;
    ss << "{"
       << "\"unified_tool_count\":" << s.unified_tool_count << ","
       << "\"paused_on_break\":" << (s.paused_on_break ? "true" : "false") << ","
       << "\"total_rpc_requests\":" << s.total_rpc_requests << ","
       << "\"master_tool_requests\":" << s.master_tool_requests << ","
       << "\"router_requests\":" << s.router_requests << ","
       << "\"total_exec_breaks\":" << s.total_exec_breaks << ","
       << "\"total_watch_breaks\":" << s.total_watch_breaks << ","
       << "\"profiler_spans\":" << s.profiler_spans << ","
       << "\"captured_frames\":" << s.captured_frames << ","
       << "\"l10n_events\":" << s.l10n_events
       << "}";
    return ss.str();
}

} // namespace vj::mcp

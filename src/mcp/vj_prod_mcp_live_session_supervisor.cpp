#include "mcp/vj_prod_mcp_live_session_supervisor.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>

namespace vj::mcp {

VjProdMcpLiveSessionSupervisor::VjProdMcpLiveSessionSupervisor(
    IMcpDebugTarget& target,
    const ProdMcpSupervisorConfig& cfg
)
    : target_(target)
    , server_(target)
    , cfg_(cfg)
{
    if (cfg_.profiler_ring_capacity == 0u) {
        cfg_.profiler_ring_capacity = 256u;
    }
    if (cfg_.max_stdio_payload_bytes < 1024u) {
        cfg_.max_stdio_payload_bytes = 65536u;
    }
    trace_spans_.reserve((std::min)(cfg_.profiler_ring_capacity, size_t{ 2048u }));
}

void VjProdMcpLiveSessionSupervisor::reset_session() noexcept {
    stdio_rx_buffer_.clear();
    paused_on_break_        = false;
    last_break_.reset();
    exec_bps_.clear();
    watchpoints_.clear();
    trace_spans_.clear();
    next_exec_id_           = 1u;
    next_watch_id_          = 1u;
    next_break_seq_         = 1ull;
    next_trace_seq_         = 1ull;
    total_exec_breaks_      = 0ull;
    total_watch_breaks_     = 0ull;
    total_rpc_requests_     = 0ull;
    supervisor_rpc_handled_ = 0ull;
    server_rpc_forwarded_   = 0ull;
    last_stepped_frame_     = 0u;
    synthetic_clock_us_     = 0ull;
}

std::string VjProdMcpLiveSessionSupervisor::json_escape(std::string_view raw) {
    std::string out;
    out.reserve(raw.size() + 8u);
    for (unsigned char c : raw) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:
                if (c < 0x20u) {
                    char buf[8]{};
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(c));
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    return out;
}

std::string VjProdMcpLiveSessionSupervisor::category_to_string(ProfilerSpanCategory cat) noexcept {
    switch (cat) {
        case ProfilerSpanCategory::PPC:     return "PPC";
        case ProfilerSpanCategory::GX:      return "GX";
        case ProfilerSpanCategory::Audio:   return "Audio";
        case ProfilerSpanCategory::L10n:    return "L10n";
        case ProfilerSpanCategory::Present: return "Present";
    }
    return "PPC";
}

std::string VjProdMcpLiveSessionSupervisor::frame_content_length(std::string_view payload) {
    std::string framed = "Content-Length: " + std::to_string(payload.size()) + "\r\n\r\n";
    framed.append(payload);
    return framed;
}

bool VjProdMcpLiveSessionSupervisor::parse_content_length_header(
    std::string_view header,
    size_t& out_len
) noexcept {
    const std::string_view key = "Content-Length:";
    size_t pos = header.find(key);
    if (pos == std::string_view::npos) {
        pos = header.find("content-length:");
        if (pos == std::string_view::npos) {
            return false;
        }
    }
    pos += key.size();
    while (pos < header.size() && (header[pos] == ' ' || header[pos] == '\t')) {
        ++pos;
    }
    size_t val = 0u;
    const auto res = std::from_chars(header.data() + pos, header.data() + header.size(), val);
    if (res.ec != std::errc{}) {
        return false;
    }
    out_len = val;
    return true;
}

std::string VjProdMcpLiveSessionSupervisor::extract_json_id_raw(std::string_view json) {
    const size_t key_pos = json.find("\"id\"");
    if (key_pos == std::string_view::npos) {
        return "null";
    }
    const size_t colon = json.find(':', key_pos + 4u);
    if (colon == std::string_view::npos) {
        return "null";
    }
    size_t p = colon + 1u;
    while (p < json.size() && (json[p] == ' ' || json[p] == '\t' || json[p] == '\r' || json[p] == '\n')) {
        ++p;
    }
    if (p >= json.size()) {
        return "null";
    }
    if (json[p] == '"') {
        size_t end = p + 1u;
        while (end < json.size() && json[end] != '"') {
            if (json[end] == '\\' && end + 1u < json.size()) {
                end += 2u;
            } else {
                ++end;
            }
        }
        if (end < json.size()) {
            return std::string(json.substr(p, end - p + 1u));
        }
        return "null";
    }
    size_t end = p;
    while (end < json.size() && json[end] != ',' && json[end] != '}' &&
           json[end] != ' ' && json[end] != '\t' && json[end] != '\r' && json[end] != '\n') {
        ++end;
    }
    return (end > p) ? std::string(json.substr(p, end - p)) : std::string("null");
}

bool VjProdMcpLiveSessionSupervisor::extract_json_string_field(
    std::string_view json,
    std::string_view key,
    std::string& out_val
) {
    const std::string needle = "\"" + std::string(key) + "\"";
    const size_t kpos = json.find(needle);
    if (kpos == std::string_view::npos) {
        return false;
    }
    const size_t colon = json.find(':', kpos + needle.size());
    if (colon == std::string_view::npos) {
        return false;
    }
    size_t q1 = json.find('"', colon + 1u);
    if (q1 == std::string_view::npos) {
        return false;
    }
    size_t p = q1 + 1u;
    std::string val;
    while (p < json.size() && json[p] != '"') {
        if (json[p] == '\\' && p + 1u < json.size()) {
            val.push_back(json[p + 1u]);
            p += 2u;
        } else {
            val.push_back(json[p]);
            ++p;
        }
    }
    if (p >= json.size()) {
        return false;
    }
    out_val = std::move(val);
    return true;
}

std::string VjProdMcpLiveSessionSupervisor::wrap_jsonrpc_result(
    std::string_view id_raw,
    std::string_view result_json
) const {
    std::string out = "{\"jsonrpc\":\"2.0\",\"id\":";
    out.append(id_raw);
    out += ",\"result\":{\"content\":[{\"type\":\"text\",\"text\":\"";
    out.append(json_escape(result_json));
    out += "\"}],\"isError\":false}}";
    return out;
}

bool VjProdMcpLiveSessionSupervisor::try_handle_supervisor_tool(
    std::string_view request_json,
    std::string_view id_raw,
    std::string& out_response
) {
    std::string method;
    if (!extract_json_string_field(request_json, "method", method) || method != "tools/call") {
        return false;
    }
    std::string tool_name;
    if (!extract_json_string_field(request_json, "name", tool_name)) {
        return false;
    }

    if (tool_name == "supervisor_status") {
        out_response = wrap_jsonrpc_result(id_raw, format_status_json());
        return true;
    }
    if (tool_name == "supervisor_resume") {
        resume_execution();
        out_response = wrap_jsonrpc_result(id_raw, "{\"resumed\":true,\"paused\":false}");
        return true;
    }
    if (tool_name == "supervisor_export_trace") {
        out_response = wrap_jsonrpc_result(id_raw, export_perfetto_trace_json());
        return true;
    }
    return false;
}

std::string VjProdMcpLiveSessionSupervisor::handle_jsonrpc_message(std::string_view request_json) {
    ++total_rpc_requests_;
    const std::string id_raw = extract_json_id_raw(request_json);

    if (cfg_.record_rpc_spans) {
        record_trace_span(
            ProfilerSpanCategory::PPC,
            "mcp_rpc_dispatch",
            synthetic_clock_us_,
            250ull,
            last_stepped_frame_
        );
        synthetic_clock_us_ += 250ull;
    }

    std::string supervisor_resp;
    if (try_handle_supervisor_tool(request_json, id_raw, supervisor_resp)) {
        ++supervisor_rpc_handled_;
        return supervisor_resp;
    }

    ++server_rpc_forwarded_;
    std::string resp = server_.handle_json_rpc_message(std::string(request_json));
    const auto rt = target_.mcp_runtime_diag();
    last_stepped_frame_ = rt.frame_count;
    return resp;
}

std::vector<std::string> VjProdMcpLiveSessionSupervisor::feed_stdio_chunk(std::string_view chunk) {
    std::vector<std::string> responses;
    stdio_rx_buffer_.append(chunk);

    while (!stdio_rx_buffer_.empty()) {
        // Trim leading whitespace/newlines between messages.
        size_t start = 0u;
        while (start < stdio_rx_buffer_.size() &&
               (stdio_rx_buffer_[start] == '\r' || stdio_rx_buffer_[start] == '\n' ||
                stdio_rx_buffer_[start] == ' ' || stdio_rx_buffer_[start] == '\t')) {
            ++start;
        }
        if (start > 0u) {
            stdio_rx_buffer_.erase(0u, start);
        }
        if (stdio_rx_buffer_.empty()) {
            break;
        }

        if (stdio_rx_buffer_[0] == '{') {
            // Newline-delimited JSON-RPC (NDJSON)
            const size_t nl = stdio_rx_buffer_.find('\n');
            if (nl == std::string::npos) {
                break;
            }
            std::string line = stdio_rx_buffer_.substr(0u, nl);
            stdio_rx_buffer_.erase(0u, nl + 1u);
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            std::string resp = handle_jsonrpc_message(line);
            if (!resp.empty()) {
                responses.push_back(std::move(resp));
            }
        } else {
            // Content-Length framing
            const size_t hdr_end = stdio_rx_buffer_.find("\r\n\r\n");
            if (hdr_end == std::string::npos) {
                break;
            }
            size_t content_len = 0u;
            const std::string_view hdr(stdio_rx_buffer_.data(), hdr_end);
            if (!parse_content_length_header(hdr, content_len) ||
                content_len > cfg_.max_stdio_payload_bytes) {
                stdio_rx_buffer_.clear();
                break;
            }
            const size_t body_start = hdr_end + 4u;
            if (stdio_rx_buffer_.size() < body_start + content_len) {
                break;
            }
            std::string payload = stdio_rx_buffer_.substr(body_start, content_len);
            stdio_rx_buffer_.erase(0u, body_start + content_len);
            std::string resp = handle_jsonrpc_message(payload);
            if (!resp.empty()) {
                responses.push_back(std::move(resp));
            }
        }
    }

    return responses;
}

uint32_t VjProdMcpLiveSessionSupervisor::add_exec_breakpoint(
    uint32_t pc,
    const std::string& label,
    uint64_t required_hits,
    bool one_shot
) {
    McpExecBreakpoint bp{};
    bp.id            = next_exec_id_++;
    bp.pc            = pc;
    bp.required_hits = (std::max)(uint64_t{ 1ull }, required_hits);
    bp.hit_count     = 0ull;
    bp.enabled       = true;
    bp.one_shot      = one_shot;
    bp.label         = label;
    exec_bps_.push_back(std::move(bp));
    return exec_bps_.back().id;
}

bool VjProdMcpLiveSessionSupervisor::remove_exec_breakpoint(uint32_t id) {
    const auto it = std::remove_if(exec_bps_.begin(), exec_bps_.end(),
                                   [id](const McpExecBreakpoint& b) { return b.id == id; });
    if (it == exec_bps_.end()) {
        return false;
    }
    exec_bps_.erase(it, exec_bps_.end());
    return true;
}

uint32_t VjProdMcpLiveSessionSupervisor::add_data_watchpoint(
    uint32_t addr,
    uint32_t size_bytes,
    McpBpWatchAccess access,
    uint32_t value_mask,
    const std::string& label,
    bool only_on_masked_change,
    uint64_t required_hits
) {
    McpMaskedWatchpoint wp{};
    wp.id                    = next_watch_id_++;
    wp.addr                  = addr;
    wp.size_bytes            = (std::max)(1u, size_bytes);
    wp.value_mask            = value_mask;
    wp.access                = access;
    wp.only_on_masked_change = only_on_masked_change;
    wp.required_hits         = (std::max)(uint64_t{ 1ull }, required_hits);
    wp.hit_count             = 0ull;
    wp.enabled               = true;
    wp.label                 = label;
    watchpoints_.push_back(std::move(wp));
    return watchpoints_.back().id;
}

bool VjProdMcpLiveSessionSupervisor::remove_data_watchpoint(uint32_t id) {
    const auto it = std::remove_if(watchpoints_.begin(), watchpoints_.end(),
                                   [id](const McpMaskedWatchpoint& w) { return w.id == id; });
    if (it == watchpoints_.end()) {
        return false;
    }
    watchpoints_.erase(it, watchpoints_.end());
    return true;
}

bool VjProdMcpLiveSessionSupervisor::access_matches(
    McpBpWatchAccess watch_kind,
    McpBpWatchAccess event_kind
) noexcept {
    const uint8_t w = static_cast<uint8_t>(watch_kind);
    const uint8_t e = static_cast<uint8_t>(event_kind);
    return (w & e) != 0u;
}

bool VjProdMcpLiveSessionSupervisor::ranges_overlap(
    uint32_t a_addr, uint32_t a_size, uint32_t b_addr, uint32_t b_size
) noexcept {
    if (a_size == 0u || b_size == 0u) {
        return false;
    }
    const uint64_t a_end = static_cast<uint64_t>(a_addr) + static_cast<uint64_t>(a_size);
    const uint64_t b_end = static_cast<uint64_t>(b_addr) + static_cast<uint64_t>(b_size);
    return (static_cast<uint64_t>(a_addr) < b_end) && (static_cast<uint64_t>(b_addr) < a_end);
}

std::optional<McpBreakNotification> VjProdMcpLiveSessionSupervisor::on_ppc_exec(
    uint32_t pc,
    uint32_t frame_index
) {
    for (auto& bp : exec_bps_) {
        if (!bp.enabled || bp.pc != pc) {
            continue;
        }
        ++bp.hit_count;
        if (bp.hit_count >= bp.required_hits) {
            McpBreakNotification notif{};
            notif.seq_id      = next_break_seq_++;
            notif.reason      = McpBpBreakReason::ExecBreakpoint;
            notif.entry_id    = bp.id;
            notif.pc          = pc;
            notif.hit_count   = bp.hit_count;
            notif.frame_index = frame_index;
            notif.label       = bp.label;
            if (bp.one_shot) {
                bp.enabled = false;
            }
            ++total_exec_breaks_;
            last_break_ = notif;
            if (cfg_.pause_on_breakpoint) {
                paused_on_break_ = true;
            }
            record_trace_span(ProfilerSpanCategory::PPC, "exec_breakpoint_hit",
                              synthetic_clock_us_, 50ull, frame_index);
            synthetic_clock_us_ += 50ull;
            return notif;
        }
    }
    return std::nullopt;
}

std::vector<McpBreakNotification> VjProdMcpLiveSessionSupervisor::on_memory_access(
    uint32_t access_addr,
    uint32_t access_size,
    McpBpWatchAccess access_kind,
    uint32_t old_value,
    uint32_t new_value,
    uint32_t pc,
    uint32_t frame_index
) {
    std::vector<McpBreakNotification> fired;
    for (auto& wp : watchpoints_) {
        if (!wp.enabled) {
            continue;
        }
        if (!access_matches(wp.access, access_kind)) {
            continue;
        }
        if (!ranges_overlap(wp.addr, wp.size_bytes, access_addr, access_size)) {
            continue;
        }
        if (wp.only_on_masked_change && ((old_value & wp.value_mask) == (new_value & wp.value_mask))) {
            continue;
        }
        ++wp.hit_count;
        if (wp.hit_count >= wp.required_hits) {
            McpBreakNotification notif{};
            notif.seq_id       = next_break_seq_++;
            notif.reason       = McpBpBreakReason::DataWatchpoint;
            notif.entry_id     = wp.id;
            notif.pc           = pc;
            notif.access_addr  = access_addr;
            notif.access_size  = access_size;
            notif.access_kind  = access_kind;
            notif.old_value    = old_value;
            notif.new_value    = new_value;
            notif.applied_mask = wp.value_mask;
            notif.hit_count    = wp.hit_count;
            notif.frame_index  = frame_index;
            notif.label        = wp.label;
            ++total_watch_breaks_;
            last_break_ = notif;
            if (cfg_.pause_on_breakpoint) {
                paused_on_break_ = true;
            }
            fired.push_back(std::move(notif));
        }
    }
    return fired;
}

void VjProdMcpLiveSessionSupervisor::resume_execution() noexcept {
    paused_on_break_ = false;
}

void VjProdMcpLiveSessionSupervisor::record_trace_span(
    ProfilerSpanCategory category,
    std::string_view name,
    uint64_t start_us,
    uint64_t duration_us,
    uint32_t frame_index,
    uint32_t tid
) {
    ProfilerTraceSpan span{};
    span.seq_id      = next_trace_seq_++;
    span.frame_index = frame_index;
    span.pid         = 1u;
    span.tid         = tid;
    span.depth       = 0u;
    span.category    = category;
    span.start_us    = start_us;
    span.duration_us = duration_us;
    span.name        = std::string(name);

    if (trace_spans_.size() >= cfg_.profiler_ring_capacity) {
        trace_spans_.erase(trace_spans_.begin());
    }
    trace_spans_.push_back(std::move(span));
}

std::string VjProdMcpLiveSessionSupervisor::export_perfetto_trace_json(size_t max_events) const {
    std::string out = "{\"displayTimeUnit\":\"ms\",\"traceEvents\":[";
    const size_t total = trace_spans_.size();
    const size_t count = (max_events == 0u || max_events > total) ? total : max_events;
    const size_t start_idx = total - count;

    for (size_t i = 0u; i < count; ++i) {
        const auto& s = trace_spans_[start_idx + i];
        if (i > 0u) {
            out.push_back(',');
        }
        out += "{\"name\":\"" + json_escape(s.name) +
               "\",\"cat\":\"" + category_to_string(s.category) +
               "\",\"ph\":\"X\",\"ts\":" + std::to_string(s.start_us) +
               ",\"dur\":" + std::to_string(s.duration_us) +
               ",\"pid\":" + std::to_string(s.pid) +
               ",\"tid\":" + std::to_string(s.tid) +
               ",\"args\":{\"frame\":" + std::to_string(s.frame_index) + "}}";
    }
    out += "]}";
    return out;
}

ProdMcpOrthoCheckResult VjProdMcpLiveSessionSupervisor::verify_ortho_bounds(
    const ProdMcpOrthoCheckSpec& spec
) const {
    ProdMcpOrthoCheckResult res{};
    const GxDiagInfo gx = target_.mcp_gx_diag();
    res.aspect_mode   = gx.aspect_mode;
    res.target_aspect = gx.target_aspect;
    res.ortho_width   = std::fabs(gx.ortho_right - gx.ortho_left);
    res.ortho_height  = std::fabs(gx.ortho_bottom - gx.ortho_top);

    const bool aspect_ok = (gx.target_aspect >= spec.min_aspect && gx.target_aspect <= spec.max_aspect);
    const bool width_ok  = (res.ortho_width >= spec.min_ortho_width && res.ortho_width <= spec.max_ortho_width);
    const bool height_ok = (res.ortho_height >= spec.min_ortho_height && res.ortho_height <= spec.max_ortho_height);
    const bool mode_ok   = (gx.aspect_mode == spec.aspect_mode);

    res.passed = aspect_ok && width_ok && height_ok && mode_ok;
    if (res.passed) {
        res.diagnostic = "OK (" + spec.label + ")";
    } else {
        char buf[192]{};
        std::snprintf(
            buf,
            sizeof(buf),
            "Ortho mismatch (%s): mode=%u aspect=%.3f w=%.1f h=%.1f",
            spec.label.c_str(),
            gx.aspect_mode,
            static_cast<double>(gx.target_aspect),
            static_cast<double>(res.ortho_width),
            static_cast<double>(res.ortho_height)
        );
        res.diagnostic = buf;
    }
    return res;
}

ProdMcpVfxScenarioReport VjProdMcpLiveSessionSupervisor::run_stage1_vfx_regression(
    const ProdMcpVfxScenarioConfig& cfg
) {
    ProdMcpVfxScenarioReport rep{};

    std::string msg;
    rep.boot_ok = target_.mcp_boot(cfg.iso_path, msg);
    if (!rep.boot_ok) {
        rep.failure_reason = "Boot failed: " + msg;
        return rep;
    }
    record_trace_span(ProfilerSpanCategory::PPC, "stage1_boot", synthetic_clock_us_, 1000ull, 0u);
    synthetic_clock_us_ += 1000ull;

    const uint32_t stepped = target_.mcp_step_frames(cfg.warmup_frames, 100000u, msg);
    rep.total_frames += stepped;
    rep.step_ok = (stepped == cfg.warmup_frames);
    last_stepped_frame_ = target_.mcp_runtime_diag().frame_count;
    record_trace_span(ProfilerSpanCategory::GX, "stage1_warmup", synthetic_clock_us_, 16667ull, last_stepped_frame_);
    synthetic_clock_us_ += 16667ull;

    rep.ortho_result = verify_ortho_bounds(cfg.ortho_spec);
    rep.ortho_ok     = rep.ortho_result.passed;

    auto test_vfx_button = [&](uint16_t btn, bool RuntimeDiagInfo::*flag_member, const char* span_name) -> bool {
        PadInjectState pad{};
        pad.port    = 0u;
        pad.buttons = btn;
        std::string err;
        if (!target_.mcp_inject_pad(pad, err)) {
            return false;
        }
        const uint32_t st = target_.mcp_step_frames(cfg.vfx_hold_frames, 100000u, err);
        rep.total_frames += st;
        const RuntimeDiagInfo diag = target_.mcp_runtime_diag();
        last_stepped_frame_ = diag.frame_count;
        record_trace_span(ProfilerSpanCategory::Present, span_name, synthetic_clock_us_, 8000ull, last_stepped_frame_);
        synthetic_clock_us_ += 8000ull;
        const bool active = diag.*flag_member;

        // Release pad
        pad.buttons = 0u;
        (void)target_.mcp_inject_pad(pad, err);
        rep.total_frames += target_.mcp_step_frames(1u, 100000u, err);
        return active;
    };

    rep.slow_verified = test_vfx_button(cfg.pad_bit_slow, &RuntimeDiagInfo::vfx_slow_active, "vfx_slow");
    rep.mach_verified = test_vfx_button(cfg.pad_bit_mach, &RuntimeDiagInfo::vfx_mach_speed_active, "vfx_mach");
    rep.zoom_verified = test_vfx_button(cfg.pad_bit_zoom, &RuntimeDiagInfo::vfx_zoom_active, "vfx_zoom");

    rep.final_runtime_diag = target_.mcp_runtime_diag();
    last_stepped_frame_    = rep.final_runtime_diag.frame_count;

    rep.all_passed = rep.boot_ok && rep.step_ok && rep.ortho_ok &&
                     rep.slow_verified && rep.mach_verified && rep.zoom_verified;
    if (!rep.all_passed && rep.failure_reason.empty()) {
        rep.failure_reason = "One or more Stage 1 VFX or ortho checks failed.";
    }
    return rep;
}

ProdMcpSupervisorStatus VjProdMcpLiveSessionSupervisor::status() const noexcept {
    ProdMcpSupervisorStatus s{};
    s.mode                   = cfg_.mode;
    s.paused_on_break        = paused_on_break_;
    s.total_rpc_requests     = total_rpc_requests_;
    s.supervisor_rpc_handled = supervisor_rpc_handled_;
    s.server_rpc_forwarded   = server_rpc_forwarded_;
    s.total_exec_breaks      = total_exec_breaks_;
    s.total_watch_breaks     = total_watch_breaks_;
    s.active_exec_bps        = exec_bps_.size();
    s.active_watchpoints     = watchpoints_.size();
    s.stored_trace_spans     = trace_spans_.size();
    s.last_stepped_frame     = last_stepped_frame_;
    return s;
}

std::string VjProdMcpLiveSessionSupervisor::format_status_json() const {
    const auto s = status();
    return "{\"paused\":" + std::string(s.paused_on_break ? "true" : "false") +
           ",\"total_rpc_requests\":" + std::to_string(s.total_rpc_requests) +
           ",\"supervisor_rpc_handled\":" + std::to_string(s.supervisor_rpc_handled) +
           ",\"server_rpc_forwarded\":" + std::to_string(s.server_rpc_forwarded) +
           ",\"total_exec_breaks\":" + std::to_string(s.total_exec_breaks) +
           ",\"total_watch_breaks\":" + std::to_string(s.total_watch_breaks) +
           ",\"stored_trace_spans\":" + std::to_string(s.stored_trace_spans) +
           ",\"last_stepped_frame\":" + std::to_string(s.last_stepped_frame) + "}";
}

} // namespace vj::mcp

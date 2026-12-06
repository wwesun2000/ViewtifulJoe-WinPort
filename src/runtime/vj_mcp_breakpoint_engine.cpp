#include "vj_mcp_breakpoint_engine.hpp"

#include <algorithm>
#include <cstdio>

namespace vj::mcp {

uint32_t VjMcpBreakpointEngine::add_exec_breakpoint(
    uint32_t pc,
    const std::string& label,
    std::string& out_err,
    uint64_t required_hits,
    bool one_shot
) {
    out_err.clear();
    if (required_hits == 0ull) {
        out_err = "required_hits must be >= 1";
        return 0u;
    }
    if (exec_breakpoints_.size() >= kMaxExecBreakpoints) {
        out_err = "execution breakpoint capacity reached";
        return 0u;
    }
    McpExecBreakpoint bp{};
    bp.id            = next_exec_id_++;
    bp.pc            = pc;
    bp.required_hits = required_hits;
    bp.hit_count     = 0ull;
    bp.enabled       = true;
    bp.one_shot      = one_shot;
    bp.label         = label;
    exec_breakpoints_.push_back(bp);
    return bp.id;
}

bool VjMcpBreakpointEngine::remove_exec_breakpoint(uint32_t id) {
    auto it = std::find_if(
        exec_breakpoints_.begin(),
        exec_breakpoints_.end(),
        [id](const McpExecBreakpoint& entry) { return entry.id == id; }
    );
    if (it == exec_breakpoints_.end()) {
        return false;
    }
    exec_breakpoints_.erase(it);
    return true;
}

bool VjMcpBreakpointEngine::set_exec_breakpoint_enabled(uint32_t id, bool enabled) {
    for (auto& entry : exec_breakpoints_) {
        if (entry.id == id) {
            entry.enabled = enabled;
            return true;
        }
    }
    return false;
}

bool VjMcpBreakpointEngine::reset_exec_breakpoint_hits(uint32_t id) {
    for (auto& entry : exec_breakpoints_) {
        if (entry.id == id) {
            entry.hit_count = 0ull;
            return true;
        }
    }
    return false;
}

void VjMcpBreakpointEngine::clear_exec_breakpoints() noexcept {
    exec_breakpoints_.clear();
}

const McpExecBreakpoint* VjMcpBreakpointEngine::find_exec_breakpoint(uint32_t id) const noexcept {
    for (const auto& entry : exec_breakpoints_) {
        if (entry.id == id) {
            return &entry;
        }
    }
    return nullptr;
}

uint32_t VjMcpBreakpointEngine::add_data_watchpoint(
    uint32_t addr,
    uint32_t size_bytes,
    McpBpWatchAccess access,
    uint32_t value_mask,
    const std::string& label,
    std::string& out_err,
    bool only_on_masked_change,
    uint64_t required_hits,
    std::optional<uint32_t> expected_masked_value,
    bool one_shot
) {
    out_err.clear();
    if (size_bytes == 0u || size_bytes > kMaxWatchRangeBytes) {
        out_err = "size_bytes out of valid range [1, 4096]";
        return 0u;
    }
    if (value_mask == 0u) {
        out_err = "value_mask must be non-zero";
        return 0u;
    }
    if (required_hits == 0ull) {
        out_err = "required_hits must be >= 1";
        return 0u;
    }
    if (data_watchpoints_.size() >= kMaxDataWatchpoints) {
        out_err = "data watchpoint capacity reached";
        return 0u;
    }

    McpMaskedWatchpoint wp{};
    wp.id                    = next_watch_id_++;
    wp.addr                  = addr;
    wp.size_bytes            = size_bytes;
    wp.value_mask            = value_mask;
    wp.access                = access;
    wp.only_on_masked_change = only_on_masked_change;
    wp.expected_masked_value = expected_masked_value;
    wp.required_hits         = required_hits;
    wp.hit_count             = 0ull;
    wp.enabled               = true;
    wp.one_shot              = one_shot;
    wp.label                 = label;
    data_watchpoints_.push_back(wp);
    return wp.id;
}

bool VjMcpBreakpointEngine::remove_data_watchpoint(uint32_t id) {
    auto it = std::find_if(
        data_watchpoints_.begin(),
        data_watchpoints_.end(),
        [id](const McpMaskedWatchpoint& entry) { return entry.id == id; }
    );
    if (it == data_watchpoints_.end()) {
        return false;
    }
    data_watchpoints_.erase(it);
    return true;
}

bool VjMcpBreakpointEngine::set_data_watchpoint_enabled(uint32_t id, bool enabled) {
    for (auto& entry : data_watchpoints_) {
        if (entry.id == id) {
            entry.enabled = enabled;
            return true;
        }
    }
    return false;
}

bool VjMcpBreakpointEngine::reset_data_watchpoint_hits(uint32_t id) {
    for (auto& entry : data_watchpoints_) {
        if (entry.id == id) {
            entry.hit_count = 0ull;
            return true;
        }
    }
    return false;
}

void VjMcpBreakpointEngine::clear_data_watchpoints() noexcept {
    data_watchpoints_.clear();
}

const McpMaskedWatchpoint* VjMcpBreakpointEngine::find_data_watchpoint(uint32_t id) const noexcept {
    for (const auto& entry : data_watchpoints_) {
        if (entry.id == id) {
            return &entry;
        }
    }
    return nullptr;
}

bool VjMcpBreakpointEngine::arm_single_step(uint32_t step_count, std::string& out_err) {
    out_err.clear();
    if (step_count == 0u) {
        out_err = "step_count must be >= 1";
        return false;
    }
    single_step_armed_     = true;
    single_step_remaining_ = step_count;
    return true;
}

void VjMcpBreakpointEngine::cancel_single_step() noexcept {
    single_step_armed_     = false;
    single_step_remaining_ = 0u;
}

std::optional<McpBreakNotification> VjMcpBreakpointEngine::evaluate_exec(
    uint32_t pc,
    uint32_t frame_index
) {
    std::optional<McpBreakNotification> first_break;

    for (auto& bp : exec_breakpoints_) {
        if (!bp.enabled || bp.pc != pc) {
            continue;
        }
        bp.hit_count += 1ull;
        if (bp.hit_count >= bp.required_hits) {
            McpBreakNotification notif{};
            notif.seq_id      = next_seq_id_++;
            notif.reason      = McpBpBreakReason::ExecBreakpoint;
            notif.entry_id    = bp.id;
            notif.pc          = pc;
            notif.hit_count   = bp.hit_count;
            notif.frame_index = frame_index;
            notif.label       = bp.label;
            total_exec_breaks_ += 1ull;
            record_notification(notif);
            if (bp.one_shot) {
                bp.enabled = false;
            }
            if (!first_break.has_value()) {
                first_break = notif;
            }
        }
    }

    if (single_step_armed_) {
        if (single_step_remaining_ > 0u) {
            single_step_remaining_ -= 1u;
        }
        if (single_step_remaining_ == 0u) {
            single_step_armed_ = false;
            McpBreakNotification step_notif{};
            step_notif.seq_id      = next_seq_id_++;
            step_notif.reason      = McpBpBreakReason::SingleStep;
            step_notif.entry_id    = 0u;
            step_notif.pc          = pc;
            step_notif.hit_count   = 1ull;
            step_notif.frame_index = frame_index;
            step_notif.label       = "single_step";
            total_step_breaks_ += 1ull;
            record_notification(step_notif);
            if (!first_break.has_value()) {
                first_break = step_notif;
            }
        }
    }

    return first_break;
}

std::vector<McpBreakNotification> VjMcpBreakpointEngine::evaluate_memory_access(
    uint32_t access_addr,
    uint32_t access_size,
    McpBpWatchAccess access_kind,
    uint32_t old_value,
    uint32_t new_value,
    uint32_t pc,
    uint32_t frame_index
) {
    std::vector<McpBreakNotification> triggered;
    if (access_size == 0u) {
        return triggered;
    }

    for (auto& wp : data_watchpoints_) {
        if (!wp.enabled) {
            continue;
        }
        if (!access_matches(wp.access, access_kind)) {
            continue;
        }
        if (!ranges_overlap(wp.addr, wp.size_bytes, access_addr, access_size)) {
            continue;
        }

        const uint32_t masked_old = old_value & wp.value_mask;
        const uint32_t masked_new = new_value & wp.value_mask;

        if (wp.only_on_masked_change && (masked_old == masked_new)) {
            continue;
        }
        if (wp.expected_masked_value.has_value()) {
            const uint32_t target = (*wp.expected_masked_value) & wp.value_mask;
            if (masked_new != target) {
                continue;
            }
        }

        wp.hit_count += 1ull;
        if (wp.hit_count >= wp.required_hits) {
            McpBreakNotification notif{};
            notif.seq_id       = next_seq_id_++;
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
            total_watch_breaks_ += 1ull;
            record_notification(notif);
            triggered.push_back(notif);
            if (wp.one_shot) {
                wp.enabled = false;
            }
        }
    }

    return triggered;
}

void VjMcpBreakpointEngine::reset_all() noexcept {
    exec_breakpoints_.clear();
    data_watchpoints_.clear();
    notifications_.clear();
    single_step_armed_     = false;
    single_step_remaining_ = 0u;
    total_exec_breaks_     = 0ull;
    total_watch_breaks_    = 0ull;
    total_step_breaks_     = 0ull;
}

McpBpEngineStats VjMcpBreakpointEngine::stats() const noexcept {
    McpBpEngineStats s{};
    s.exec_breakpoint_count = exec_breakpoints_.size();
    s.data_watchpoint_count = data_watchpoints_.size();
    s.notification_count    = notifications_.size();
    s.total_exec_breaks     = total_exec_breaks_;
    s.total_watch_breaks    = total_watch_breaks_;
    s.total_step_breaks     = total_step_breaks_;
    s.single_step_armed     = single_step_armed_;
    s.single_step_remaining = single_step_remaining_;
    return s;
}

std::string VjMcpBreakpointEngine::reason_to_string(McpBpBreakReason reason) noexcept {
    switch (reason) {
        case McpBpBreakReason::ExecBreakpoint: return "exec_breakpoint";
        case McpBpBreakReason::DataWatchpoint: return "data_watchpoint";
        case McpBpBreakReason::SingleStep:     return "single_step";
        case McpBpBreakReason::None:
        default:                               return "none";
    }
}

std::string VjMcpBreakpointEngine::access_to_string(McpBpWatchAccess access) noexcept {
    switch (access) {
        case McpBpWatchAccess::Read:      return "read";
        case McpBpWatchAccess::Write:     return "write";
        case McpBpWatchAccess::ReadWrite: return "read_write";
        default:                          return "unknown";
    }
}

std::string VjMcpBreakpointEngine::serialize_notification_json(const McpBreakNotification& notif) {
    std::string out;
    out.reserve(256u);
    out += "{";
    out += "\"seq_id\":" + std::to_string(notif.seq_id) + ",";
    out += "\"reason\":\"" + reason_to_string(notif.reason) + "\",";
    out += "\"entry_id\":" + std::to_string(notif.entry_id) + ",";
    out += "\"pc\":\"" + format_hex_u32(notif.pc) + "\",";
    out += "\"access_addr\":\"" + format_hex_u32(notif.access_addr) + "\",";
    out += "\"access_size\":" + std::to_string(notif.access_size) + ",";
    out += "\"access_kind\":\"" + access_to_string(notif.access_kind) + "\",";
    out += "\"old_value\":\"" + format_hex_u32(notif.old_value) + "\",";
    out += "\"new_value\":\"" + format_hex_u32(notif.new_value) + "\",";
    out += "\"applied_mask\":\"" + format_hex_u32(notif.applied_mask) + "\",";
    out += "\"hit_count\":" + std::to_string(notif.hit_count) + ",";
    out += "\"frame_index\":" + std::to_string(notif.frame_index) + ",";
    out += "\"label\":\"" + json_escape(notif.label) + "\"";
    out += "}";
    return out;
}

std::string VjMcpBreakpointEngine::serialize_notifications_json(
    const std::vector<McpBreakNotification>& items,
    size_t max_entries
) {
    const size_t total = items.size();
    const size_t start = (max_entries > 0u && total > max_entries) ? (total - max_entries) : 0u;
    std::string out;
    out.reserve(64u + (total - start) * 192u);
    out += "{\"total\":" + std::to_string(total) + ",\"notifications\":[";
    for (size_t i = start; i < total; ++i) {
        if (i > start) {
            out += ",";
        }
        out += serialize_notification_json(items[i]);
    }
    out += "]}";
    return out;
}

std::string VjMcpBreakpointEngine::serialize_state_json() const {
    std::string out;
    out.reserve(512u);
    out += "{";
    out += "\"single_step_armed\":" + std::string(single_step_armed_ ? "true" : "false") + ",";
    out += "\"single_step_remaining\":" + std::to_string(single_step_remaining_) + ",";
    out += "\"total_exec_breaks\":" + std::to_string(total_exec_breaks_) + ",";
    out += "\"total_watch_breaks\":" + std::to_string(total_watch_breaks_) + ",";
    out += "\"total_step_breaks\":" + std::to_string(total_step_breaks_) + ",";

    out += "\"exec_breakpoints\":[";
    for (size_t i = 0u; i < exec_breakpoints_.size(); ++i) {
        const auto& bp = exec_breakpoints_[i];
        if (i > 0u) {
            out += ",";
        }
        out += "{";
        out += "\"id\":" + std::to_string(bp.id) + ",";
        out += "\"pc\":\"" + format_hex_u32(bp.pc) + "\",";
        out += "\"required_hits\":" + std::to_string(bp.required_hits) + ",";
        out += "\"hit_count\":" + std::to_string(bp.hit_count) + ",";
        out += "\"enabled\":" + std::string(bp.enabled ? "true" : "false") + ",";
        out += "\"one_shot\":" + std::string(bp.one_shot ? "true" : "false") + ",";
        out += "\"label\":\"" + json_escape(bp.label) + "\"";
        out += "}";
    }
    out += "],";

    out += "\"data_watchpoints\":[";
    for (size_t i = 0u; i < data_watchpoints_.size(); ++i) {
        const auto& wp = data_watchpoints_[i];
        if (i > 0u) {
            out += ",";
        }
        out += "{";
        out += "\"id\":" + std::to_string(wp.id) + ",";
        out += "\"addr\":\"" + format_hex_u32(wp.addr) + "\",";
        out += "\"size_bytes\":" + std::to_string(wp.size_bytes) + ",";
        out += "\"value_mask\":\"" + format_hex_u32(wp.value_mask) + "\",";
        out += "\"access\":\"" + access_to_string(wp.access) + "\",";
        out += "\"only_on_masked_change\":" + std::string(wp.only_on_masked_change ? "true" : "false") + ",";
        if (wp.expected_masked_value.has_value()) {
            out += "\"expected_masked_value\":\"" + format_hex_u32(*wp.expected_masked_value) + "\",";
        } else {
            out += "\"expected_masked_value\":null,";
        }
        out += "\"required_hits\":" + std::to_string(wp.required_hits) + ",";
        out += "\"hit_count\":" + std::to_string(wp.hit_count) + ",";
        out += "\"enabled\":" + std::string(wp.enabled ? "true" : "false") + ",";
        out += "\"one_shot\":" + std::string(wp.one_shot ? "true" : "false") + ",";
        out += "\"label\":\"" + json_escape(wp.label) + "\"";
        out += "}";
    }
    out += "],";
    out += "\"notification_count\":" + std::to_string(notifications_.size());
    out += "}";
    return out;
}

bool VjMcpBreakpointEngine::access_matches(
    McpBpWatchAccess watch_kind,
    McpBpWatchAccess event_kind
) noexcept {
    const uint8_t w = static_cast<uint8_t>(watch_kind);
    const uint8_t e = static_cast<uint8_t>(event_kind);
    return (w & e) != 0u;
}

bool VjMcpBreakpointEngine::ranges_overlap(
    uint32_t a_addr,
    uint32_t a_size,
    uint32_t b_addr,
    uint32_t b_size
) noexcept {
    const uint64_t a_start = static_cast<uint64_t>(a_addr);
    const uint64_t a_end   = a_start + static_cast<uint64_t>(a_size);
    const uint64_t b_start = static_cast<uint64_t>(b_addr);
    const uint64_t b_end   = b_start + static_cast<uint64_t>(b_size);
    return (a_start < b_end) && (b_start < a_end);
}

std::string VjMcpBreakpointEngine::json_escape(std::string_view raw) {
    std::string out;
    out.reserve(raw.size() + 8u);
    for (const char ch : raw) {
        switch (ch) {
            case '\"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b";  break;
            case '\f': out += "\\f";  break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default: {
                const unsigned char uch = static_cast<unsigned char>(ch);
                if (uch < 0x20u) {
                    char buf[8]{};
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(uch));
                    out += buf;
                } else {
                    out.push_back(ch);
                }
                break;
            }
        }
    }
    return out;
}

std::string VjMcpBreakpointEngine::format_hex_u32(uint32_t val) {
    char buf[16]{};
    std::snprintf(buf, sizeof(buf), "0x%08X", val);
    return std::string(buf);
}

void VjMcpBreakpointEngine::record_notification(const McpBreakNotification& notif) {
    if (notifications_.size() >= kMaxNotifications) {
        notifications_.erase(notifications_.begin());
    }
    notifications_.push_back(notif);
}

} // namespace vj::mcp

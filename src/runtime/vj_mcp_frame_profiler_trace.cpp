#include "vj_mcp_frame_profiler_trace.hpp"

#include <cstdio>

namespace vj::mcp {

VjMcpFrameProfilerTrace::VjMcpFrameProfilerTrace(size_t ring_capacity)
    : ring_capacity_(ring_capacity > 0u ? ring_capacity : 1u),
      ring_(ring_capacity_) {}

void VjMcpFrameProfilerTrace::reset() noexcept {
    write_head_         = 0u;
    stored_count_       = 0u;
    next_seq_id_        = 1ull;
    total_recorded_     = 0ull;
    evicted_count_      = 0ull;
    peak_nesting_depth_ = 0u;
    per_category_       = {};
    open_stack_.clear();
}

bool VjMcpFrameProfilerTrace::begin_span(
    ProfilerSpanCategory category,
    std::string_view name,
    uint64_t start_us,
    uint32_t frame_index,
    std::string& out_err,
    uint32_t tid
) {
    out_err.clear();
    if (name.empty()) {
        out_err = "span name must not be empty";
        return false;
    }
    if (open_stack_.size() >= kMaxNestingDepth) {
        out_err = "maximum span nesting depth exceeded";
        return false;
    }
    if (!open_stack_.empty() && start_us < open_stack_.back().start_us) {
        out_err = "child span start_us precedes parent start_us";
        return false;
    }

    OpenSpanFrame frame{};
    frame.category    = category;
    frame.name        = std::string(name);
    frame.start_us    = start_us;
    frame.frame_index = frame_index;
    frame.tid         = tid;
    frame.depth       = static_cast<uint32_t>(open_stack_.size());
    open_stack_.push_back(frame);

    const uint32_t current_depth = static_cast<uint32_t>(open_stack_.size());
    if (current_depth > peak_nesting_depth_) {
        peak_nesting_depth_ = current_depth;
    }
    return true;
}

bool VjMcpFrameProfilerTrace::end_span(uint64_t end_us, std::string& out_err) {
    out_err.clear();
    if (open_stack_.empty()) {
        out_err = "no active span to end";
        return false;
    }
    const OpenSpanFrame top = open_stack_.back();
    if (end_us < top.start_us) {
        out_err = "end_us is earlier than span start_us";
        return false;
    }
    open_stack_.pop_back();

    ProfilerTraceSpan span{};
    span.seq_id      = next_seq_id_++;
    span.frame_index = top.frame_index;
    span.pid         = 1u;
    span.tid         = top.tid;
    span.depth       = top.depth;
    span.category    = top.category;
    span.start_us    = top.start_us;
    span.duration_us = end_us - top.start_us;
    span.name        = top.name;
    push_span_to_ring(span);
    return true;
}

bool VjMcpFrameProfilerTrace::record_complete_span(
    ProfilerSpanCategory category,
    std::string_view name,
    uint64_t start_us,
    uint64_t duration_us,
    uint32_t frame_index,
    uint32_t depth,
    std::string& out_err,
    uint32_t tid
) {
    out_err.clear();
    if (name.empty()) {
        out_err = "span name must not be empty";
        return false;
    }
    ProfilerTraceSpan span{};
    span.seq_id      = next_seq_id_++;
    span.frame_index = frame_index;
    span.pid         = 1u;
    span.tid         = tid;
    span.depth       = depth;
    span.category    = category;
    span.start_us    = start_us;
    span.duration_us = duration_us;
    span.name        = std::string(name);
    push_span_to_ring(span);
    if ((depth + 1u) > peak_nesting_depth_) {
        peak_nesting_depth_ = depth + 1u;
    }
    return true;
}

void VjMcpFrameProfilerTrace::push_span_to_ring(const ProfilerTraceSpan& span) {
    if (stored_count_ == ring_capacity_) {
        evicted_count_ += 1ull;
    } else {
        stored_count_ += 1u;
    }
    ring_[write_head_] = span;
    write_head_ = (write_head_ + 1u) % ring_capacity_;
    total_recorded_ += 1ull;

    const size_t cat_idx = static_cast<size_t>(span.category);
    if (cat_idx < per_category_.size()) {
        per_category_[cat_idx].span_count += 1ull;
        per_category_[cat_idx].total_us   += span.duration_us;
    }
}

std::vector<ProfilerTraceSpan> VjMcpFrameProfilerTrace::snapshot_spans() const {
    std::vector<ProfilerTraceSpan> result;
    result.reserve(stored_count_);
    if (stored_count_ == 0u) {
        return result;
    }
    const size_t oldest = (stored_count_ == ring_capacity_) ? write_head_ : 0u;
    for (size_t i = 0u; i < stored_count_; ++i) {
        const size_t idx = (oldest + i) % ring_capacity_;
        result.push_back(ring_[idx]);
    }
    return result;
}

ProfilerTraceStats VjMcpFrameProfilerTrace::stats() const noexcept {
    ProfilerTraceStats s{};
    s.ring_capacity        = ring_capacity_;
    s.stored_spans         = stored_count_;
    s.total_recorded_spans = total_recorded_;
    s.evicted_spans        = evicted_count_;
    s.open_span_depth      = open_stack_.size();
    s.peak_nesting_depth   = peak_nesting_depth_;
    s.ring_wrapped         = (evicted_count_ > 0ull);
    s.per_category         = per_category_;
    return s;
}

std::string VjMcpFrameProfilerTrace::category_to_string(ProfilerSpanCategory cat) noexcept {
    switch (cat) {
        case ProfilerSpanCategory::PPC:     return "PPC";
        case ProfilerSpanCategory::GX:      return "GX";
        case ProfilerSpanCategory::Audio:   return "Audio";
        case ProfilerSpanCategory::L10n:    return "L10n";
        case ProfilerSpanCategory::Present: return "Present";
        default:                            return "Unknown";
    }
}

std::string VjMcpFrameProfilerTrace::export_chrome_trace_json(size_t max_events) const {
    const std::vector<ProfilerTraceSpan> spans = snapshot_spans();
    const size_t total = spans.size();
    const size_t start = (max_events > 0u && total > max_events) ? (total - max_events) : 0u;

    std::string out;
    out.reserve(64u + (total - start) * 160u);
    out += "{\"displayTimeUnit\":\"ms\",\"traceEvents\":[";
    for (size_t i = start; i < total; ++i) {
        const auto& sp = spans[i];
        if (i > start) {
            out += ",";
        }
        out += "{";
        out += "\"name\":\"" + json_escape(sp.name) + "\",";
        out += "\"cat\":\"" + category_to_string(sp.category) + "\",";
        out += "\"ph\":\"X\",";
        out += "\"ts\":" + std::to_string(sp.start_us) + ",";
        out += "\"dur\":" + std::to_string(sp.duration_us) + ",";
        out += "\"pid\":" + std::to_string(sp.pid) + ",";
        out += "\"tid\":" + std::to_string(sp.tid) + ",";
        out += "\"args\":{\"frame\":" + std::to_string(sp.frame_index)
             + ",\"depth\":" + std::to_string(sp.depth)
             + ",\"seq\":" + std::to_string(sp.seq_id) + "}";
        out += "}";
    }
    out += "]}";
    return out;
}

std::string VjMcpFrameProfilerTrace::json_escape(std::string_view raw) {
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

} // namespace vj::mcp

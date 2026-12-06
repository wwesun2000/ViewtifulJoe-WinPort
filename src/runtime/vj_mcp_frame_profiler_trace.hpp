#pragma once

// ============================================================================
// Viewtiful Joe WinPort — MCP Chrome trace_event JSON Timeline & Frame Profiler
// Standalone C++20, zero external JSON deps, zero Win32 header dependency.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vj::mcp {

enum class ProfilerSpanCategory : uint8_t {
    PPC     = 0u,
    GX      = 1u,
    Audio   = 2u,
    L10n    = 3u,
    Present = 4u
};

struct ProfilerTraceSpan {
    uint64_t             seq_id      = 0ull;
    uint32_t             frame_index = 0u;
    uint32_t             pid         = 1u;
    uint32_t             tid         = 1u;
    uint32_t             depth       = 0u;
    ProfilerSpanCategory category    = ProfilerSpanCategory::PPC;
    uint64_t             start_us    = 0ull;
    uint64_t             duration_us = 0ull;
    std::string          name;
};

struct ProfilerCategoryTotals {
    uint64_t span_count = 0ull;
    uint64_t total_us   = 0ull;
};

struct ProfilerTraceStats {
    size_t                                 ring_capacity        = 0u;
    size_t                                 stored_spans         = 0u;
    uint64_t                               total_recorded_spans = 0ull;
    uint64_t                               evicted_spans        = 0ull;
    size_t                                 open_span_depth      = 0u;
    uint32_t                               peak_nesting_depth   = 0u;
    bool                                   ring_wrapped         = false;
    std::array<ProfilerCategoryTotals, 5u> per_category{};
};

class VjMcpFrameProfilerTrace {
public:
    static constexpr size_t kDefaultRingCapacity = 2048u;
    static constexpr size_t kMaxNestingDepth     = 64u;

    explicit VjMcpFrameProfilerTrace(size_t ring_capacity = kDefaultRingCapacity);

    void reset() noexcept;

    // Nested hierarchical span recording (stack-based per profiler instance).
    bool begin_span(
        ProfilerSpanCategory category,
        std::string_view name,
        uint64_t start_us,
        uint32_t frame_index,
        std::string& out_err,
        uint32_t tid = 1u
    );

    bool end_span(uint64_t end_us, std::string& out_err);

    // Direct complete-span recording (ph: "X").
    bool record_complete_span(
        ProfilerSpanCategory category,
        std::string_view name,
        uint64_t start_us,
        uint64_t duration_us,
        uint32_t frame_index,
        uint32_t depth,
        std::string& out_err,
        uint32_t tid = 1u
    );

    [[nodiscard]] size_t open_span_depth() const noexcept { return open_stack_.size(); }
    [[nodiscard]] size_t capacity() const noexcept { return ring_capacity_; }
    [[nodiscard]] size_t stored_span_count() const noexcept { return stored_count_; }

    // Returns stored spans in chronological insertion order (oldest -> newest).
    [[nodiscard]] std::vector<ProfilerTraceSpan> snapshot_spans() const;
    [[nodiscard]] ProfilerTraceStats stats() const noexcept;

    // Chrome trace_event format JSON export: {"displayTimeUnit":"ms","traceEvents":[...]}
    [[nodiscard]] std::string export_chrome_trace_json(size_t max_events = 0u) const;
    [[nodiscard]] static std::string category_to_string(ProfilerSpanCategory cat) noexcept;

private:
    struct OpenSpanFrame {
        ProfilerSpanCategory category    = ProfilerSpanCategory::PPC;
        std::string          name;
        uint64_t             start_us    = 0ull;
        uint32_t             frame_index = 0u;
        uint32_t             tid         = 1u;
        uint32_t             depth       = 0u;
    };

    void push_span_to_ring(const ProfilerTraceSpan& span);
    static std::string json_escape(std::string_view raw);

    size_t                                 ring_capacity_      = kDefaultRingCapacity;
    std::vector<ProfilerTraceSpan>         ring_;
    size_t                                 write_head_         = 0u;
    size_t                                 stored_count_       = 0u;
    uint64_t                               next_seq_id_        = 1ull;
    uint64_t                               total_recorded_     = 0ull;
    uint64_t                               evicted_count_      = 0ull;
    uint32_t                               peak_nesting_depth_ = 0u;
    std::array<ProfilerCategoryTotals, 5u> per_category_{};
    std::vector<OpenSpanFrame>             open_stack_;
};

} // namespace vj::mcp

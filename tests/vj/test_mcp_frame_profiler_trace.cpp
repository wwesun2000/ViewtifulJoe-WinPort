#include "../../src/runtime/vj_mcp_frame_profiler_trace.hpp"

#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check((expr), #expr)

bool has_balanced_json_delimiters(const std::string& json) {
    int brace_depth   = 0;
    int bracket_depth = 0;
    bool in_string    = false;
    bool escaped      = false;
    for (const char ch : json) {
        if (in_string) {
            if (escaped) {
                escaped = false;
            } else if (ch == '\\') {
                escaped = true;
            } else if (ch == '"') {
                in_string = false;
            }
            continue;
        }
        if (ch == '"') {
            in_string = true;
        } else if (ch == '{') {
            ++brace_depth;
        } else if (ch == '}') {
            --brace_depth;
            if (brace_depth < 0) return false;
        } else if (ch == '[') {
            ++bracket_depth;
        } else if (ch == ']') {
            --bracket_depth;
            if (bracket_depth < 0) return false;
        }
    }
    return !in_string && brace_depth == 0 && bracket_depth == 0;
}

} // namespace

int main() {
    using namespace vj::mcp;

    VjMcpFrameProfilerTrace profiler(4u);
    std::string err;

    // 1. Validation & underflow checks
    VJ_CHECK(profiler.capacity() == 4u);
    VJ_CHECK(!profiler.end_span(100ull, err));
    VJ_CHECK(!err.empty());
    VJ_CHECK(!profiler.begin_span(ProfilerSpanCategory::PPC, "", 100ull, 1u, err));

    // 2. Nested begin/end duration balance
    VJ_CHECK(profiler.begin_span(ProfilerSpanCategory::PPC, "frame_tick", 1000ull, 1u, err, 1u));
    VJ_CHECK(profiler.open_span_depth() == 1u);
    // Child cannot start before parent
    VJ_CHECK(!profiler.begin_span(ProfilerSpanCategory::GX, "bad_child", 900ull, 1u, err, 1u));
    VJ_CHECK(profiler.begin_span(ProfilerSpanCategory::GX, "gx_draw_scene", 1200ull, 1u, err, 1u));
    VJ_CHECK(profiler.open_span_depth() == 2u);
    // End timestamp cannot precede start
    VJ_CHECK(!profiler.end_span(1100ull, err));
    VJ_CHECK(profiler.end_span(1800ull, err));
    VJ_CHECK(profiler.open_span_depth() == 1u);

    VJ_CHECK(profiler.begin_span(ProfilerSpanCategory::Audio, "ax_mix_frame", 1850ull, 1u, err, 2u));
    VJ_CHECK(profiler.end_span(2100ull, err));
    VJ_CHECK(profiler.end_span(2500ull, err));
    VJ_CHECK(profiler.open_span_depth() == 0u);

    auto spans = profiler.snapshot_spans();
    VJ_CHECK(spans.size() == 3u);
    VJ_CHECK(spans[0].name == "gx_draw_scene");
    VJ_CHECK(spans[0].duration_us == 600ull);
    VJ_CHECK(spans[0].depth == 1u);
    VJ_CHECK(spans[1].name == "ax_mix_frame");
    VJ_CHECK(spans[1].duration_us == 250ull);
    VJ_CHECK(spans[2].name == "frame_tick");
    VJ_CHECK(spans[2].duration_us == 1500ull);
    VJ_CHECK(spans[2].depth == 0u);

    // 3. Ring capacity eviction (capacity == 4)
    VJ_CHECK(profiler.record_complete_span(ProfilerSpanCategory::L10n, "l10n_overlay\"zh\"", 2600ull, 120ull, 1u, 0u, err));
    VJ_CHECK(profiler.record_complete_span(ProfilerSpanCategory::Present, "dx11_present", 2750ull, 300ull, 1u, 0u, err));
    VJ_CHECK(profiler.record_complete_span(ProfilerSpanCategory::PPC, "frame2_ppc", 16667ull, 800ull, 2u, 0u, err));

    const auto st = profiler.stats();
    VJ_CHECK(st.stored_spans == 4u);
    VJ_CHECK(st.total_recorded_spans == 6ull);
    VJ_CHECK(st.evicted_spans == 2ull);
    VJ_CHECK(st.ring_wrapped);
    VJ_CHECK(st.peak_nesting_depth == 2u);
    VJ_CHECK(st.per_category[static_cast<size_t>(ProfilerSpanCategory::PPC)].span_count == 2ull);
    VJ_CHECK(st.per_category[static_cast<size_t>(ProfilerSpanCategory::PPC)].total_us == 2300ull);

    auto evicted_snap = profiler.snapshot_spans();
    VJ_CHECK(evicted_snap.size() == 4u);
    VJ_CHECK(evicted_snap[0].name == "frame_tick");
    VJ_CHECK(evicted_snap[3].name == "frame2_ppc");

    // 4. Chrome traceEvents JSON well-formedness & max_events window
    const std::string json_all = profiler.export_chrome_trace_json();
    VJ_CHECK(has_balanced_json_delimiters(json_all));
    VJ_CHECK(json_all.find("\"traceEvents\":[") != std::string::npos);
    VJ_CHECK(json_all.find("\"cat\":\"L10n\"") != std::string::npos);
    VJ_CHECK(json_all.find("\"cat\":\"Present\"") != std::string::npos);
    VJ_CHECK(json_all.find("l10n_overlay\\\"zh\\\"") != std::string::npos);
    VJ_CHECK(json_all.find("\"ph\":\"X\"") != std::string::npos);

    const std::string json_tail = profiler.export_chrome_trace_json(2u);
    VJ_CHECK(has_balanced_json_delimiters(json_tail));
    VJ_CHECK(json_tail.find("frame_tick") == std::string::npos);
    VJ_CHECK(json_tail.find("dx11_present") != std::string::npos);
    VJ_CHECK(json_tail.find("frame2_ppc") != std::string::npos);

    profiler.reset();
    VJ_CHECK(profiler.stored_span_count() == 0u);
    VJ_CHECK(profiler.export_chrome_trace_json() == "{\"displayTimeUnit\":\"ms\",\"traceEvents\":[]}");

    std::cout << "VjMcpFrameProfilerTrace tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}

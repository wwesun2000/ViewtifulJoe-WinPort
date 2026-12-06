#include "../../src/runtime/vj_mcp_breakpoint_engine.hpp"

#include <cstdint>
#include <iostream>
#include <string>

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

} // namespace

int main() {
    using namespace vj::mcp;

    VjMcpBreakpointEngine engine;
    std::string err;

    // 1. Validation checks
    VJ_CHECK(engine.add_exec_breakpoint(0x00001000u, "bad_hits", err, 0ull) == 0u);
    VJ_CHECK(!err.empty());
    VJ_CHECK(engine.add_data_watchpoint(0x00020000u, 0u, McpBpWatchAccess::Write, 0xFFu, "bad_sz", err) == 0u);
    VJ_CHECK(engine.add_data_watchpoint(0x00020000u, 4u, McpBpWatchAccess::Write, 0u, "bad_mask", err) == 0u);
    VJ_CHECK(!engine.arm_single_step(0u, err));

    // 2. Conditional execution breakpoint (hit >= 3)
    const uint32_t bp1 = engine.add_exec_breakpoint(0x00001040u, "loop_entry", err, 3ull, false);
    VJ_CHECK(bp1 != 0u);
    VJ_CHECK(err.empty());

    VJ_CHECK(!engine.evaluate_exec(0x00001040u, 1u).has_value());
    VJ_CHECK(!engine.evaluate_exec(0x00001040u, 2u).has_value());
    auto hit3 = engine.evaluate_exec(0x00001040u, 3u);
    VJ_CHECK(hit3.has_value());
    VJ_CHECK(hit3->reason == McpBpBreakReason::ExecBreakpoint);
    VJ_CHECK(hit3->entry_id == bp1);
    VJ_CHECK(hit3->hit_count == 3ull);
    VJ_CHECK(hit3->frame_index == 3u);

    // Non-matching PC does not trigger
    VJ_CHECK(!engine.evaluate_exec(0x00001044u, 4u).has_value());

    // 3. One-shot execution breakpoint auto-disables
    const uint32_t bp2 = engine.add_exec_breakpoint(0x00002000u, "once_hook", err, 1ull, true);
    VJ_CHECK(bp2 != 0u);
    auto once_hit = engine.evaluate_exec(0x00002000u, 5u);
    VJ_CHECK(once_hit.has_value());
    VJ_CHECK(engine.find_exec_breakpoint(bp2) != nullptr);
    VJ_CHECK(!engine.find_exec_breakpoint(bp2)->enabled);
    VJ_CHECK(!engine.evaluate_exec(0x00002000u, 6u).has_value());

    // 4. Masked data watchpoint (only_on_masked_change = true, mask = 0x0000FF00)
    const uint32_t wp1 = engine.add_data_watchpoint(
        0x00030000u,
        4u,
        McpBpWatchAccess::Write,
        0x0000FF00u,
        "flag_byte",
        err,
        true,
        2ull,
        std::nullopt,
        false
    );
    VJ_CHECK(wp1 != 0u);

    // Unmasked bits change only -> masked_old == masked_new -> ignored
    auto w_ign = engine.evaluate_memory_access(
        0x00030000u, 4u, McpBpWatchAccess::Write,
        0x00001200u, 0x000012FFu, 0x00001080u, 10u
    );
    VJ_CHECK(w_ign.empty());

    // Read access does not match Write-only watchpoint
    auto w_rd = engine.evaluate_memory_access(
        0x00030000u, 4u, McpBpWatchAccess::Read,
        0x00001200u, 0x00003400u, 0x00001084u, 11u
    );
    VJ_CHECK(w_rd.empty());

    // Masked change #1 (required_hits == 2 -> increments hit_count to 1, no break yet)
    auto w_chg1 = engine.evaluate_memory_access(
        0x00030000u, 4u, McpBpWatchAccess::Write,
        0x00001200u, 0x00003400u, 0x00001088u, 12u
    );
    VJ_CHECK(w_chg1.empty());
    VJ_CHECK(engine.find_data_watchpoint(wp1)->hit_count == 1ull);

    // Masked change #2 -> triggers break!
    auto w_chg2 = engine.evaluate_memory_access(
        0x00030002u, 2u, McpBpWatchAccess::Write,
        0x00003400u, 0x00005600u, 0x0000108Cu, 13u
    );
    VJ_CHECK(w_chg2.size() == 1u);
    VJ_CHECK(w_chg2[0].reason == McpBpBreakReason::DataWatchpoint);
    VJ_CHECK(w_chg2[0].applied_mask == 0x0000FF00u);
    VJ_CHECK(w_chg2[0].hit_count == 2ull);

    // 5. Watchpoint with expected_masked_value & ReadWrite access
    const uint32_t wp2 = engine.add_data_watchpoint(
        0x00040000u,
        8u,
        McpBpWatchAccess::ReadWrite,
        0x0000000Fu,
        "state_nibble\"quote",
        err,
        false,
        1ull,
        0x0000000Au,
        false
    );
    VJ_CHECK(wp2 != 0u);
    auto w_nomatch = engine.evaluate_memory_access(
        0x00040004u, 4u, McpBpWatchAccess::Read,
        0x00000005u, 0x00000005u, 0x00001100u, 14u
    );
    VJ_CHECK(w_nomatch.empty());
    auto w_match = engine.evaluate_memory_access(
        0x00040004u, 4u, McpBpWatchAccess::Read,
        0x0000000Au, 0x000000FAu, 0x00001104u, 15u
    );
    VJ_CHECK(w_match.size() == 1u);
    VJ_CHECK(w_match[0].entry_id == wp2);

    // 6. Single-step notifications
    VJ_CHECK(engine.arm_single_step(2u, err));
    VJ_CHECK(engine.is_single_step_armed());
    VJ_CHECK(!engine.evaluate_exec(0x00003000u, 16u).has_value());
    VJ_CHECK(engine.single_step_remaining() == 1u);
    auto step_hit = engine.evaluate_exec(0x00003004u, 17u);
    VJ_CHECK(step_hit.has_value());
    VJ_CHECK(step_hit->reason == McpBpBreakReason::SingleStep);
    VJ_CHECK(!engine.is_single_step_armed());

    // 7. Disable & remove cleanup
    VJ_CHECK(engine.set_exec_breakpoint_enabled(bp1, false));
    VJ_CHECK(!engine.evaluate_exec(0x00001040u, 18u).has_value());
    VJ_CHECK(engine.remove_exec_breakpoint(bp1));
    VJ_CHECK(engine.find_exec_breakpoint(bp1) == nullptr);
    VJ_CHECK(engine.set_data_watchpoint_enabled(wp1, false));
    VJ_CHECK(engine.remove_data_watchpoint(wp1));
    VJ_CHECK(engine.find_data_watchpoint(wp1) == nullptr);

    // 8. JSON serialization & escaping
    const std::string state_json = engine.serialize_state_json();
    VJ_CHECK(state_json.find("\"exec_breakpoints\":[") != std::string::npos);
    VJ_CHECK(state_json.find("\"data_watchpoints\":[") != std::string::npos);
    VJ_CHECK(state_json.find("state_nibble\\\"quote") != std::string::npos);
    VJ_CHECK(state_json.find("\"total_step_breaks\":1") != std::string::npos);

    const std::string hist_json = VjMcpBreakpointEngine::serialize_notifications_json(engine.notifications(), 10u);
    VJ_CHECK(hist_json.find("\"reason\":\"data_watchpoint\"") != std::string::npos);
    VJ_CHECK(hist_json.find("\"reason\":\"single_step\"") != std::string::npos);

    const auto st = engine.stats();
    VJ_CHECK(st.total_exec_breaks == 2ull);
    VJ_CHECK(st.total_watch_breaks == 2ull);
    VJ_CHECK(st.total_step_breaks == 1ull);

    std::cout << "VjMcpBreakpointEngine tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}

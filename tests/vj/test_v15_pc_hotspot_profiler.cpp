#include "vj_v15_pc_hotspot_profiler.hpp"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

void expect_true(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "[FAIL] " << msg << "\n";
        ++g_failures;
    }
}

void expect_near(double a, double b, double eps, const char* msg) {
    if (std::fabs(a - b) > eps) {
        std::cerr << "[FAIL] " << msg << " (actual=" << a << ", expected=" << b << ")\n";
        ++g_failures;
    }
}

} // namespace

int main() {
    using namespace vj::runtime;

    VjV15PcHotspotProfiler prof;

    // 1. Disabled by default: zero allocation, zero overhead
    expect_true(!prof.is_enabled(), "disabled by default");
    expect_true(prof.allocated_slots() == 0u, "zero slots allocated when disabled");
    prof.record_pc(0x80010000u);
    prof.record_call(0x80010000u);
    expect_true(prof.total_recorded_insns() == 0u, "disabled record_pc is no-op");

    // 2. Enable and load symbols from JSON file
    const std::string sym_file = "test_v15_tmp_symbols.json";
    {
        std::ofstream out(sym_file);
        out << "{\n  \"entries\": [\"0x80010000\", \"0x80010100\", \"0x80010200\"]\n}\n";
    }
    expect_true(prof.load_symbol_entries_from_json(sym_file), "load symbols from JSON");
    expect_true(prof.symbol_count() == 3u, "3 symbols loaded");

    {
        std::ofstream out(sym_file);
        out << R"({"text_range":["0x80003100","0x80100000"],"symbols":[{"address":2147549184},{"address":"0x80010100"},{"address":2147549696}]})";
    }
    expect_true(prof.load_symbol_entries_from_json(sym_file) && prof.symbol_count() == 3u,
                "read decimal symbol entries and ignore text bounds");
    prof.set_enabled(true);
    expect_true(prof.allocated_slots() == VjV15PcHotspotProfiler::kProfileSlots, "slots allocated on enable");

    // 3. Record PCs inside function ranges and verify merging to function entry
    // Function 0x80010100: 70 insns, 10 calls
    for (int i = 0; i < 50; ++i) prof.record_pc(0x80010104u);
    for (int i = 0; i < 20; ++i) prof.record_pc(0x80010120u);
    for (int i = 0; i < 10; ++i) prof.record_call(0x80010100u);

    // Function 0x80010000: 20 insns, 2 calls
    for (int i = 0; i < 20; ++i) prof.record_pc(0x8001000Cu);
    prof.record_call(0x80010000u);
    prof.record_call(0x80010000u);

    // Function 0x80010200: 10 insns, 1 call
    for (int i = 0; i < 10; ++i) prof.record_pc(0x80010208u);
    prof.record_call(0x80010200u);

    // Out-of-range PC safely ignored
    prof.record_pc(0x80001000u);
    prof.record_pc(0x80300000u);
    expect_true(prof.total_recorded_insns() == 100u, "total recorded insns == 100");

    // 4. Top-N descending order and exact cumulative percentage summing to 100%
    const auto top = prof.top_functions(10u);
    expect_true(top.size() == 3u, "3 hot functions");
    expect_true(top[0].entry_pc == 0x80010100u, "rank 1 is 0x80010100");
    expect_true(top[0].total_insns == 70u && top[0].call_count == 10u, "rank 1 counts");
    expect_near(top[0].share_percent, 70.0, 1e-4, "rank 1 share == 70%");
    expect_near(top[0].cumulative_percent, 70.0, 1e-4, "rank 1 cum == 70%");

    expect_true(top[1].entry_pc == 0x80010000u, "rank 2 is 0x80010000");
    expect_near(top[1].cumulative_percent, 90.0, 1e-4, "rank 2 cum == 90%");

    expect_true(top[2].entry_pc == 0x80010200u, "rank 3 is 0x80010200");
    expect_near(top[2].cumulative_percent, 100.0, 1e-4, "rank 3 cum == 100%");

    // 5. JSON file export
    const std::string json_out = "test_v15_tmp_hotspots.json";
    expect_true(prof.write_json_file(json_out, 2u), "write_json_file succeeds");
    {
        std::ifstream in(json_out);
        std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        expect_true(text.find("\"hot_functions\"") != std::string::npos, "JSON has hot_functions");
        expect_true(text.find("0x80010100") != std::string::npos, "JSON has top function");
        expect_true(text.find("0x80010200") == std::string::npos, "limit=2 trimmed rank 3");
    }
    std::remove(sym_file.c_str());
    std::remove(json_out.c_str());

    if (g_failures != 0) {
        std::cerr << "FAILED with " << g_failures << " assertion(s).\n";
        return 1;
    }
    std::cout << "[PASS] All test_v15_pc_hotspot_profiler assertions passed.\n";
    return 0;
}

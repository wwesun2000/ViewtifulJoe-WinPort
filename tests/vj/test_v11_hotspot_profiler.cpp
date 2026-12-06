#include "../../src/runtime/vj_v11_hotspot_profiler.hpp"

#include <cassert>
#include <cstdint>
#include <iostream>
#include <string>

namespace {

void test_disabled_zero_samples_and_symbol_resolution() {
    vj::VjV11HotspotProfiler prof;
    const char* syms_json = R"([
        {"entry_va":"0x80010000","end_va":"0x80010400","name":"hvqm4_idct_loop"},
        {"entry_va":"0x80020000","end_va":"0x80020200","name":"gx_fifo_submit"},
        {"entry_va":"0x80005000","end_va":"0x80005100","name":"memcpy"}
    ])";
    assert(prof.load_symbols_from_json(syms_json) == 3u);

    // Disabled by default -> zero samples recorded
    assert(!prof.is_enabled());
    for (uint32_t i = 0u; i < 1000u; ++i) {
        prof.sample_if_enabled(0x80010010u);
    }
    assert(prof.total_samples() == 0ull);

    // Enable with stride 10
    prof.set_sample_stride(10u);
    prof.set_enabled(true);
    for (uint32_t i = 0u; i < 700u; ++i) {
        prof.sample_if_enabled(0x80010000u + (i % 64u) * 4u);
    }
    for (uint32_t i = 0u; i < 200u; ++i) {
        prof.sample_if_enabled(0x80020004u);
    }
    for (uint32_t i = 0u; i < 100u; ++i) {
        prof.sample_if_enabled(0x80099990u); // unknown symbol
    }
    assert(prof.total_samples() == 100ull);

    const auto top = prof.compute_top_hotspots(2u);
    assert(top.size() == 2u);
    assert(top[0].symbol_name == "hvqm4_idct_loop");
    assert(top[0].sample_count == 70ull);
    assert(top[1].symbol_name == "gx_fifo_submit");
    assert(top[1].sample_count == 20ull);

    const std::string report = prof.export_json_report(3u);
    assert(report.find("\"hvqm4_idct_loop\"") != std::string::npos);
    assert(report.find("\"sub_0x80099990\"") != std::string::npos);
    assert(report.find("\"total_samples\": 100") != std::string::npos);
}

} // namespace

int main() {
    test_disabled_zero_samples_and_symbol_resolution();
    std::cout << "[PASS] test_v11_hotspot_profiler (all suites passed)\n";
    return 0;
}

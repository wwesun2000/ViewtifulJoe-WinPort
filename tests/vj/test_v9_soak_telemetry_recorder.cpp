#include "../../src/runtime/vj_v9_soak_telemetry_recorder.hpp"

#include <cassert>
#include <filesystem>
#include <iostream>

int main() {
    using namespace vj;

    VjV9SoakTelemetryRecorder rec{};
    for (uint64_t f = 0ull; f < 5000ull; ++f) {
        VjV9SoakFrameSample s{};
        s.frame_index = f;
        s.frame_time_ms = (f % 100ull == 99ull) ? 22.5f : 16.6f;
        s.audio_underruns = (f == 1000ull) ? 1u : 0u;
        s.gx_draw_batches = 120u + static_cast<uint32_t>(f % 40ull);
        s.vfx_bitmask = (f >= 2500ull) ? 0x00200301u : 0x00200300u;
        s.pending_dvd_callbacks = static_cast<uint32_t>(f % 3ull);
        rec.record_frame(s);
    }

    const auto sum = rec.compute_summary();
    assert(sum.total_frames_recorded == 5000ull);
    assert(sum.window_samples == kVjV9SoakRingCapacity);
    assert(sum.total_audio_underruns == 1ull);
    assert(sum.vfx_bitmask_transitions == 1ull);
    assert(sum.p99_frame_time_ms >= 22.0f);
    assert(sum.max_gx_draw_batches == 159u);

    const auto json_p = std::filesystem::temp_directory_path() / "vj_v9_soak_test.json";
    const auto csv_p = std::filesystem::temp_directory_path() / "vj_v9_soak_test.csv";
    {
        assert(rec.write_json_file(json_p.string()));
        assert(rec.write_csv_file(csv_p.string()));
    }
    std::error_code ec;
    std::filesystem::remove(json_p, ec);
    std::filesystem::remove(csv_p, ec);

    std::cout << "[PASS] test_v9_soak_telemetry_recorder (5,000-frame ring soak + JSON/CSV OK)\n";
    return 0;
}

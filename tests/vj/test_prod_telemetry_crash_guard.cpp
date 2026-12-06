#include "vj_prod_telemetry_crash_guard.hpp"

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace {

int g_assertions_passed = 0;
int g_assertions_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_assertions_passed;
    } else {
        ++g_assertions_failed;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check(static_cast<bool>(expr), #expr, __LINE__)

} // namespace

int main() {
    using namespace vj::runtime;

    ProdTelemetryCrashConfig cfg{};
    cfg.build_sha            = "vj-wave6-test";
    cfg.game_id              = "GVFJ08";
    cfg.telemetry_ring_limit = 64u;
    cfg.watchdog_timeout_ms  = 2500ull;

    VjProdTelemetryCrashGuard guard(cfg);

    // 1. Lifecycle FSM & Watchdog Hang Detection
    VJ_CHECK(guard.lifecycle_state() == HostLifeState::Unloaded);
    VJ_CHECK(!guard.transition_state(HostLifeState::Running)); // Must probe & boot first
    VJ_CHECK(guard.transition_state(HostLifeState::Probing));
    VJ_CHECK(guard.transition_state(HostLifeState::Booted));
    VJ_CHECK(guard.transition_state(HostLifeState::Running));

    uint64_t cb_trips = 0ull;
    guard.set_watchdog_callback([&](const HostLifeWatchdogEvent& ev) {
        cb_trips = ev.trip_count;
    });

    // Record 20 telemetry frames
    for (uint64_t f = 1ull; f <= 20ull; ++f) {
        ProdFrameGxSample s{};
        s.frame_index   = f;
        s.frame_ms      = (f == 20ull) ? 24.5 : 16.5;
        s.cpu_ms        = 4.2;
        s.gx_draw_calls = 120u;
        s.gx_fifo_bytes = 32768u;
        VJ_CHECK(guard.record_frame_telemetry(s));
    }

    const ProdTelemetrySummary sum = guard.telemetry_summary();
    VJ_CHECK(sum.total_frames == 20ull);
    VJ_CHECK(sum.window_frames == 20u);
    VJ_CHECK(sum.total_draw_calls == 2400ull);
    VJ_CHECK(sum.total_fifo_bytes == 655360ull);
    VJ_CHECK(sum.peak_frame_ms > 24.0);
    VJ_CHECK(sum.avg_frame_ms > 16.0 && sum.avg_frame_ms < 18.0);

    // Watchdog pauses cleanly in Paused state
    VJ_CHECK(guard.transition_state(HostLifeState::Paused));
    VJ_CHECK(!guard.step_watchdog_ms(5000ull));
    VJ_CHECK(!guard.is_watchdog_tripped());

    // Resume and trip watchdog at 2500ms
    VJ_CHECK(guard.transition_state(HostLifeState::Running));
    VJ_CHECK(!guard.step_watchdog_ms(2000ull));
    VJ_CHECK(guard.step_watchdog_ms(600ull));
    VJ_CHECK(guard.is_watchdog_tripped());
    VJ_CHECK(guard.watchdog_trip_count() == 1ull);
    VJ_CHECK(cb_trips == 1ull);

    // 2. DSI Fault Capture -> 776B Big-Endian OSContext Save/Load -> PII Scrubbing
    ProdPpcRegisterFrame regs{};
    regs.gpr[1]  = kMemGuardCachedBase + 0x00450000u;
    regs.gpr[3]  = 0xDEADBEEFu;
    regs.lr      = kMemGuardCachedBase + 0x00012340u;
    regs.cr      = 0x42000080u;
    regs.fpr[0]  = 3.14159265;
    regs.psf[1]  = -2.5;
    regs.gqr[2]  = 0x00040004u;

    ProdDsiFaultEvent dsi{};
    dsi.fault_vector       = ProdPpcFaultVector::Dsi;
    dsi.fault_pc           = kMemGuardCachedBase + 0x00012384u;
    dsi.dar                = kMemGuardUncachedBase + 0x00001020u;
    dsi.dsisr              = 0x42000000u;
    dsi.is_write_violation = true;
    dsi.raw_note           = "Crash loading save from C:\\Users\\Alice\\Documents\\vj.sav"; // ngc-audit: allow-drive-path
    dsi.raw_extra_log      = "Contact alice.dev@example.com or \\\\filesrv\\builds\\vj and /home/alice/logs/run.log";

    const ProdCrashBundle bundle = guard.capture_fault_and_build_bundle(dsi, regs);
    VJ_CHECK(bundle.ok);
    VJ_CHECK(bundle.os_context_saved);
    VJ_CHECK(bundle.pii_clean);
    VJ_CHECK(bundle.total_redactions >= 4u);
    VJ_CHECK(bundle.fault_region == MemGuardRegion::Mem1Uncached);
    VJ_CHECK(!VjProdTelemetryCrashGuard::contains_unredacted_pii(bundle.sanitized_text_report));
    VJ_CHECK(!VjProdTelemetryCrashGuard::contains_unredacted_pii(bundle.sanitized_json_bundle));
    VJ_CHECK(bundle.sanitized_json_bundle.find("Alice") == std::string::npos);
    VJ_CHECK(bundle.sanitized_json_bundle.find("alice.dev@example.com") == std::string::npos);
    VJ_CHECK(bundle.sanitized_json_bundle.find("<REDACTED_PATH>") != std::string::npos);
    VJ_CHECK(bundle.sanitized_json_bundle.find("<REDACTED_EMAIL>") != std::string::npos);
    VJ_CHECK(bundle.sanitized_json_bundle.find("<REDACTED_UNC>") != std::string::npos);
    VJ_CHECK(bundle.sanitized_json_bundle.find("<REDACTED_HOME>") != std::string::npos);

    // Round-trip verify 776B Big-Endian OSContext
    ProdPpcRegisterFrame decoded_regs{};
    VJ_CHECK(VjProdTelemetryCrashGuard::load_os_context_be(bundle.os_context_be, decoded_regs));
    VJ_CHECK(decoded_regs.gpr[1] == regs.gpr[1]);
    VJ_CHECK(decoded_regs.gpr[3] == 0xDEADBEEFu);
    VJ_CHECK(decoded_regs.srr0 == dsi.fault_pc);
    VJ_CHECK(decoded_regs.gqr[2] == 0x00040004u);
    VJ_CHECK(std::abs(decoded_regs.fpr[0] - 3.14159265) < 1e-9);
    VJ_CHECK(std::abs(decoded_regs.psf[1] - (-2.5)) < 1e-9);

    // 3. Emit crash bundle files & verify clean stream teardown before remove()
    const std::filesystem::path out_dir =
        std::filesystem::temp_directory_path() / "vj_prod_telemetry_crash_guard_test";
    std::filesystem::path json_path{};
    std::filesystem::path txt_path{};
    std::string io_err{};
    VJ_CHECK(guard.write_crash_bundle_files(out_dir, "dsi_crash_001", bundle, json_path, txt_path, io_err));
    VJ_CHECK(std::filesystem::exists(json_path));
    VJ_CHECK(std::filesystem::exists(txt_path));

    // Read back and explicitly close streams before removing files
    {
        std::ifstream jfs(json_path, std::ios::binary);
        VJ_CHECK(jfs.is_open());
        std::string content((std::istreambuf_iterator<char>(jfs)), std::istreambuf_iterator<char>());
        jfs.close();
        VJ_CHECK(content.find("\"fault_vector\": \"DSI\"") != std::string::npos);
    }

    std::error_code rm_ec{};
    VJ_CHECK(std::filesystem::remove(json_path, rm_ec) && !rm_ec);
    VJ_CHECK(std::filesystem::remove(txt_path, rm_ec) && !rm_ec);
    std::filesystem::remove_all(out_dir, rm_ec);

    VJ_CHECK(guard.transition_state(HostLifeState::Shutdown));
    VJ_CHECK(guard.captured_fault_count() == 1ull);

    std::cout << "test_prod_telemetry_crash_guard: passed=" << g_assertions_passed
              << " failed=" << g_assertions_failed << "\n";
    return (g_assertions_failed == 0 && g_assertions_passed >= 26) ? 0 : 1;
}

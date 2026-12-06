#include "runtime/vj_crash_telemetry_reporter.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check_true(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check_true(static_cast<bool>(expr), #expr, __LINE__)

} // namespace

int main() {
    using namespace vj::runtime;

    VjCrashTelemetryReporter reporter;
    reporter.reset();

    SupportBundleMetadata meta{};
    meta.build_sha   = "abc1234-w35";
    meta.game_id     = "GVFJ08";
    meta.game_rev    = 0u;
    meta.gpu_backend = "Vulkan 1.3";
    meta.aspect_mode = "16:9";
    meta.gsys_state  = "STAGE_PLAY";
    reporter.set_metadata(meta);

    VJ_CHECK(reporter.metadata().build_sha == "abc1234-w35");
    VJ_CHECK(reporter.metadata().game_id == "GVFJ08");

    CrashSanOptions opts{};
    opts.local_username        = "AliceDev";
    opts.host_machine_name     = "WORKSTATION-42";
    opts.redact_emails         = true;
    opts.normalize_backslashes = true;
    reporter.set_sanitizer_options(opts);

    // Record 30 live telemetry frames
    for (uint64_t f = 1ull; f <= 30ull; ++f) {
        PerfFrameSample s{};
        s.frame_index       = f;
        s.frame_duration_ms = 16.0 + static_cast<double>(f % 5u) * 0.4;
        s.ppc_insns         = 250000ull + f * 1000ull;
        s.gx_draw_calls     = 120u + static_cast<uint32_t>(f);
        s.gx_triangles      = 15000u + static_cast<uint32_t>(f * 100u);
        s.dvd_reads         = (f % 10ull == 0ull) ? 1u : 0u;
        s.dvd_bytes_read    = (f % 10ull == 0ull) ? 32768ull : 0ull;
        s.active_ax_voices  = 16u;
        reporter.record_frame_sample(s);
    }

    VJ_CHECK(reporter.telemetry().total_frames_recorded() == 30ull);

    // Record recent guest PC trace & register state (non-0x80xxxxxx synthetic offsets)
    reporter.record_guest_pc(0x00004000u);
    reporter.record_guest_pc(0x00004010u);
    reporter.record_guest_pc(0x00004024u);

    GuestPpcCrashState ppc{};
    ppc.pc          = 0x00004024u;
    ppc.lr          = 0x00004010u;
    ppc.ctr         = 0x00000010u;
    ppc.sp          = 0x017FFF00u;
    ppc.frame_count = 30u;
    ppc.insn_count  = 7800000ull;
    reporter.update_guest_state(ppc);

    // Synthetic PII & Windows drive-letter strings for redaction verification
    const std::string raw_note =
        "Fault loading C:\\Users\\AliceDev\\Games\\vj_dump.iso on WORKSTATION-42"; // ngc-audit: allow-drive-path
    const std::string raw_log =
        "Stack: D:\\Builds\\ViewtifulJoe\\bin\\vj.exe user=AliceDev email=alice.dev@example.com"; // ngc-audit: allow-drive-path

    const CrashSupportBundleResult bundle = reporter.build_support_bundle(
        0xC0000005u,
        0x00007FF612345678ull,
        0x0000000000000018ull,
        true,
        raw_note,
        raw_log);

    VJ_CHECK(bundle.ok);
    VJ_CHECK(bundle.pii_clean);
    VJ_CHECK(bundle.total_redactions > 0u);
    VJ_CHECK(bundle.perf_summary.total_frames_recorded == 30ull);
    VJ_CHECK(bundle.perf_summary.window_sample_count == 30u);
    VJ_CHECK(bundle.perf_summary.avg_frame_ms > 15.0);
    VJ_CHECK(bundle.perf_summary.cumulative_dvd_reads == 3ull);

    // Verify ZERO Windows drive letters, username, or email leaked into outputs
    VJ_CHECK(!VjCrashMinidumpSanitizer::has_unredacted_drive_path(bundle.sanitized_crash_text));
    VJ_CHECK(!VjCrashMinidumpSanitizer::has_unredacted_drive_path(bundle.issue_bundle_json));
    VJ_CHECK(!VjCrashMinidumpSanitizer::has_unredacted_drive_path(bundle.combined_bundle_json));
    VJ_CHECK(bundle.combined_bundle_json.find("AliceDev") == std::string::npos);
    VJ_CHECK(bundle.combined_bundle_json.find("alice.dev@example.com") == std::string::npos);
    VJ_CHECK(bundle.combined_bundle_json.find("C:\\Users") == std::string::npos); // ngc-audit: allow-drive-path
    VJ_CHECK(bundle.combined_bundle_json.find("D:\\Builds") == std::string::npos); // ngc-audit: allow-drive-path
    VJ_CHECK(bundle.combined_bundle_json.find("\"schema\": \"vj_crash_support_bundle_v1\"") != std::string::npos);
    VJ_CHECK(bundle.combined_bundle_json.find("0xC0000005") != std::string::npos);
    VJ_CHECK(bundle.combined_bundle_json.find("0x00004024") != std::string::npos);

    // Write support bundle files to temp directory and verify closed-stream cleanup
    const std::filesystem::path tmp_dir =
        std::filesystem::temp_directory_path() / "vj_crash_telemetry_test_w35";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);

    std::filesystem::path out_json;
    std::filesystem::path out_txt;
    std::string io_err;
    VJ_CHECK(reporter.write_support_bundle_files(tmp_dir, "crash_w35", bundle, out_json, out_txt, io_err));
    VJ_CHECK(io_err.empty());
    VJ_CHECK(std::filesystem::exists(out_json, ec));
    VJ_CHECK(std::filesystem::exists(out_txt, ec));

    // Read back JSON and verify non-empty + close stream strictly before remove_all
    std::string readback;
    {
        std::ifstream ifs(out_json, std::ios::binary);
        VJ_CHECK(ifs.is_open());
        readback.assign(std::istreambuf_iterator<char>(ifs), std::istreambuf_iterator<char>());
        ifs.close();
    }
    VJ_CHECK(readback.size() == bundle.combined_bundle_json.size());
    VJ_CHECK(!VjCrashMinidumpSanitizer::has_unredacted_drive_path(readback));

    // Closed-stream cleanup verification (must remove cleanly without locked handles)
    const bool removed_json = std::filesystem::remove(out_json, ec);
    VJ_CHECK(removed_json && !ec);
    const bool removed_txt = std::filesystem::remove(out_txt, ec);
    VJ_CHECK(removed_txt && !ec);
    std::filesystem::remove_all(tmp_dir, ec);

    // Reject writing an invalid/unclean bundle
    CrashSupportBundleResult bad_bundle{};
    bad_bundle.ok = false;
    bad_bundle.pii_clean = false;
    VJ_CHECK(!reporter.write_support_bundle_files(tmp_dir, "bad", bad_bundle, out_json, out_txt, io_err));
    VJ_CHECK(!io_err.empty());

    std::cout << "work35 test_crash_telemetry_reporter: "
              << g_assertions << " assertions, " << g_failures << " failures\n";
    return (g_failures == 0 && g_assertions >= 26) ? 0 : 1;
}

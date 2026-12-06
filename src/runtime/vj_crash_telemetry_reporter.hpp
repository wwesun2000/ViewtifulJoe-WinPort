#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Heavy Telemetry, Minidump Sanitizer & Support
// Bundle Builder
// Combines live frame perf stats (VjPerfTelemetry), crash register capture
// (VjCrashDumpHandler), and PII/drive-letter stripping (VjCrashMinidumpSanitizer)
// into reproducible, zero-PII bug-report bundles.
// Standalone C++20, zero Win32 header dependency.
// ============================================================================

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "vj_crash_dump_handler.hpp"
#include "vj_crash_minidump_sanitizer.hpp"
#include "vj_perf_telemetry.hpp"

namespace vj::runtime {

struct SupportBundleMetadata {
    std::string build_sha   = "vj-recomp-dev";
    std::string game_id     = "GVFJ08";
    uint8_t     game_rev    = 0u;
    std::string gpu_backend = "Vulkan 1.3";
    std::string aspect_mode = "16:9";
    std::string gsys_state  = "RUNNING";
};

struct CrashSupportBundleResult {
    bool               ok                       = false;
    bool               pii_clean                = false;
    uint32_t           total_redactions         = 0u;
    PerfTelemetrySummary perf_summary{};
    std::string        sanitized_crash_text{};
    std::string        issue_bundle_json{};
    std::string        combined_bundle_json{};
    std::string        error_message{};
};

class VjCrashTelemetryReporter {
public:
    VjCrashTelemetryReporter() = default;
    ~VjCrashTelemetryReporter() = default;

    VjCrashTelemetryReporter(const VjCrashTelemetryReporter&) = delete;
    VjCrashTelemetryReporter& operator=(const VjCrashTelemetryReporter&) = delete;

    void reset();

    void set_metadata(const SupportBundleMetadata& meta);
    [[nodiscard]] const SupportBundleMetadata& metadata() const noexcept { return meta_; }

    void set_sanitizer_options(const CrashSanOptions& opts);
    [[nodiscard]] const CrashSanOptions& sanitizer_options() const noexcept { return san_opts_; }

    // Live hot-path delegation into telemetry ring and crash PC trace.
    void record_frame_sample(const PerfFrameSample& sample) noexcept;
    void record_guest_pc(uint32_t pc) noexcept;
    void update_guest_state(const GuestPpcCrashState& state) noexcept;

    // Captures live perf summary + crash context + sanitized PII-free diagnostic bundle.
    [[nodiscard]] CrashSupportBundleResult build_support_bundle(
        uint32_t fault_code,
        uint64_t native_fault_ip,
        uint64_t native_fault_addr,
        bool is_write_violation,
        std::string_view raw_diagnostic_note,
        std::string_view raw_extra_log = {}) const;

    // Writes the combined JSON bundle and sanitized crash text report to disk,
    // strictly closing all file streams before returning.
    [[nodiscard]] bool write_support_bundle_files(
        const std::filesystem::path& output_dir,
        std::string_view bundle_stem,
        const CrashSupportBundleResult& bundle,
        std::filesystem::path& out_json_path,
        std::filesystem::path& out_text_path,
        std::string& out_err) const;

    [[nodiscard]] VjPerfTelemetry& telemetry() noexcept { return telemetry_; }
    [[nodiscard]] const VjPerfTelemetry& telemetry() const noexcept { return telemetry_; }
    [[nodiscard]] VjCrashDumpHandler& crash_handler() noexcept { return crash_handler_; }
    [[nodiscard]] const VjCrashDumpHandler& crash_handler() const noexcept { return crash_handler_; }

private:
    static std::string hex_u32(uint32_t v);
    static std::string hex_u64(uint64_t v);

    SupportBundleMetadata meta_{};
    CrashSanOptions       san_opts_{};
    VjPerfTelemetry       telemetry_{};
    VjCrashDumpHandler    crash_handler_{};
};

} // namespace vj::runtime

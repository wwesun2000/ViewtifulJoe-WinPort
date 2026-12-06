#include "vj_crash_telemetry_reporter.hpp"

#include <cstdio>
#include <fstream>
#include <sstream>

namespace vj::runtime {

void VjCrashTelemetryReporter::reset() {
    telemetry_.reset();
    crash_handler_.clear_pc_ring();
    crash_handler_.set_last_guest_state(GuestPpcCrashState{});
    meta_     = SupportBundleMetadata{};
    san_opts_ = CrashSanOptions{};
    crash_handler_.set_runtime_metadata(
        meta_.gpu_backend, meta_.aspect_mode, meta_.game_id, meta_.game_rev, meta_.build_sha);
}

void VjCrashTelemetryReporter::set_metadata(const SupportBundleMetadata& meta) {
    meta_ = meta;
    crash_handler_.set_runtime_metadata(
        meta_.gpu_backend, meta_.aspect_mode, meta_.game_id, meta_.game_rev, meta_.build_sha);
}

void VjCrashTelemetryReporter::set_sanitizer_options(const CrashSanOptions& opts) {
    san_opts_ = opts;
}

void VjCrashTelemetryReporter::record_frame_sample(const PerfFrameSample& sample) noexcept {
    telemetry_.record_frame(sample);
}

void VjCrashTelemetryReporter::record_guest_pc(uint32_t pc) noexcept {
    crash_handler_.record_guest_pc(pc);
}

void VjCrashTelemetryReporter::update_guest_state(const GuestPpcCrashState& state) noexcept {
    crash_handler_.set_last_guest_state(state);
}

CrashSupportBundleResult VjCrashTelemetryReporter::build_support_bundle(
    uint32_t fault_code,
    uint64_t native_fault_ip,
    uint64_t native_fault_addr,
    bool is_write_violation,
    std::string_view raw_diagnostic_note,
    std::string_view raw_extra_log) const {
    CrashSupportBundleResult result{};

    // 1. Summarize live frame performance telemetry.
    result.perf_summary = telemetry_.summarize();
    const std::string perf_json = VjPerfTelemetry::format_summary_json(result.perf_summary);

    // 2. Sanitize diagnostic note and build CrashReportContext.
    const CrashSanTextResult note_san = VjCrashMinidumpSanitizer::sanitize_text(raw_diagnostic_note, san_opts_);
    const std::string handler_san_note = VjCrashDumpHandler::sanitize_diagnostic_text(note_san.sanitized);

    const CrashReportContext ctx = crash_handler_.build_context(
        fault_code,
        native_fault_ip,
        native_fault_addr,
        is_write_violation,
        handler_san_note);

    const std::string raw_crash_text = VjCrashDumpHandler::format_crash_report_text(ctx);
    const CrashSanTextResult crash_text_san = VjCrashMinidumpSanitizer::sanitize_text(raw_crash_text, san_opts_);
    result.sanitized_crash_text = crash_text_san.sanitized;

    // 3. Build GitHub Issue diagnostic bundle via VjCrashMinidumpSanitizer.
    std::string combined_log = result.sanitized_crash_text;
    if (!raw_extra_log.empty()) {
        combined_log += "\n--- EXTRA DIAGNOSTIC LOG ---\n";
        combined_log += raw_extra_log;
    }

    CrashSanIssueBundle issue_in{};
    issue_in.build_sha          = meta_.build_sha;
    issue_in.game_id            = meta_.game_id;
    issue_in.ppc_pc             = ctx.ppc.pc;
    issue_in.ppc_lr             = ctx.ppc.lr;
    issue_in.ppc_sp             = ctx.ppc.sp;
    issue_in.gsys_state         = meta_.gsys_state;
    issue_in.raw_diagnostic_log = combined_log;

    CrashSanTextResult log_stats{};
    result.issue_bundle_json = VjCrashMinidumpSanitizer::format_issue_bundle_json(
        issue_in, san_opts_, &log_stats);

    result.total_redactions = note_san.total_redactions +
                              crash_text_san.total_redactions +
                              log_stats.total_redactions;

    // 4. Assemble combined reproducible support bundle JSON.
    std::ostringstream oss;
    oss << "{\n";
    oss << "  \"schema\": \"vj_crash_support_bundle_v1\",\n";
    oss << "  \"build_sha\": \"" << VjCrashMinidumpSanitizer::escape_json_string(meta_.build_sha) << "\",\n";
    oss << "  \"game_id\": \"" << VjCrashMinidumpSanitizer::escape_json_string(meta_.game_id) << "\",\n";
    oss << "  \"gpu_backend\": \"" << VjCrashMinidumpSanitizer::escape_json_string(meta_.gpu_backend) << "\",\n";
    oss << "  \"aspect_mode\": \"" << VjCrashMinidumpSanitizer::escape_json_string(meta_.aspect_mode) << "\",\n";
    oss << "  \"gsys_state\": \"" << VjCrashMinidumpSanitizer::escape_json_string(meta_.gsys_state) << "\",\n";
    oss << "  \"fault\": {\n";
    oss << "    \"code\": \"" << hex_u32(fault_code) << "\",\n";
    oss << "    \"name\": \"" << VjCrashMinidumpSanitizer::escape_json_string(
            VjCrashDumpHandler::exception_code_name(fault_code)) << "\",\n";
    oss << "    \"native_fault_ip\": \"" << hex_u64(native_fault_ip) << "\",\n";
    oss << "    \"native_fault_addr\": \"" << hex_u64(native_fault_addr) << "\",\n";
    oss << "    \"is_write_violation\": " << (is_write_violation ? "true" : "false") << ",\n";
    oss << "    \"note\": \"" << VjCrashMinidumpSanitizer::escape_json_string(handler_san_note) << "\"\n";
    oss << "  },\n";
    oss << "  \"ppc\": {\n";
    oss << "    \"pc\": \"" << hex_u32(ctx.ppc.pc) << "\",\n";
    oss << "    \"lr\": \"" << hex_u32(ctx.ppc.lr) << "\",\n";
    oss << "    \"ctr\": \"" << hex_u32(ctx.ppc.ctr) << "\",\n";
    oss << "    \"sp\": \"" << hex_u32(ctx.ppc.sp) << "\",\n";
    oss << "    \"frame_count\": " << ctx.ppc.frame_count << ",\n";
    oss << "    \"insn_count\": " << ctx.ppc.insn_count << ",\n";
    oss << "    \"recent_pcs\": [";
    for (std::size_t i = 0u; i < ctx.recent_guest_pcs.size(); ++i) {
        if (i > 0u) oss << ", ";
        oss << "\"" << hex_u32(ctx.recent_guest_pcs[i]) << "\"";
    }
    oss << "]\n";
    oss << "  },\n";
    oss << "  \"sanitization\": {\n";
    oss << "    \"total_redactions\": " << result.total_redactions << "\n";
    oss << "  },\n";
    oss << "  \"perf_telemetry\": " << perf_json << ",\n";
    oss << "  \"issue_bundle\": " << result.issue_bundle_json << "\n";
    oss << "}\n";

    result.combined_bundle_json = oss.str();

    // 5. Final strict PII/drive-letter verification on all exported strings.
    const bool drive_leak =
        VjCrashMinidumpSanitizer::has_unredacted_drive_path(result.sanitized_crash_text) ||
        VjCrashMinidumpSanitizer::has_unredacted_drive_path(result.issue_bundle_json) ||
        VjCrashMinidumpSanitizer::has_unredacted_drive_path(result.combined_bundle_json);
    result.pii_clean = !drive_leak;
    result.ok        = result.pii_clean;
    if (!result.pii_clean) {
        result.error_message = "Sanitization audit detected an unredacted drive path";
    }
    return result;
}

bool VjCrashTelemetryReporter::write_support_bundle_files(
    const std::filesystem::path& output_dir,
    std::string_view bundle_stem,
    const CrashSupportBundleResult& bundle,
    std::filesystem::path& out_json_path,
    std::filesystem::path& out_text_path,
    std::string& out_err) const {
    if (!bundle.ok || !bundle.pii_clean) {
        out_err = "Refusing to write unsanitized or invalid support bundle";
        return false;
    }

    const std::string stem = bundle_stem.empty() ? "vj_support_bundle" : std::string(bundle_stem);
    std::error_code ec;
    std::filesystem::create_directories(output_dir, ec);
    if (ec) {
        out_err = "Failed to create output directory: " + ec.message();
        return false;
    }

    out_json_path = output_dir / (stem + ".json");
    out_text_path = output_dir / (stem + ".txt");

    {
        std::ofstream jfs(out_json_path, std::ios::binary | std::ios::trunc);
        if (!jfs.is_open()) {
            out_err = "Failed to open JSON bundle file for writing";
            return false;
        }
        jfs.write(bundle.combined_bundle_json.data(),
                  static_cast<std::streamsize>(bundle.combined_bundle_json.size()));
        jfs.flush();
        if (!jfs.good()) {
            out_err = "Failed to write JSON bundle file";
            jfs.close();
            return false;
        }
        jfs.close();
    }

    {
        std::ofstream tfs(out_text_path, std::ios::binary | std::ios::trunc);
        if (!tfs.is_open()) {
            out_err = "Failed to open text crash report file for writing";
            return false;
        }
        tfs.write(bundle.sanitized_crash_text.data(),
                  static_cast<std::streamsize>(bundle.sanitized_crash_text.size()));
        tfs.flush();
        if (!tfs.good()) {
            out_err = "Failed to write text crash report file";
            tfs.close();
            return false;
        }
        tfs.close();
    }

    out_err.clear();
    return true;
}

std::string VjCrashTelemetryReporter::hex_u32(uint32_t v) {
    char buf[16]{};
    std::snprintf(buf, sizeof(buf), "0x%08X", static_cast<unsigned int>(v));
    return std::string(buf);
}

std::string VjCrashTelemetryReporter::hex_u64(uint64_t v) {
    char buf[24]{};
    std::snprintf(buf, sizeof(buf), "0x%016llX", static_cast<unsigned long long>(v));
    return std::string(buf);
}

} // namespace vj::runtime

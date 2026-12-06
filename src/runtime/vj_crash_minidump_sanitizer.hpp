#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room PII-Free Crash Minidump &
// GitHub Issue Diagnostic Bundle Sanitizer
// Standalone C++20; uses distinct CrashSan* identifiers.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vj::runtime {

struct CrashSanOptions {
    std::string local_username;
    std::string host_machine_name;
    bool redact_emails = true;
    bool normalize_backslashes = true;
};

struct CrashSanTextResult {
    std::string sanitized;
    uint32_t user_home_redactions = 0u;
    uint32_t drive_root_redactions = 0u;
    uint32_t username_redactions = 0u;
    uint32_t email_redactions = 0u;
    uint32_t total_redactions = 0u;
};

struct CrashSanIssueBundle {
    std::string build_sha;
    std::string game_id;
    uint32_t ppc_pc = 0u;
    uint32_t ppc_lr = 0u;
    uint32_t ppc_sp = 0u;
    std::string gsys_state;
    std::string raw_diagnostic_log;
};

class VjCrashMinidumpSanitizer {
public:
    [[nodiscard]] static CrashSanTextResult sanitize_text(
        std::string_view input,
        const CrashSanOptions& opts = CrashSanOptions{}
    );

    [[nodiscard]] static bool has_unredacted_drive_path(std::string_view text) noexcept;

    [[nodiscard]] static std::string escape_json_string(std::string_view text);

    [[nodiscard]] static std::string format_issue_bundle_json(
        const CrashSanIssueBundle& bundle,
        const CrashSanOptions& opts = CrashSanOptions{},
        CrashSanTextResult* out_log_stats = nullptr
    );
};

} // namespace vj::runtime

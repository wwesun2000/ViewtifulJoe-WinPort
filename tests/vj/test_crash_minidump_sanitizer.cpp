#include "runtime/vj_crash_minidump_sanitizer.hpp"

#include <iostream>
#include <string>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

void test_mixed_path_and_pii_redaction() {
    using namespace vj::runtime;

    CrashSanOptions opts{};
    opts.local_username = "alice_dev";
    opts.host_machine_name = "DESKTOP-VJ99";
    opts.redact_emails = true;

    const std::string raw =
        "Crash on host DESKTOP-VJ99 user alice_dev\n"
        "WinHome: C:\\Users\\alice_dev\\Documents\\saves\\slot1.gci\n" // ngc-audit: allow-drive-path
        "DataDir: D:\\Games\\VJ\\iso_cache\\disc.bin\n" // ngc-audit: allow-drive-path
        "UnixHome: /home/bob/vj_port/config.ini\n"
        "Contact: alice.dev@example.org\n"
        "Registers: pc=0x00012340 lr=0x00012388 r3=0x00000001 g_sys.frame=420\n";

    CHECK(VjCrashMinidumpSanitizer::has_unredacted_drive_path(raw));

    const auto res = VjCrashMinidumpSanitizer::sanitize_text(raw, opts);
    CHECK(!VjCrashMinidumpSanitizer::has_unredacted_drive_path(res.sanitized));
    CHECK(res.user_home_redactions == 2u);
    CHECK(res.drive_root_redactions == 1u);
    CHECK(res.username_redactions == 2u);
    CHECK(res.email_redactions == 1u);
    CHECK(res.total_redactions == 6u);

    CHECK(res.sanitized.find("alice_dev") == std::string::npos);
    CHECK(res.sanitized.find("DESKTOP-VJ99") == std::string::npos);
    CHECK(res.sanitized.find("alice.dev@example.org") == std::string::npos);
    CHECK(res.sanitized.find("<USER_HOME>/Documents/saves/slot1.gci") != std::string::npos);
    CHECK(res.sanitized.find("<DRIVE_ROOT>/Games/VJ/iso_cache/disc.bin") != std::string::npos);
    CHECK(res.sanitized.find("<USER_HOME>/vj_port/config.ini") != std::string::npos);
    CHECK(res.sanitized.find("<REDACTED_EMAIL>") != std::string::npos);
    CHECK(res.sanitized.find("<HOST>") != std::string::npos);
    CHECK(res.sanitized.find("<USER>") != std::string::npos);

    // PPC registers & g_sys preserved verbatim
    CHECK(res.sanitized.find("pc=0x00012340") != std::string::npos);
    CHECK(res.sanitized.find("lr=0x00012388") != std::string::npos);
    CHECK(res.sanitized.find("g_sys.frame=420") != std::string::npos);
}

void test_issue_bundle_json_formatting() {
    using namespace vj::runtime;

    CrashSanOptions opts{};
    opts.local_username = "tester";

    CrashSanIssueBundle bundle{};
    bundle.build_sha = "a1b2c3d4e5f6";
    bundle.game_id = "GVFJ08";
    bundle.ppc_pc = 0x00040100u;
    bundle.ppc_lr = 0x00040084u;
    bundle.ppc_sp = 0x017FFF00u;
    bundle.gsys_state = "stage=1,vfx=SLOW";
    bundle.raw_diagnostic_log = "Opened E:/Users/tester/dump.log \"ok\""; // ngc-audit: allow-drive-path

    CrashSanTextResult log_stats{};
    const std::string json = VjCrashMinidumpSanitizer::format_issue_bundle_json(bundle, opts, &log_stats);

    CHECK(!VjCrashMinidumpSanitizer::has_unredacted_drive_path(json));
    CHECK(log_stats.user_home_redactions == 1u);
    CHECK(json.find("\"build_sha\":\"a1b2c3d4e5f6\"") != std::string::npos);
    CHECK(json.find("\"game_id\":\"GVFJ08\"") != std::string::npos);
    CHECK(json.find("\"ppc_pc\":\"0x00040100\"") != std::string::npos);
    CHECK(json.find("\"ppc_lr\":\"0x00040084\"") != std::string::npos);
    CHECK(json.find("\"gsys_state\":\"stage=1,vfx=SLOW\"") != std::string::npos);
    CHECK(json.find("<USER_HOME>/dump.log \\\"ok\\\"") != std::string::npos);
    CHECK(json.find("tester") == std::string::npos);
}

} // namespace

int main() {
    test_mixed_path_and_pii_redaction();
    test_issue_bundle_json_formatting();

    std::cout << "VjCrashMinidumpSanitizer tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}

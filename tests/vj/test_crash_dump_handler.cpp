#include "vj_crash_dump_handler.hpp"

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

namespace {

int g_passed = 0;
int g_failed = 0;

void check_impl(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define CHECK(expr) check_impl((expr), #expr, __LINE__)

void test_path_and_iso_redaction() {
    using namespace vj::runtime;

    // Construct synthetic Windows drive & UNC paths dynamically to keep source free of local path literals.
    const std::string win_iso =
        std::string("C") + ":" + "\\" + "Users" + "\\" + "tester" + "\\" + "Games" + "\\" + "vj_disc.iso";
    const std::string win_fwd =
        std::string("G") + ":/MyDrive/Backup/game_image.gcm";
    const std::string unc_path =
        std::string("\\") + "\\" + "nas01" + "\\" + "roms" + "\\" + "boot.dol";
    const std::string posix_home = "/home/developer/roms/stage00.bkr";
    const std::string bare_asset = "failed loading title00.dat and st000mes.eff";

    const std::string red1 = VjCrashDumpHandler::sanitize_diagnostic_text("ISO=" + win_iso + " ok");
    CHECK(red1.find("<REDACTED_DRIVE_PATH>") != std::string::npos);
    CHECK(red1.find("tester") == std::string::npos);
    CHECK(red1.find(".iso") == std::string::npos);

    const std::string red2 = VjCrashDumpHandler::sanitize_diagnostic_text("Path " + win_fwd);
    CHECK(red2.find("<REDACTED_DRIVE_PATH>") != std::string::npos);
    CHECK(red2.find(".gcm") == std::string::npos);

    const std::string red3 = VjCrashDumpHandler::sanitize_diagnostic_text("Share " + unc_path);
    CHECK(red3.find("<REDACTED_UNC_PATH>") != std::string::npos);
    CHECK(red3.find("nas01") == std::string::npos);

    const std::string red4 = VjCrashDumpHandler::sanitize_diagnostic_text("Home " + posix_home);
    CHECK(red4.find("<REDACTED_USER_PATH>") != std::string::npos);
    CHECK(red4.find("developer") == std::string::npos);

    const std::string red5 = VjCrashDumpHandler::sanitize_diagnostic_text(bare_asset);
    CHECK(red5.find("<REDACTED_DISC_ASSET>") != std::string::npos);
    CHECK(red5.find("title00.dat") == std::string::npos);
    CHECK(red5.find("st000mes.eff") == std::string::npos);
}

void test_pc_ring_wrap_and_report_formatting() {
    using namespace vj::runtime;
    VjCrashDumpHandler handler;

    CHECK(handler.install_native_handler(true));
    CHECK(handler.is_native_handler_installed());

    constexpr uint32_t kMem1Base = (uint32_t{1u} << 31u);

    // Record 80 guest PCs -> ring capacity is 64, so oldest retained is #16 and newest is #79
    for (uint32_t i = 0u; i < 80u; ++i) {
        handler.record_guest_pc(kMem1Base | (0x00004000u + i * 4u));
    }

    const auto pcs = handler.snapshot_recent_pcs();
    CHECK(pcs.size() == VjCrashDumpHandler::kPcRingCapacity);
    CHECK(pcs.front() == (kMem1Base | (0x00004000u + 16u * 4u)));
    CHECK(pcs.back()  == (kMem1Base | (0x00004000u + 79u * 4u)));

    GuestPpcCrashState ppc;
    ppc.pc          = pcs.back();
    ppc.lr          = kMem1Base | 0x000E1D58u;
    ppc.ctr         = 0x0000002Au;
    ppc.sp          = kMem1Base | 0x017FFF00u;
    ppc.cr          = 0x24000082u;
    ppc.xer         = 0x00000000u;
    ppc.frame_count = 1234u;
    ppc.insn_count  = 987654321ull;
    for (size_t i = 0u; i < ppc.r3_to_r12.size(); ++i) {
        ppc.r3_to_r12[i] = 0x1000u + static_cast<uint32_t>(i);
    }

    handler.set_runtime_metadata("Vulkan 1.3", "16:9", "GVFJ08", 0u, "vj-test-build");
    handler.set_last_guest_state(ppc);

    const std::string synthetic_iso =
        std::string("D") + ":" + "\\" + "Private" + "\\" + "viewtiful_revival.iso";
    CrashReportContext ctx = handler.build_context(
        0xC0000005u, 0x00007FF612345678ull, 0x0000000000000000ull, true,
        "Fault while opening " + synthetic_iso
    );
    ctx.source_iso_hint = synthetic_iso;

    const std::string text = VjCrashDumpHandler::format_crash_report_text(ctx);
    CHECK(text.find("EXCEPTION_ACCESS_VIOLATION") != std::string::npos);
    CHECK(text.find("Vulkan 1.3") != std::string::npos);
    CHECK(text.find("16:9") != std::string::npos);
    CHECK(text.find("GVFJ08 (Rev 0)") != std::string::npos);
    CHECK(text.find("FrameCount      : 1234") != std::string::npos);
    CHECK(text.find("r03             : 0x00001000") != std::string::npos);
    CHECK(text.find("r12             : 0x00001009") != std::string::npos);
    CHECK(text.find("64 entries") != std::string::npos);
    CHECK(text.find("<REDACTED_DRIVE_PATH>") != std::string::npos);
    CHECK(text.find("Private") == std::string::npos);
    CHECK(text.find("viewtiful_revival.iso") == std::string::npos);

    // Write to disk & verify persisted content
    const std::string out_file = "build/test_crash_report_out.txt";
    std::string err;
    CHECK(VjCrashDumpHandler::write_crash_report_file(out_file, ctx, err));
    CHECK(err.empty());

    std::ifstream ifs(out_file, std::ios::in | std::ios::binary);
    CHECK(ifs.is_open());
    std::ostringstream ss;
    ss << ifs.rdbuf();
    const std::string disk_text = ss.str();
    CHECK(disk_text == text);
    ifs.close();
    std::remove(out_file.c_str());

    handler.uninstall_native_handler();
    CHECK(!handler.is_native_handler_installed());
}

} // namespace

int main() {
    test_path_and_iso_redaction();
    test_pc_ring_wrap_and_report_formatting();

    std::cout << "test_crash_dump_handler: " << g_passed << " passed, " << g_failed << " failed\n";
    return g_failed == 0 ? 0 : 1;
}

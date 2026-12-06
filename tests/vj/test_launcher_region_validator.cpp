#include "vj_launcher_region_validator.hpp"

#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check_impl(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "FAIL line " << line << ": " << expr << "\n";
    }
}

#define VJ_EXPECT(expr) check_impl((expr), #expr, __LINE__)

std::array<uint8_t, 64> make_synthetic_gc_header(const char* game_id,
                                                 uint8_t rev,
                                                 const char* title,
                                                 bool valid_magic = true) {
    std::array<uint8_t, 64> hdr{};
    for (std::size_t i = 0u; i < 6u && game_id[i] != '\0'; ++i) {
        hdr[i] = static_cast<uint8_t>(game_id[i]);
    }
    hdr[0x07u] = rev;
    if (valid_magic) {
        hdr[0x1Cu] = 0xC2u;
        hdr[0x1Du] = 0x33u;
        hdr[0x1Eu] = 0x9Fu;
        hdr[0x1Fu] = 0x3Du;
    }
    for (std::size_t i = 0u; i < 31u && title[i] != '\0'; ++i) {
        hdr[0x20u + i] = static_cast<uint8_t>(title[i]);
    }
    return hdr;
}

void test_region_detection_and_badges() {
    using namespace vj::launcher;

    // 1. GVFJ08 Revival (JP + Sweet Mode)
    const auto jp_hdr = make_synthetic_gc_header("GVFJ08", 0u, "VIEWTIFUL JOE REVIVAL");
    const auto jp     = VjLauncherRegionValidator::probe_header_bytes(jp_hdr);
    VJ_EXPECT(jp.valid_gc_magic);
    VJ_EXPECT(jp.is_supported_vj);
    VJ_EXPECT(jp.region == RegionValRegion::JapanRevival);
    VJ_EXPECT(jp.sweet_mode_available);
    VJ_EXPECT(!jp.supports_pal50_60);
    VJ_EXPECT(jp.internal_title == "VIEWTIFUL JOE REVIVAL");
    VJ_EXPECT(VjLauncherRegionValidator::format_region_badge(jp, RegionValBadgeLocale::ZhCn).find("Sweet") != std::string::npos);
    VJ_EXPECT(VjLauncherRegionValidator::format_region_badge(jp, RegionValBadgeLocale::JaJp).find("Revival") != std::string::npos);

    // 2. GVFE08 NTSC-U
    const auto us_hdr = make_synthetic_gc_header("GVFE08", 1u, "VIEWTIFUL JOE");
    const auto us     = VjLauncherRegionValidator::probe_header_bytes(us_hdr);
    VJ_EXPECT(us.valid_gc_magic);
    VJ_EXPECT(us.is_supported_vj);
    VJ_EXPECT(us.region == RegionValRegion::UsaNtsc);
    VJ_EXPECT(!us.sweet_mode_available);
    VJ_EXPECT(us.revision == 1u);
    VJ_EXPECT(VjLauncherRegionValidator::format_region_badge(us, RegionValBadgeLocale::EnUs).find("NTSC-U") != std::string::npos);

    // 3. GVFP08 PAL 50/60Hz
    const auto eu_hdr = make_synthetic_gc_header("GVFP08", 0u, "VIEWTIFUL JOE PAL");
    const auto eu     = VjLauncherRegionValidator::probe_header_bytes(eu_hdr);
    VJ_EXPECT(eu.valid_gc_magic);
    VJ_EXPECT(eu.is_supported_vj);
    VJ_EXPECT(eu.region == RegionValRegion::EuropePal);
    VJ_EXPECT(eu.supports_pal50_60);
    VJ_EXPECT(VjLauncherRegionValidator::format_region_badge(eu, RegionValBadgeLocale::ZhCn).find("50Hz / 60Hz") != std::string::npos);

    // 4. Bad magic & unsupported GameID
    const auto bad_magic = make_synthetic_gc_header("GVFJ08", 0u, "BAD", false);
    const auto bm        = VjLauncherRegionValidator::probe_header_bytes(bad_magic);
    VJ_EXPECT(!bm.valid_gc_magic);
    VJ_EXPECT(!bm.is_supported_vj);

    const auto other_gid = make_synthetic_gc_header("GALE01", 0u, "OTHER GAME", true);
    const auto og        = VjLauncherRegionValidator::probe_header_bytes(other_gid);
    VJ_EXPECT(og.valid_gc_magic);
    VJ_EXPECT(!og.is_supported_vj);
}

void test_disk_probe_and_clean_template_guard() {
    using namespace vj::launcher;
    const auto tmp_path = std::filesystem::temp_directory_path() / "vj_synth_hdr_test.bin";
    const auto hdr      = make_synthetic_gc_header("GVFJ08", 0u, "SYNTHETIC DISC");
    {
        std::ofstream ofs(tmp_path, std::ios::binary | std::ios::trunc);
        ofs.write(reinterpret_cast<const char*>(hdr.data()), static_cast<std::streamsize>(hdr.size()));
        ofs.close();
    }

    const auto probe = VjLauncherRegionValidator::probe_disc_file(tmp_path);
    VJ_EXPECT(probe.valid_gc_magic);
    VJ_EXPECT(probe.region == RegionValRegion::JapanRevival);

    std::error_code ec;
    std::filesystem::remove(tmp_path, ec);

    // Clean template check
    RegionValUserSettingsView clean{};
    const auto ok_chk = VjLauncherRegionValidator::validate_clean_template(clean);
    VJ_EXPECT(ok_chk.safe_for_tracking);
    VJ_EXPECT(ok_chk.violations.empty());

    // Dirty template with synthetic Windows drive path
    RegionValUserSettingsView dirty = clean;
    dirty.iso_path = "C:\\Games\\vj_test.bin"; // ngc-audit: allow-drive-path
    const auto bad_chk = VjLauncherRegionValidator::validate_clean_template(dirty);
    VJ_EXPECT(!bad_chk.safe_for_tracking);
    VJ_EXPECT(bad_chk.violations.size() >= 2u);

    // JSON template safety
    const auto j_ok  = VjLauncherRegionValidator::validate_template_json_text("{\"iso_path\":\"\",\"save_dir\":\"saves\"}");
    const auto j_bad = VjLauncherRegionValidator::validate_template_json_text("{\"iso_path\":\"D:\\\\roms\\\\game.bin\"}"); // ngc-audit: allow-drive-path
    VJ_EXPECT(j_ok.safe_for_tracking);
    VJ_EXPECT(!j_bad.safe_for_tracking);
}

} // namespace

int main() {
    test_region_detection_and_badges();
    test_disk_probe_and_clean_template_guard();

    std::cout << "test_launcher_region_validator: " << g_assertions
              << " assertions, " << g_failures << " failures.\n";
    return g_failures == 0 ? 0 : 1;
}

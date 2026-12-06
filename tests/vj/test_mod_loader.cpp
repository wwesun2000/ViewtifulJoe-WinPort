// ============================================================================
// Viewtiful Joe WinPort — Synthetic Directory Tests for VjModLoader
// ============================================================================

#include "runtime/vj_mod_loader.hpp"

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <system_error>
#include <vector>

namespace {

int g_failures = 0;

void check_impl(bool condition, const char* expr, int line) {
    if (!condition) {
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
        ++g_failures;
    }
}

#define VJ_CHECK(expr) check_impl((expr), #expr, __LINE__)

using vj::runtime::DvdReadResult;
using vj::runtime::DvdRequestState;
using vj::runtime::ModApplyReport;
using vj::runtime::ModManifest;
using vj::runtime::ModScanReport;
using vj::runtime::VjDvdFstVfs;
using vj::runtime::VjModLoader;

void write_text_file(const std::filesystem::path& path, const std::string& content) {
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    VJ_CHECK(out.is_open());
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
    out.close();
}

void test_path_traversal_rejection() {
    VJ_CHECK(VjModLoader::is_safe_relative_path("files/stage/banner.bin"));
    VJ_CHECK(!VjModLoader::is_safe_relative_path("../escape.bin"));
    VJ_CHECK(!VjModLoader::is_safe_relative_path("files/../../secret.bin"));
    VJ_CHECK(!VjModLoader::is_safe_relative_path("/etc/passwd"));
    VJ_CHECK(!VjModLoader::is_safe_relative_path("C:\\Windows\\win.ini")); // ngc-audit: allow-drive-path

    ModManifest m{};
    std::string err;
    const std::string bad_manifest = R"({
        "id": "evil_mod",
        "name": "Evil Traversal",
        "game_ids": ["GVFJ08"],
        "fst_overrides": [{"virtual_path": "/a.bin", "file": "../../outside.bin"}]
    })";
    VJ_CHECK(!VjModLoader::parse_manifest_json(bad_manifest, "mods/evil", m, err));
    VJ_CHECK(!err.empty());
}

void test_synthetic_mods_scan_region_filter_and_priority_apply() {
    const std::filesystem::path tmp_mods =
        std::filesystem::temp_directory_path() / "vj_mod_loader_synthetic_test";
    std::error_code ec;
    std::filesystem::remove_all(tmp_mods, ec);

    // Mod 1: GVFJ08 low priority (10)
    write_text_file(
        tmp_mods / "mod_low" / "mod.json",
        R"({
            "id": "mod_low",
            "name": "Low Priority Patch",
            "game_ids": ["GVFJ08", "GVFE08"],
            "priority": 10,
            "enabled": true,
            "fst_overrides": [
                {"virtual_path": "/stage/hero_banner.bin", "file": "data/banner.bin", "decompress_lzs": false}
            ]
        })"
    );
    write_text_file(tmp_mods / "mod_low" / "data" / "banner.bin", "LOW_BANNER");

    // Mod 2: GVFJ08 high priority (50) — overrides same virtual path
    write_text_file(
        tmp_mods / "mod_high" / "mod.json",
        R"({
            "id": "mod_high",
            "name": "High Priority Patch",
            "game_ids": ["GVFJ08"],
            "priority": 50,
            "enabled": true,
            "fst_overrides": [
                {"virtual_path": "/stage/hero_banner.bin", "file": "data/banner_hd.bin", "decompress_lzs": false}
            ]
        })"
    );
    write_text_file(tmp_mods / "mod_high" / "data" / "banner_hd.bin", "HIGH_BANNER");

    // Mod 3: PAL-only (GVFP08) — should be skipped when scanning for GVFJ08
    write_text_file(
        tmp_mods / "mod_pal_only" / "mod.json",
        R"({
            "id": "mod_pal_only",
            "name": "PAL Exclusive",
            "game_ids": ["GVFP08"],
            "priority": 99,
            "enabled": true
        })"
    );

    // Mod 4: Traversal attempt — should be rejected
    write_text_file(
        tmp_mods / "mod_bad" / "mod.json",
        R"({
            "id": "mod_bad",
            "assets_subdir": "../outside"
        })"
    );

    VjModLoader loader{};
    const ModScanReport scan = loader.scan_mods_directory(tmp_mods, "GVFJ08");
    VJ_CHECK(scan.mods_discovered == 4u);
    VJ_CHECK(scan.mods_accepted == 2u);
    VJ_CHECK(scan.mods_skipped_region == 1u);
    VJ_CHECK(scan.mods_rejected_invalid == 1u);

    VjDvdFstVfs vfs{};
    const ModApplyReport apply = loader.apply_to_vfs(vfs);
    VJ_CHECK(apply.ok);
    VJ_CHECK(apply.mods_applied == 2u);
    VJ_CHECK(apply.explicit_overrides_added == 2u);

    const DvdReadResult rd = vfs.sync_read_path("/stage/hero_banner.bin", 0u, 32u);
    VJ_CHECK(rd.state == DvdRequestState::Completed);
    const std::string got(rd.data.begin(), rd.data.end());
    VJ_CHECK(got == "HIGH_BANNER");

    std::filesystem::remove_all(tmp_mods, ec);
    VJ_CHECK(!ec);
}

} // namespace

int main() {
    test_path_traversal_rejection();
    test_synthetic_mods_scan_region_filter_and_priority_apply();

    if (g_failures != 0) {
        std::cerr << "test_mod_loader FAILED with " << g_failures << " failure(s).\n";
        return EXIT_FAILURE;
    }

    std::cout << "test_mod_loader PASSED (all 2 test suites).\n";
    return EXIT_SUCCESS;
}

#include "vj_iso_fst_mod_vfs.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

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

#define VJ_CHECK(expr) check(static_cast<bool>(expr), #expr, __LINE__)

bool write_file_closed(const std::filesystem::path& path, std::string_view data) {
    std::error_code ec{};
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
        if (ec) {
            return false;
        }
    }
    {
        std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            return false;
        }
        ofs.write(data.data(), static_cast<std::streamsize>(data.size()));
        ofs.flush();
        if (!ofs.good()) {
            return false;
        }
    }
    return true;
}

// Builds a minimal clean-room GameCube FST with 1 root dir + 2 files:
//   stage/scene01.bin (offset 0x100, size 8)
//   stage/fallback.bin (offset 0x200, size 8)
std::vector<uint8_t> build_synthetic_fst() {
    auto push_be32 = [](std::vector<uint8_t>& buf, uint32_t v) {
        buf.push_back(static_cast<uint8_t>((v >> 24u) & 0xFFu));
        buf.push_back(static_cast<uint8_t>((v >> 16u) & 0xFFu));
        buf.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
        buf.push_back(static_cast<uint8_t>(v & 0xFFu));
    };

    // Entries: 0=root(next=4), 1=dir "stage"(parent=0, next=4), 2=file "scene01.bin", 3=file "fallback.bin"
    const std::string str_table = std::string("stage\0scene01.bin\0fallback.bin\0", 31u);
    std::vector<uint8_t> fst{};
    // Entry 0: root dir
    push_be32(fst, 0x01000000u);
    push_be32(fst, 0u);
    push_be32(fst, 4u);
    // Entry 1: dir "stage" (str offset 0)
    push_be32(fst, 0x01000000u | 0u);
    push_be32(fst, 0u);
    push_be32(fst, 4u);
    // Entry 2: file "scene01.bin" (str offset 6)
    push_be32(fst, 6u);
    push_be32(fst, 0x100u);
    push_be32(fst, 8u);
    // Entry 3: file "fallback.bin" (str offset 18)
    push_be32(fst, 18u);
    push_be32(fst, 0x200u);
    push_be32(fst, 8u);

    for (const char c : str_table) {
        fst.push_back(static_cast<uint8_t>(c));
    }
    return fst;
}

} // namespace

int main() {
    using namespace vj::runtime;

    std::error_code ec{};
    const std::filesystem::path temp_root =
        std::filesystem::temp_directory_path(ec) / "vj_iso_fst_mod_vfs_test_sandbox";
    std::filesystem::remove_all(temp_root, ec);
    const std::filesystem::path mods_root = temp_root / "mods";

    // Create two synthetic priority mods + one wrong-region mod
    const std::string low_json = R"({
        "id": "mod_low",
        "name": "Low Priority Mod",
        "version": "1.0.0",
        "supported_game_ids": ["GVFJ08"],
        "priority": 10,
        "enabled": true,
        "assets_subdir": "assets"
    })";
    const std::string high_json = R"({
        "id": "mod_high",
        "name": "High Priority Mod",
        "version": "1.0.0",
        "supported_game_ids": ["GVFJ08"],
        "priority": 50,
        "enabled": true,
        "assets_subdir": "assets"
    })";
    const std::string eu_json = R"({
        "id": "mod_eu_only",
        "name": "EU Region Only",
        "version": "1.0.0",
        "supported_game_ids": ["GVFP08"],
        "priority": 99,
        "enabled": true,
        "assets_subdir": "assets"
    })";

    VJ_CHECK(write_file_closed(mods_root / "mod_low" / "mod.json", low_json));
    VJ_CHECK(write_file_closed(mods_root / "mod_low" / "assets" / "stage" / "scene01.bin", "LOW_MOD!"));
    VJ_CHECK(write_file_closed(mods_root / "mod_high" / "mod.json", high_json));
    VJ_CHECK(write_file_closed(mods_root / "mod_high" / "assets" / "stage" / "scene01.bin", "HIGHMOD!"));
    VJ_CHECK(write_file_closed(mods_root / "mod_eu" / "mod.json", eu_json));
    VJ_CHECK(write_file_closed(mods_root / "mod_eu" / "assets" / "stage" / "scene01.bin", "EU_ONLY!"));

    VjIsoFstModVfs resolver{};
    std::string parse_err{};
    VJ_CHECK(resolver.vfs().parse_fst(build_synthetic_fst(), parse_err));
    resolver.vfs().set_base_disc_reader(
        [](uint32_t offset, uint32_t length, std::vector<uint8_t>& out) -> bool {
            const std::string base = (offset == 0x200u) ? "BASEFALL" : "BASEDISC";
            out.assign(base.begin(), base.begin() + std::min<size_t>(length, base.size()));
            return out.size() == length;
        }
    );

    // 1. Mount mods filtered by GVFJ08
    const IsoFstModMountReport mrep = resolver.mount_mods(mods_root, "GVFJ08");
    VJ_CHECK(mrep.ok);
    VJ_CHECK(mrep.scan_report.mods_accepted == 2u);
    VJ_CHECK(mrep.scan_report.mods_skipped_region == 1u);

    // 2. Priority override wins (mod_high priority 50 > mod_low priority 10)
    const IsoFstModLookupResult ov_lk = resolver.resolve("stage/scene01.bin");
    VJ_CHECK(ov_lk.found);
    VJ_CHECK(ov_lk.from_override);
    VJ_CHECK(ov_lk.priority == 50);

    const DvdReadResult ov_rd = resolver.read_file("stage/scene01.bin");
    VJ_CHECK(ov_rd.state == DvdRequestState::Completed);
    VJ_CHECK(ov_rd.from_override);
    VJ_CHECK(std::string(ov_rd.data.begin(), ov_rd.data.end()) == "HIGHMOD!");

    // 3. Base FST fallback read for un-overridden file
    const IsoFstModLookupResult fb_lk = resolver.resolve("stage/fallback.bin");
    VJ_CHECK(fb_lk.found);
    VJ_CHECK(!fb_lk.from_override);

    const DvdReadResult fb_rd = resolver.read_file("stage/fallback.bin");
    VJ_CHECK(fb_rd.state == DvdRequestState::Completed);
    VJ_CHECK(!fb_rd.from_override);
    VJ_CHECK(std::string(fb_rd.data.begin(), fb_rd.data.end()) == "BASEFALL");

    // 4. In-memory high-priority override beats disk overlay
    const std::string mem_str = "MEM_WIN!";
    VJ_CHECK(resolver.add_safe_memory_override(
        "stage/scene01.bin",
        std::vector<uint8_t>(mem_str.begin(), mem_str.end()),
        100
    ));
    const DvdReadResult mem_rd = resolver.read_file("stage/scene01.bin");
    VJ_CHECK(mem_rd.state == DvdRequestState::Completed);
    VJ_CHECK(mem_rd.from_override);
    VJ_CHECK(std::string(mem_rd.data.begin(), mem_rd.data.end()) == "MEM_WIN!");

    // 5. Strict path-traversal & drive-letter rejection
    const IsoFstModLookupResult bad1 = resolver.resolve("../escape.bin");
    VJ_CHECK(!bad1.found && bad1.rejected_unsafe);
    const IsoFstModLookupResult bad2 = resolver.resolve("/etc/passwd");
    VJ_CHECK(!bad2.found && bad2.rejected_unsafe);
    const IsoFstModLookupResult bad3 = resolver.resolve("C:\\Windows\\System32\\cmd.exe"); // ngc-audit: allow-drive-path
    VJ_CHECK(!bad3.found && bad3.rejected_unsafe);
    VJ_CHECK(!resolver.add_safe_memory_override("../illegal.bin", {uint8_t{1u}}, 10));

    const IsoFstModVfsStats st = resolver.stats();
    VJ_CHECK(st.override_reads == 2ull);
    VJ_CHECK(st.fallback_reads == 1ull);
    VJ_CHECK(st.rejected_unsafe == 3ull);

    std::filesystem::remove_all(temp_root, ec);

    std::cout << "test_iso_fst_mod_vfs: passed=" << g_passed << " failed=" << g_failed << "\n";
    return (g_failed == 0) ? 0 : 1;
}

#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Non-Invasive Community Mod Loader
// Parses mods/<name>/mod.json manifests with game_id filtering (GVFJ08/GVFE08/
// GVFP08), load priority ordering, strict path-traversal rejection (..),
// FST VFS overlay mounting, optional LZS/Yaz0/RLE asset decoding, and safe
// .rel patch loading via RelModuleLoader.
// Standalone C++20, zero <windows.h> dependency.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "vj_dvd_fst_vfs.hpp"
#include "vj_lzs_rle_codecs.hpp"
#include "vj_rel_module_loader.hpp"

namespace vj::runtime {

struct ModAssetOverrideDesc {
    std::string virtual_fst_path{};
    std::string relative_file_path{};
    bool        decompress_lzs = false;
};

struct ModRelPatchDesc {
    std::string relative_rel_path{};
    uint32_t    expected_module_id = 0u;
    uint32_t    load_vaddr         = 0u;
};

struct ModManifest {
    std::string                       id{};
    std::string                       name{};
    std::string                       version = "1.0.0";
    std::string                       author{};
    std::vector<std::string>          supported_game_ids{};
    int32_t                           priority = 0;
    bool                              enabled  = true;
    std::string                       assets_subdir{};
    std::vector<ModAssetOverrideDesc> explicit_overrides{};
    std::vector<ModRelPatchDesc>      rel_patches{};
    std::filesystem::path             mod_root_dir{};
};

struct ModScanReport {
    size_t                   mods_discovered       = 0u;
    size_t                   mods_accepted         = 0u;
    size_t                   mods_skipped_region   = 0u;
    size_t                   mods_skipped_disabled = 0u;
    size_t                   mods_rejected_invalid = 0u;
    std::vector<std::string> warnings{};
};

struct ModApplyReport {
    bool                     ok                       = false;
    size_t                   mods_applied             = 0u;
    size_t                   overlay_dirs_mounted     = 0u;
    size_t                   explicit_overrides_added = 0u;
    size_t                   lzs_assets_decoded       = 0u;
    size_t                   rel_patches_loaded       = 0u;
    std::vector<std::string> errors{};
};

class VjModLoader {
public:
    VjModLoader() = default;

    // Strict path-traversal guard: rejects "..", leading slashes, drive prefixes, and NUL bytes.
    [[nodiscard]] static bool is_safe_relative_path(std::string_view rel_path) noexcept;

    // Validates known Viewtiful Joe 6-character GameIDs (GVFJ08 / GVFE08 / GVFP08 / GVJJ08 / GVJE08 / GVJP08).
    [[nodiscard]] static bool is_known_vj_game_id(std::string_view game_id) noexcept;

    // Parses and validates a single mod.json manifest string.
    [[nodiscard]] static bool parse_manifest_json(
        std::string_view json_text,
        const std::filesystem::path& mod_dir,
        ModManifest& out_manifest,
        std::string& out_err
    );

    // Scans mods/<name>/mod.json under mods_root, filters by active_game_id, and sorts by priority.
    ModScanReport scan_mods_directory(
        const std::filesystem::path& mods_root,
        std::string_view active_game_id
    );

    // Applies accepted mods in priority order to VjDvdFstVfs (and optionally loads .rel patches).
    ModApplyReport apply_to_vfs(
        VjDvdFstVfs& vfs,
        RelMemoryRegion* rel_mem = nullptr,
        uint32_t rel_base_vaddr = 0u
    );

    void clear() noexcept { manifests_.clear(); }
    [[nodiscard]] const std::vector<ModManifest>& loaded_manifests() const noexcept { return manifests_; }

private:
    static bool supports_game_id(const ModManifest& m, std::string_view active_game_id) noexcept;
    static bool read_file_bytes_closed(const std::filesystem::path& path, std::vector<uint8_t>& out_bytes);
    static bool extract_raw_field(std::string_view json, std::string_view key, std::string& out_raw);
    static bool extract_string_field(std::string_view json, std::string_view key, std::string& out_str);
    static bool extract_i32_field(std::string_view json, std::string_view key, int32_t& out_val);
    static bool extract_u32_field(std::string_view json, std::string_view key, uint32_t& out_val);
    static bool extract_bool_field(std::string_view json, std::string_view key, bool& out_val);
    static std::vector<std::string> extract_string_array(std::string_view json, std::string_view key);
    static std::vector<std::string> extract_object_array(std::string_view json, std::string_view key);

    std::vector<ModManifest> manifests_{};
};

} // namespace vj::runtime

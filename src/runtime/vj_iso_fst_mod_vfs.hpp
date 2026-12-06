#pragma once

// ============================================================================
// Viewtiful Joe WinPort — ISO FST + Clean-Room Mod VFS Resolver
// Bridges VjDvdFstVfs, VjModLoader, and optional IsoStreamReader so DVD path
// lookups prioritize enabled mod overrides (by priority & GameID filter) and
// fall back cleanly to base FST/stream reads while blocking path traversal.
// Standalone C++20, zero Win32 header dependency.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "vj_dvd_fst_vfs.hpp"
#include "vj_iso_reader.hpp"
#include "vj_mod_loader.hpp"

namespace vj::runtime {

struct IsoFstModVfsConfig {
    std::string           active_game_id = "GVFJ08";
    std::filesystem::path mods_root{};
    DvdTimingModel        dvd_timing{};
};

struct IsoFstModMountReport {
    bool           ok              = false;
    bool           iso_attached    = false;
    ModScanReport  scan_report{};
    ModApplyReport apply_report{};
    std::string    error{};
};

struct IsoFstModLookupResult {
    bool             found         = false;
    bool             rejected_unsafe = false;
    bool             from_override = false;
    int32_t          entrynum      = -1;
    int32_t          priority      = 0;
    uint32_t         size_bytes    = 0u;
    std::string      canonical_path{};
    std::string      error{};
};

struct IsoFstModVfsStats {
    uint64_t total_lookups       = 0ull;
    uint64_t rejected_unsafe     = 0ull;
    uint64_t override_reads      = 0ull;
    uint64_t fallback_reads      = 0ull;
    uint64_t failed_reads        = 0ull;
    size_t   loaded_mod_count    = 0u;
    VfsStats vfs{};
};

class VjIsoFstModVfs {
public:
    explicit VjIsoFstModVfs(const IsoFstModVfsConfig& cfg = IsoFstModVfsConfig{});
    ~VjIsoFstModVfs() = default;

    VjIsoFstModVfs(const VjIsoFstModVfs&) = delete;
    VjIsoFstModVfs& operator=(const VjIsoFstModVfs&) = delete;

    void reset();

    // Attaches an opened IsoStreamReader as the base FST and disc slice source.
    bool attach_iso_reader(const IsoStreamReader& iso_reader, std::string& err_msg);

    // Scans mods_root filtered by active_game_id and mounts enabled mod overlays onto VjDvdFstVfs.
    IsoFstModMountReport mount_mods(
        const std::filesystem::path& mods_root,
        std::string_view active_game_id
    );

    // Adds a clean-room in-memory override (e.g. for synthetic tests or runtime patches).
    [[nodiscard]] bool add_safe_memory_override(
        std::string_view virtual_path,
        std::vector<uint8_t> payload,
        int32_t priority = 0
    );

    // Strict path safety check delegating to VjModLoader::is_safe_relative_path.
    [[nodiscard]] static bool validate_and_normalize_vpath(
        std::string_view raw_path,
        std::string& out_normalized
    );

    // Resolves metadata for a virtual DVD path (override wins over base FST).
    [[nodiscard]] IsoFstModLookupResult resolve(std::string_view virtual_path);

    // Reads [offset, offset + length) from the highest-priority override or base FST fallback.
    // Pass length == 0 to read the entire resolved file from offset.
    [[nodiscard]] DvdReadResult read_file(
        std::string_view virtual_path,
        uint32_t offset = 0u,
        uint32_t length = 0u
    );

    [[nodiscard]] IsoFstModVfsStats stats() const noexcept;

    [[nodiscard]] VjDvdFstVfs& vfs() noexcept { return vfs_; }
    [[nodiscard]] const VjDvdFstVfs& vfs() const noexcept { return vfs_; }

    [[nodiscard]] VjModLoader& mod_loader() noexcept { return mod_loader_; }
    [[nodiscard]] const VjModLoader& mod_loader() const noexcept { return mod_loader_; }

private:
    IsoFstModVfsConfig cfg_{};
    VjDvdFstVfs        vfs_{};
    VjModLoader        mod_loader_{};

    uint64_t total_lookups_   = 0ull;
    uint64_t rejected_unsafe_ = 0ull;
    uint64_t override_reads_  = 0ull;
    uint64_t fallback_reads_  = 0ull;
    uint64_t failed_reads_    = 0ull;
};

} // namespace vj::runtime

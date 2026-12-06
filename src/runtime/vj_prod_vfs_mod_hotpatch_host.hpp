#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Production Host Wiring:
// ISO FST VFS + Mod Priority Overrides + Bounds-Checked MEM1 Hotpatch +
// Episode 1..7 FST Stage Resource Pre-Planner
// Standalone C++20, zero <windows.h> dependency, MSVC /W4 clean.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "vj_mod_rel_hotpatch_engine.hpp"

namespace vj::runtime {

// Verified GVFJ08 MEM1 layout boundaries (from vj_host_coordinator_adapter.hpp):
// .text:            [0x80003100, 0x801F6760) — strictly immutable (always blocked from hotpatching)
// data/rodata/bss:  [0x801F6760, 0x80380000) — default allowed hotpatch window
inline constexpr uint32_t kProdGvfj08TextBase       = 0x80003100u;
inline constexpr uint32_t kProdGvfj08TextEnd        = 0x801F6760u;
inline constexpr uint32_t kProdGvfj08PatchBase      = 0x801F6760u;
inline constexpr uint32_t kProdGvfj08PatchSize      = 0x001898A0u; // up to 0x80380000
inline constexpr uint8_t  kProdEpisodeMin           = 1u;
inline constexpr uint8_t  kProdEpisodeMax           = 7u;

struct ProdVfsModHostConfig {
    std::string active_game_id                   = "GVFJ08";
    bool        enable_default_mem1_patch_region = true;
};

struct ProdVfsLookupResult {
    bool        found           = false;
    bool        rejected_unsafe = false;
    bool        from_override   = false;
    int32_t     priority        = 0;
    uint32_t    size_bytes      = 0u;
    std::string canonical_path{};
    std::string mod_id{};
    std::string error{};
};

struct ProdVfsReadResult {
    bool                 ok              = false;
    bool                 rejected_unsafe = false;
    bool                 from_override   = false;
    std::string          canonical_path{};
    std::vector<uint8_t> data{};
    std::string          error{};
};

struct ProdVfsStats {
    uint64_t total_lookups   = 0ull;
    uint64_t rejected_unsafe = 0ull;
    uint64_t override_hits   = 0ull;
    uint64_t base_fst_hits   = 0ull;
    uint64_t failed_lookups  = 0ull;
    std::size_t base_file_count     = 0u;
    std::size_t override_file_count = 0u;
};

enum class ProdStageAssetKind : uint8_t {
    StageData   = 0u,
    MessageBank = 1u,
    SoundBank   = 2u,
    BgmBank     = 3u,
    BgmStream   = 4u
};

struct ProdPreloadItem {
    std::string        fst_path{};
    ProdStageAssetKind kind              = ProdStageAssetKind::StageData;
    int32_t            prefetch_priority = 1;
    uint32_t           expected_bytes    = 0u;
    uint32_t           effective_bytes   = 0u;
    bool               resolved_in_vfs   = false;
    bool               overridden_in_vfs = false;
};

struct ProdEpisodePreloadPlan {
    uint8_t                      episode_number      = 0u;
    bool                         valid_episode       = false;
    std::string                  episode_slug{};
    uint64_t                     total_expected_bytes = 0ull;
    uint64_t                     total_resolved_bytes = 0ull;
    std::size_t                  resolved_count       = 0u;
    std::size_t                  overridden_count     = 0u;
    std::vector<ProdPreloadItem> items{};
};

class VjProdVfsModHotpatchHost {
public:
    explicit VjProdVfsModHotpatchHost(ProdVfsModHostConfig cfg = ProdVfsModHostConfig{});

    void reset();

    [[nodiscard]] const ProdVfsModHostConfig& config() const noexcept { return cfg_; }
    [[nodiscard]] const std::string& active_game_id() const noexcept { return cfg_.active_game_id; }

    // ---- Path Normalization & Safety ----
    // Normalizes leading '/' (always outputs canonical "/dir/file" form) and rejects
    // empty paths, "..", backslashes, drive letters/colons, control chars, and NUL bytes.
    [[nodiscard]] static bool validate_and_normalize_vpath(
        std::string_view raw_path,
        std::string& out_canonical
    );

    // ---- Base FST & Priority Mod Overrides ----
    [[nodiscard]] bool register_base_fst_file(
        std::string_view virtual_path,
        std::vector<uint8_t> payload
    );
    [[nodiscard]] bool register_mod_override(
        std::string_view mod_id,
        std::string_view game_id_filter,
        std::string_view virtual_path,
        std::vector<uint8_t> payload,
        int32_t priority = 10
    );

    [[nodiscard]] ProdVfsLookupResult resolve_path(std::string_view virtual_path);
    [[nodiscard]] ProdVfsReadResult read_file(
        std::string_view virtual_path,
        uint32_t offset = 0u,
        uint32_t length = 0u
    );
    [[nodiscard]] ProdVfsStats vfs_stats() const noexcept;

    // ---- Bounds-Checked MEM1 Hotpatch Engine (.text strictly blocked) ----
    [[nodiscard]] static bool overlaps_protected_text(uint32_t addr, std::size_t len) noexcept;
    [[nodiscard]] static std::size_t patch_value_size(ModPatchValueType t) noexcept;

    // Adds an allowed hotpatch region; returns false if the region is empty or overlaps .text.
    bool allow_hotpatch_region(uint32_t base_addr, uint32_t byte_size, std::string label = {});
    [[nodiscard]] bool is_hotpatch_range_allowed(uint32_t addr, std::size_t len) const noexcept;

    [[nodiscard]] ModPatchApplyResult apply_hotpatch_bundle(
        const ModPatchBundle& bundle,
        const ModPatchReadMemFn& read_mem,
        const ModPatchWriteMemFn& write_mem
    );
    bool rollback_hotpatch(const std::string& patch_id, const ModPatchWriteMemFn& write_mem);
    std::size_t rollback_all_hotpatches(const ModPatchWriteMemFn& write_mem);

    [[nodiscard]] std::size_t applied_hotpatch_count() const noexcept { return applied_patches_.size(); }
    [[nodiscard]] bool is_hotpatch_applied(const std::string& patch_id) const noexcept;

    // ---- Episode 1..7 FST Resource Pre-Planner (using authentic GVFJ08 FST paths) ----
    [[nodiscard]] ProdEpisodePreloadPlan plan_episode_preload(
        uint8_t episode_number,
        bool include_bgm_streams = false
    ) const;

private:
    struct ModOverrideEntry {
        std::string          mod_id{};
        int32_t              priority = 0;
        std::vector<uint8_t> payload{};
    };

    static void encode_value_be(const ModPatchWriteOp& op, uint8_t out_bytes[4]) noexcept;

    ProdVfsModHostConfig cfg_{};
    std::unordered_map<std::string, std::vector<uint8_t>> base_fst_{};
    std::unordered_map<std::string, std::vector<ModOverrideEntry>> mod_overrides_{};
    std::vector<ModPatchAllowedRegion> allowed_regions_{};
    std::vector<ModPatchAppliedRecord> applied_patches_{};

    uint64_t total_lookups_   = 0ull;
    uint64_t rejected_unsafe_ = 0ull;
    uint64_t override_hits_   = 0ull;
    uint64_t base_fst_hits_   = 0ull;
    uint64_t failed_lookups_  = 0ull;
};

} // namespace vj::runtime

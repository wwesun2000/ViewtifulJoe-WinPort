#pragma once

// ============================================================================
// Viewtiful Joe WinPort — FST Episode Stage Resource Planner
// Maps genuine GVFJ08 FST paths (re_data/fst_manifest.json: 312 file entries)
// cleanly to Episode 1..7 preload manifests and VjDvdFstVfs batch prefetch
// plans without bundling any copyrighted game assets.
// Standalone C++20, zero <windows.h> dependency.
// ============================================================================

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "vj_decomp_stage_fsm.hpp"
#include "../runtime/vj_dvd_fst_vfs.hpp"

namespace vj::decompiled {

inline constexpr uint32_t kGvfj08TotalFstFileEntries = 312u;

enum class FstStageAssetKind : uint8_t {
    StageData   = 0u,
    MessageBank = 1u,
    PlayerAsset = 2u,
    SoundBank   = 3u,
    SoundPcm    = 4u,
    BgmBank     = 5u,
    BgmStream   = 6u,
    VoiceBank   = 7u,
    MovieStream = 8u
};

struct FstStageAssetRef {
    std::string_view  fst_path{};
    FstStageAssetKind kind                = FstStageAssetKind::StageData;
    int32_t           prefetch_priority   = 1; // Lower runs first in VjDvdFstVfs
    uint32_t          expected_size_bytes = 0u;
    bool              required            = true;
};

struct FstStageScenePlan {
    EpisodeId        episode           = EpisodeId::Episode1_TheaterAndCity;
    uint8_t          scene_index       = 0u;
    std::string_view scene_code{};
    std::string_view stage_dat_path{};
    std::string_view message_eff_path{};
    uint32_t         stage_dat_bytes   = 0u;
    uint32_t         message_eff_bytes = 0u;
    bool             is_boss_scene     = false;
};

struct FstEpisodePreloadManifest {
    EpisodeId                      episode              = EpisodeId::Episode1_TheaterAndCity;
    uint8_t                        episode_number       = 1u;
    std::string_view               slug{};
    std::vector<FstStageAssetRef>  shared_assets{};
    std::vector<FstStageScenePlan> scenes{};
    uint64_t                       total_expected_bytes = 0ull;
};

struct FstPrefetchPlanItem {
    std::string       fst_path{};
    FstStageAssetKind kind              = FstStageAssetKind::StageData;
    int32_t           entrynum          = -1;
    int32_t           priority          = 1;
    uint32_t          size_bytes        = 0u;
    bool              resolved_in_vfs   = false;
    bool              overridden_in_vfs = false;
    bool              required          = true;
};

struct FstPrefetchPlan {
    EpisodeId                        episode               = EpisodeId::Episode1_TheaterAndCity;
    uint8_t                          scene_index           = 0u;
    bool                             scene_valid           = false;
    bool                             all_required_resolved = false;
    uint64_t                         total_planned_bytes   = 0ull;
    std::vector<FstPrefetchPlanItem> items{};
    std::vector<std::string>         missing_required_paths{};
};

struct FstPrefetchDispatchSummary {
    uint32_t              enqueued_count        = 0u;
    uint32_t              skipped_missing_count = 0u;
    uint64_t              queued_bytes          = 0ull;
    std::vector<uint64_t> request_ids{};
};

class VjDecompFstStageLoader {
public:
    VjDecompFstStageLoader() noexcept = default;

    [[nodiscard]] static bool is_valid_episode(EpisodeId episode) noexcept;
    [[nodiscard]] static std::string_view asset_kind_to_string(FstStageAssetKind kind) noexcept;

    // Builds the full preload manifest for Episode 1..7 (empty scenes if invalid episode).
    [[nodiscard]] FstEpisodePreloadManifest build_episode_manifest(
        EpisodeId episode,
        bool include_movies = true
    ) const;

    // Looks up a single scene within an episode (returns nullopt on out-of-range scene or invalid episode).
    [[nodiscard]] std::optional<FstStageScenePlan> find_scene_plan(
        EpisodeId episode,
        uint8_t scene_index
    ) const;

    // Looks up a scene across all 7 episodes by GVFJ08 scene code (e.g. "st000" .. "st064").
    [[nodiscard]] std::optional<FstStageScenePlan> find_scene_by_code(
        std::string_view scene_code
    ) const;

    // Resolves a scene's preload set against VjDvdFstVfs and orders items by ascending priority.
    [[nodiscard]] FstPrefetchPlan plan_scene_prefetch(
        const vj::runtime::VjDvdFstVfs& vfs,
        EpisodeId episode,
        uint8_t scene_index,
        bool include_movies = false
    ) const;

    // Enqueues all resolved items from a valid prefetch plan into VjDvdFstVfs.
    [[nodiscard]] FstPrefetchDispatchSummary enqueue_prefetch_plan(
        vj::runtime::VjDvdFstVfs& vfs,
        const FstPrefetchPlan& plan,
        vj::runtime::DvdReadCallback callback
    ) const;

    // Returns total count of distinct scenes registered across Episode 1..7.
    [[nodiscard]] static uint32_t total_campaign_scene_count() noexcept;
};

} // namespace vj::decompiled

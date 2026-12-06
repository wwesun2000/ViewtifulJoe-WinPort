#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Speedrun Split Tracker
// Tracks 4 Heroes x 5 Difficulties x 7 Episodes/Scenes splits, Rainbow-V live
// projected rank targets (Time / Defense / V-Points), Checkpoint Save Slot
// round-trip projection, and portable JSON / CSV split export.
// Standalone C++20, zero <windows.h> dependency, MSVC /W4 clean.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "decompiled/vj_decomp_checkpoint_save_codec.hpp"
#include "decompiled/vj_decomp_hud_meter_model.hpp"
#include "decompiled/vj_decomp_unlocks_and_extras.hpp"

namespace vj::decompiled {

struct SpeedrunRankTargets {
    float    rainbow_v_max_time_sec   = 420.0f; // Episode par time for V rank
    uint32_t rainbow_v_max_damage_hit = 0u;     // Zero damage for V Defense
    uint32_t rainbow_v_min_v_points   = 15000u; // Target V-Points for V rank
};

struct SpeedrunSceneSplit {
    uint8_t      episode_index     = 1u; // 1..7
    uint8_t      scene_index       = 1u; // 1..N
    std::string  scene_label{};
    float        split_time_sec    = 0.0f;
    uint32_t     damage_taken      = 0u;
    uint32_t     v_points_earned   = 0u;
    CkptSaveRank time_rank         = CkptSaveRank::None;
    CkptSaveRank defense_rank      = CkptSaveRank::None;
    CkptSaveRank v_points_rank     = CkptSaveRank::None;
    CkptSaveRank overall_rank      = CkptSaveRank::None;
};

struct SpeedrunEpisodeSummary {
    uint8_t      episode_index     = 1u; // 1..7
    bool         completed         = false;
    uint32_t     scenes_cleared    = 0u;
    float        total_time_sec    = 0.0f;
    uint32_t     total_damage      = 0u;
    uint32_t     total_v_points    = 0u;
    CkptSaveRank time_rank         = CkptSaveRank::None;
    CkptSaveRank defense_rank      = CkptSaveRank::None;
    CkptSaveRank v_points_rank     = CkptSaveRank::None;
    CkptSaveRank episode_rank      = CkptSaveRank::None;
};

struct SpeedrunLivePace {
    float        cumulative_time_sec        = 0.0f;
    float        par_time_delta_sec         = 0.0f; // negative = ahead of Rainbow-V par
    uint32_t     cumulative_damage          = 0u;
    uint32_t     cumulative_v_points        = 0u;
    uint8_t      episodes_completed         = 0u;
    bool         on_rainbow_v_pace          = true;
    CkptSaveRank projected_campaign_rank    = CkptSaveRank::RainbowV;
};

class VjDecompSpeedrunSplitTracker {
public:
    static constexpr size_t kEpisodeCount = kCkptSaveEpisodeCount; // 7

    VjDecompSpeedrunSplitTracker() noexcept = default;

    void start_run(
        CkptSaveHero hero,
        UnlockExtDifficulty difficulty,
        uint8_t save_slot_index = 0u
    );

    void set_episode_targets(uint8_t episode_index, const SpeedrunRankTargets& targets) noexcept;
    [[nodiscard]] SpeedrunRankTargets targets_for_episode(uint8_t episode_index) const noexcept;

    // Records a scene split inside an episode (1..7) and evaluates its V-Rank pace.
    [[nodiscard]] bool record_scene_split(
        uint8_t episode_index,
        uint8_t scene_index,
        std::string_view scene_label,
        float split_time_sec,
        uint32_t damage_taken,
        uint32_t v_points_earned
    );

    // Finalizes an episode (1..7), computing its aggregate Time/Defense/V-Points & Rainbow-V rank.
    [[nodiscard]] bool complete_episode(uint8_t episode_index);

    [[nodiscard]] SpeedrunLivePace live_pace() const noexcept;
    [[nodiscard]] const SpeedrunEpisodeSummary& episode_summary(uint8_t episode_index) const noexcept;
    [[nodiscard]] const std::vector<SpeedrunSceneSplit>& scene_splits() const noexcept { return splits_; }

    // Projects current run into a CkptSaveSlotData record and restores from a saved slot.
    [[nodiscard]] CkptSaveSlotData to_ckpt_save_slot(uint32_t timestamp_sec = 0u) const noexcept;
    void load_from_ckpt_save_slot(const CkptSaveSlotData& slot, UnlockExtDifficulty difficulty);

    // Portable JSON & CSV split exports (UTF-8, zero OS/platform path dependencies).
    [[nodiscard]] std::string export_json() const;
    [[nodiscard]] std::string export_csv() const;

    [[nodiscard]] CkptSaveHero active_hero() const noexcept { return hero_; }
    [[nodiscard]] UnlockExtDifficulty active_difficulty() const noexcept { return difficulty_; }
    [[nodiscard]] static std::string_view rank_to_string(CkptSaveRank rank) noexcept;
    [[nodiscard]] static std::string_view hero_to_string(CkptSaveHero hero) noexcept;
    [[nodiscard]] static std::string_view difficulty_to_string(UnlockExtDifficulty diff) noexcept;

private:
    [[nodiscard]] static CkptSaveRank evaluate_time_rank(float time_sec, float par_sec) noexcept;
    [[nodiscard]] static CkptSaveRank evaluate_defense_rank(uint32_t damage, uint32_t max_zero_dmg) noexcept;
    [[nodiscard]] static CkptSaveRank evaluate_vpoints_rank(uint32_t v_pts, uint32_t target_v_pts) noexcept;
    [[nodiscard]] static CkptSaveRank combine_ranks(
        CkptSaveRank t_rank,
        CkptSaveRank d_rank,
        CkptSaveRank v_rank
    ) noexcept;

    CkptSaveHero        hero_            = CkptSaveHero::Joe;
    UnlockExtDifficulty difficulty_      = UnlockExtDifficulty::Adult;
    uint8_t             save_slot_index_ = 0u;
    std::array<SpeedrunRankTargets, kEpisodeCount>    targets_{};
    std::array<SpeedrunEpisodeSummary, kEpisodeCount> episodes_{};
    std::vector<SpeedrunSceneSplit>                   splits_{};
};

} // namespace vj::decompiled

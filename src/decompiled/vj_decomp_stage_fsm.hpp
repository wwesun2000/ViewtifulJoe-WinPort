#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace vj::decompiled {

inline constexpr uint8_t kTotalEpisodes = 7u;
inline constexpr uint8_t kMaxScenesPerEpisode = 5u;

// Verified difficulty unlock flag bits mirrored from g_sys+0xD4 (re_anchors_phase4_gameplay.json)
inline constexpr uint32_t kDifficultyFlagVRated      = 0x01u;
inline constexpr uint32_t kDifficultyFlagUltraVRated = 0x02u;

enum class EpisodeId : uint8_t {
    Episode1_TheaterAndCity  = 1u,
    Episode2_RedHot          = 2u,
    Episode3_Undersea        = 3u,
    Episode4_Escape          = 4u,
    Episode5_Thunderboy      = 5u,
    Episode6_MagnificentFive = 6u,
    Episode7_FinalBattle     = 7u
};

enum class StageDifficulty : uint8_t {
    Sweet       = 0u,
    Kids        = 1u,
    Adult       = 2u,
    VRated      = 3u,
    UltraVRated = 4u
};

enum class ClearRank : uint8_t {
    D        = 0u,
    C        = 1u,
    B        = 2u,
    A        = 3u,
    V        = 4u,
    RainbowV = 5u
};

enum class StagePhase : uint8_t {
    Idle               = 0u,
    EpisodeIntro       = 1u,
    ActiveScene        = 2u,
    FilmGateTransition = 3u,
    BossEncounter      = 4u,
    EpisodeResult      = 5u,
    InterEpisodeShop   = 6u,
    CampaignComplete   = 7u
};

struct SceneDescriptor {
    uint16_t scene_id = 0u;
    std::string_view code{};
    std::string_view message_bank_path{};
    bool has_film_gate = false;
    bool is_boss_encounter = false;
};

struct EpisodeDescriptor {
    EpisodeId id = EpisodeId::Episode1_TheaterAndCity;
    uint8_t episode_number = 1u;
    std::string_view slug{};
    std::string_view title{};
    std::string_view bgm_bank_path{};
    std::string_view climax_bgm_bank_path{};
    uint32_t par_time_seconds = 600u;
    uint32_t par_v_points = 4000u;
    uint8_t scene_count = 0u;
    std::array<SceneDescriptor, kMaxScenesPerEpisode> scenes{};
};

struct StageClearMetrics {
    uint32_t clear_time_seconds = 0u;
    uint32_t damage_taken = 0u;
    uint32_t v_points = 0u;
    uint32_t continues_used = 0u;
};

struct StageClearEvaluation {
    ClearRank time_rank = ClearRank::D;
    ClearRank defense_rank = ClearRank::D;
    ClearRank v_points_rank = ClearRank::D;
    ClearRank overall_rank = ClearRank::D;
    uint32_t rank_points_sum = 0u;
    uint32_t bonus_v_points_awarded = 0u;
};

struct DifficultyUnlockState {
    uint32_t unlock_flags = 0u;
    uint8_t cleared_episodes_mask = 0u;

    [[nodiscard]] bool is_unlocked(StageDifficulty difficulty) const noexcept;
    [[nodiscard]] uint8_t title_layout_mode() const noexcept;
    [[nodiscard]] bool is_episode_cleared(EpisodeId episode) const noexcept;
    [[nodiscard]] bool all_episodes_cleared() const noexcept;
    void record_episode_clear(EpisodeId episode, StageDifficulty difficulty) noexcept;
};

[[nodiscard]] const std::array<EpisodeDescriptor, kTotalEpisodes>& get_episode_catalog() noexcept;
[[nodiscard]] const EpisodeDescriptor* find_episode(EpisodeId episode) noexcept;
[[nodiscard]] const EpisodeDescriptor* find_episode_by_number(uint8_t episode_number) noexcept;
[[nodiscard]] std::string_view clear_rank_to_string(ClearRank rank) noexcept;
[[nodiscard]] std::string_view difficulty_to_string(StageDifficulty difficulty) noexcept;

[[nodiscard]] ClearRank evaluate_time_rank(uint32_t clear_time_seconds, uint32_t par_time_seconds) noexcept;
[[nodiscard]] ClearRank evaluate_defense_rank(uint32_t damage_taken, uint32_t continues_used) noexcept;
[[nodiscard]] ClearRank evaluate_v_points_rank(uint32_t v_points, uint32_t par_v_points) noexcept;
[[nodiscard]] StageClearEvaluation evaluate_episode_clear(EpisodeId episode, const StageClearMetrics& metrics) noexcept;

class StageFsm {
public:
    StageFsm() noexcept = default;
    explicit StageFsm(DifficultyUnlockState initial_unlocks) noexcept;

    [[nodiscard]] bool start_campaign(
        StageDifficulty difficulty,
        EpisodeId start_episode = EpisodeId::Episode1_TheaterAndCity) noexcept;
    [[nodiscard]] bool begin_episode(EpisodeId episode) noexcept;
    [[nodiscard]] bool advance_from_intro() noexcept;
    [[nodiscard]] bool trigger_film_gate() noexcept;
    [[nodiscard]] bool complete_film_gate_transition() noexcept;
    [[nodiscard]] std::optional<StageClearEvaluation> complete_episode(const StageClearMetrics& metrics) noexcept;
    [[nodiscard]] bool open_inter_episode_shop() noexcept;
    [[nodiscard]] bool advance_to_next_episode() noexcept;
    void reset_to_idle() noexcept;

    [[nodiscard]] StagePhase phase() const noexcept { return phase_; }
    [[nodiscard]] StageDifficulty difficulty() const noexcept { return difficulty_; }
    [[nodiscard]] EpisodeId current_episode_id() const noexcept { return current_episode_; }
    [[nodiscard]] uint8_t current_scene_index() const noexcept { return current_scene_index_; }
    [[nodiscard]] uint32_t film_gates_crossed() const noexcept { return film_gates_crossed_; }
    [[nodiscard]] uint64_t total_v_points_bank() const noexcept { return total_v_points_bank_; }

    [[nodiscard]] const EpisodeDescriptor* current_episode() const noexcept;
    [[nodiscard]] const SceneDescriptor* current_scene() const noexcept;
    [[nodiscard]] std::string_view active_bgm_bank() const noexcept;
    [[nodiscard]] const DifficultyUnlockState& unlocks() const noexcept { return unlocks_; }
    [[nodiscard]] std::optional<ClearRank> best_rank_for(EpisodeId episode) const noexcept;
    [[nodiscard]] const StageClearEvaluation& last_evaluation() const noexcept { return last_evaluation_; }

private:
    StagePhase phase_ = StagePhase::Idle;
    StageDifficulty difficulty_ = StageDifficulty::Kids;
    EpisodeId current_episode_ = EpisodeId::Episode1_TheaterAndCity;
    uint8_t current_scene_index_ = 0u;
    uint32_t film_gates_crossed_ = 0u;
    uint64_t total_v_points_bank_ = 0u;
    DifficultyUnlockState unlocks_{};
    StageClearEvaluation last_evaluation_{};
    std::array<std::optional<ClearRank>, kTotalEpisodes> best_ranks_{};
};

} // namespace vj::decompiled

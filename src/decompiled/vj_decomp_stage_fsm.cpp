#include "vj_decomp_stage_fsm.hpp"

namespace vj::decompiled {

namespace {

constexpr uint8_t episode_to_index(EpisodeId episode) noexcept {
    const uint8_t num = static_cast<uint8_t>(episode);
    if (num < 1u || num > kTotalEpisodes) {
        return kTotalEpisodes;
    }
    return static_cast<uint8_t>(num - 1u);
}

constexpr uint32_t rank_to_points(ClearRank rank) noexcept {
    switch (rank) {
        case ClearRank::D:        return 0u;
        case ClearRank::C:        return 1u;
        case ClearRank::B:        return 2u;
        case ClearRank::A:        return 3u;
        case ClearRank::V:        return 4u;
        case ClearRank::RainbowV: return 5u;
    }
    return 0u;
}

constexpr ClearRank points_to_base_rank(uint32_t points) noexcept {
    if (points >= 4u) {
        return ClearRank::V;
    }
    if (points == 3u) {
        return ClearRank::A;
    }
    if (points == 2u) {
        return ClearRank::B;
    }
    if (points == 1u) {
        return ClearRank::C;
    }
    return ClearRank::D;
}

constexpr uint32_t bonus_v_points_for_rank(ClearRank rank) noexcept {
    switch (rank) {
        case ClearRank::RainbowV: return 5000u;
        case ClearRank::V:        return 3000u;
        case ClearRank::A:        return 1500u;
        case ClearRank::B:        return 800u;
        case ClearRank::C:        return 300u;
        case ClearRank::D:        return 0u;
    }
    return 0u;
}

} // namespace

bool DifficultyUnlockState::is_unlocked(StageDifficulty difficulty) const noexcept {
    switch (difficulty) {
        case StageDifficulty::Sweet:
        case StageDifficulty::Kids:
        case StageDifficulty::Adult:
            return true;
        case StageDifficulty::VRated:
            return (unlock_flags & kDifficultyFlagVRated) != 0u;
        case StageDifficulty::UltraVRated:
            return (unlock_flags & kDifficultyFlagUltraVRated) != 0u;
    }
    return false;
}

uint8_t DifficultyUnlockState::title_layout_mode() const noexcept {
    if ((unlock_flags & kDifficultyFlagUltraVRated) != 0u) {
        return 7u;
    }
    if ((unlock_flags & kDifficultyFlagVRated) != 0u) {
        return 3u;
    }
    return 0u;
}

bool DifficultyUnlockState::is_episode_cleared(EpisodeId episode) const noexcept {
    const uint8_t idx = episode_to_index(episode);
    if (idx >= kTotalEpisodes) {
        return false;
    }
    return (cleared_episodes_mask & static_cast<uint8_t>(1u << idx)) != 0u;
}

bool DifficultyUnlockState::all_episodes_cleared() const noexcept {
    constexpr uint8_t kAllSevenMask = static_cast<uint8_t>((1u << kTotalEpisodes) - 1u);
    return (cleared_episodes_mask & kAllSevenMask) == kAllSevenMask;
}

void DifficultyUnlockState::record_episode_clear(EpisodeId episode, StageDifficulty difficulty) noexcept {
    const uint8_t idx = episode_to_index(episode);
    if (idx >= kTotalEpisodes) {
        return;
    }
    cleared_episodes_mask = static_cast<uint8_t>(cleared_episodes_mask | static_cast<uint8_t>(1u << idx));

    if (episode == EpisodeId::Episode7_FinalBattle) {
        if (difficulty == StageDifficulty::Adult) {
            unlock_flags |= kDifficultyFlagVRated;
        } else if (difficulty == StageDifficulty::VRated || difficulty == StageDifficulty::UltraVRated) {
            unlock_flags |= (kDifficultyFlagVRated | kDifficultyFlagUltraVRated);
        }
    }
}

const std::array<EpisodeDescriptor, kTotalEpisodes>& get_episode_catalog() noexcept {
    static const std::array<EpisodeDescriptor, kTotalEpisodes> kCatalog = {{
        EpisodeDescriptor{
            EpisodeId::Episode1_TheaterAndCity,
            1u,
            "episode_1_theater_and_city",
            "Episode 1: Theater & City",
            "/bgm/stage00.bkr",
            "",
            600u,
            4000u,
            4u,
            {{
                SceneDescriptor{0u, "st000", "/core/st000mes.eff", true, false},
                SceneDescriptor{1u, "st001", "/core/st001mes.eff", true, false},
                SceneDescriptor{2u, "st002", "/core/st002mes.eff", true, false},
                SceneDescriptor{4u, "st004", "/core/st004mes.eff", false, true},
                SceneDescriptor{}
            }}
        },
        EpisodeDescriptor{
            EpisodeId::Episode2_RedHot,
            2u,
            "episode_2_red_hot",
            "Episode 2: Red Hot",
            "/bgm/stage01.bkr",
            "",
            720u,
            5500u,
            3u,
            {{
                SceneDescriptor{10u, "st010", "/core/st010mes.eff", true, false},
                SceneDescriptor{11u, "st011", "/core/st011mes.eff", true, false},
                SceneDescriptor{12u, "st012", "/core/st012mes.eff", false, true},
                SceneDescriptor{},
                SceneDescriptor{}
            }}
        },
        EpisodeDescriptor{
            EpisodeId::Episode3_Undersea,
            3u,
            "episode_3_undersea",
            "Episode 3: Undersea",
            "/bgm/stage02.bkr",
            "",
            780u,
            6500u,
            3u,
            {{
                SceneDescriptor{20u, "st020", "/core/st020mes.eff", true, false},
                SceneDescriptor{21u, "st021", "/core/st021mes.eff", true, false},
                SceneDescriptor{22u, "st022", "/core/st022mes.eff", false, true},
                SceneDescriptor{},
                SceneDescriptor{}
            }}
        },
        EpisodeDescriptor{
            EpisodeId::Episode4_Escape,
            4u,
            "episode_4_escape",
            "Episode 4: Escape",
            "/bgm/stage03.bkr",
            "",
            900u,
            8000u,
            5u,
            {{
                SceneDescriptor{30u, "st030", "/core/st030mes.eff", true, false},
                SceneDescriptor{31u, "st031", "/core/st031mes.eff", true, false},
                SceneDescriptor{32u, "st032", "/core/st032mes.eff", true, false},
                SceneDescriptor{33u, "st033", "/core/st033mes.eff", true, false},
                SceneDescriptor{34u, "st034", "/core/st034mes.eff", false, true}
            }}
        },
        EpisodeDescriptor{
            EpisodeId::Episode5_Thunderboy,
            5u,
            "episode_5_thunderboy",
            "Episode 5: Thunderboy",
            "/bgm/stage04.bkr",
            "",
            780u,
            7500u,
            3u,
            {{
                SceneDescriptor{40u, "st040", "/core/st040mes.eff", true, false},
                SceneDescriptor{41u, "st041", "/core/st041mes.eff", true, false},
                SceneDescriptor{42u, "st042", "/core/st042mes.eff", false, true},
                SceneDescriptor{},
                SceneDescriptor{}
            }}
        },
        EpisodeDescriptor{
            EpisodeId::Episode6_MagnificentFive,
            6u,
            "episode_6_magnificent_five",
            "Episode 6: Magnificent Five",
            "/bgm/stage05.bkr",
            "",
            840u,
            9500u,
            5u,
            {{
                SceneDescriptor{51u, "st051", "/core/st051mes.eff", true, true},
                SceneDescriptor{52u, "st052", "/core/st052mes.eff", true, true},
                SceneDescriptor{53u, "st053", "/core/st053mes.eff", true, true},
                SceneDescriptor{54u, "st054", "/core/st054mes.eff", true, true},
                SceneDescriptor{55u, "st055", "/core/st055mes.eff", false, true}
            }}
        },
        EpisodeDescriptor{
            EpisodeId::Episode7_FinalBattle,
            7u,
            "episode_7_final_battle",
            "Episode 7: Final Battle",
            "/bgm/stage06.bkr",
            "/bgm/stage08.bkr",
            960u,
            12000u,
            5u,
            {{
                SceneDescriptor{60u, "st060", "/core/st060mes.eff", true, false},
                SceneDescriptor{61u, "st061", "/core/st061mes.eff", true, false},
                SceneDescriptor{62u, "st062", "/core/st062mes.eff", true, false},
                SceneDescriptor{63u, "st063", "/core/st063mes.eff", true, true},
                SceneDescriptor{64u, "st064", "/core/st064mes.eff", false, true}
            }}
        }
    }};
    return kCatalog;
}

const EpisodeDescriptor* find_episode(EpisodeId episode) noexcept {
    const uint8_t idx = episode_to_index(episode);
    if (idx >= kTotalEpisodes) {
        return nullptr;
    }
    return &get_episode_catalog()[idx];
}

const EpisodeDescriptor* find_episode_by_number(uint8_t episode_number) noexcept {
    if (episode_number < 1u || episode_number > kTotalEpisodes) {
        return nullptr;
    }
    return &get_episode_catalog()[static_cast<uint8_t>(episode_number - 1u)];
}

std::string_view clear_rank_to_string(ClearRank rank) noexcept {
    switch (rank) {
        case ClearRank::D:        return "D";
        case ClearRank::C:        return "C";
        case ClearRank::B:        return "B";
        case ClearRank::A:        return "A";
        case ClearRank::V:        return "V";
        case ClearRank::RainbowV: return "Rainbow-V";
    }
    return "D";
}

std::string_view difficulty_to_string(StageDifficulty difficulty) noexcept {
    switch (difficulty) {
        case StageDifficulty::Sweet:       return "SWEET";
        case StageDifficulty::Kids:        return "KIDS";
        case StageDifficulty::Adult:       return "ADULT";
        case StageDifficulty::VRated:      return "V-RATED";
        case StageDifficulty::UltraVRated: return "ULTRA V-RATED";
    }
    return "KIDS";
}

ClearRank evaluate_time_rank(uint32_t clear_time_seconds, uint32_t par_time_seconds) noexcept {
    if (par_time_seconds == 0u) {
        return ClearRank::D;
    }
    const uint64_t t = static_cast<uint64_t>(clear_time_seconds) * 100u;
    const uint64_t par = static_cast<uint64_t>(par_time_seconds);
    if (t <= par * 100u) {
        return ClearRank::V;
    }
    if (t <= par * 125u) {
        return ClearRank::A;
    }
    if (t <= par * 150u) {
        return ClearRank::B;
    }
    if (t <= par * 185u) {
        return ClearRank::C;
    }
    return ClearRank::D;
}

ClearRank evaluate_defense_rank(uint32_t damage_taken, uint32_t continues_used) noexcept {
    if (continues_used == 0u && damage_taken == 0u) {
        return ClearRank::V;
    }
    if (continues_used == 0u && damage_taken <= 4u) {
        return ClearRank::A;
    }
    if (continues_used == 0u && damage_taken <= 10u) {
        return ClearRank::B;
    }
    if (continues_used <= 1u && damage_taken <= 20u) {
        return ClearRank::C;
    }
    return ClearRank::D;
}

ClearRank evaluate_v_points_rank(uint32_t v_points, uint32_t par_v_points) noexcept {
    if (par_v_points == 0u) {
        return ClearRank::D;
    }
    const uint64_t pts = static_cast<uint64_t>(v_points) * 100u;
    const uint64_t par = static_cast<uint64_t>(par_v_points);
    if (pts >= par * 100u) {
        return ClearRank::V;
    }
    if (pts >= par * 80u) {
        return ClearRank::A;
    }
    if (pts >= par * 60u) {
        return ClearRank::B;
    }
    if (pts >= par * 40u) {
        return ClearRank::C;
    }
    return ClearRank::D;
}

StageClearEvaluation evaluate_episode_clear(EpisodeId episode, const StageClearMetrics& metrics) noexcept {
    StageClearEvaluation eval{};
    const EpisodeDescriptor* desc = find_episode(episode);
    if (desc == nullptr) {
        return eval;
    }

    eval.time_rank = evaluate_time_rank(metrics.clear_time_seconds, desc->par_time_seconds);
    eval.defense_rank = evaluate_defense_rank(metrics.damage_taken, metrics.continues_used);
    eval.v_points_rank = evaluate_v_points_rank(metrics.v_points, desc->par_v_points);
    eval.rank_points_sum =
        rank_to_points(eval.time_rank) +
        rank_to_points(eval.defense_rank) +
        rank_to_points(eval.v_points_rank);

    if (eval.time_rank == ClearRank::V &&
        eval.defense_rank == ClearRank::V &&
        eval.v_points_rank == ClearRank::V &&
        metrics.continues_used == 0u &&
        metrics.damage_taken == 0u) {
        eval.overall_rank = ClearRank::RainbowV;
    } else {
        uint32_t avg_points = eval.rank_points_sum / 3u;
        if (metrics.continues_used > 0u && avg_points > 3u) {
            avg_points = 3u;
        }
        eval.overall_rank = points_to_base_rank(avg_points);
    }

    eval.bonus_v_points_awarded = bonus_v_points_for_rank(eval.overall_rank);
    return eval;
}

StageFsm::StageFsm(DifficultyUnlockState initial_unlocks) noexcept
    : unlocks_(initial_unlocks) {}

bool StageFsm::start_campaign(StageDifficulty difficulty, EpisodeId start_episode) noexcept {
    if (!unlocks_.is_unlocked(difficulty)) {
        return false;
    }
    if (find_episode(start_episode) == nullptr) {
        return false;
    }
    difficulty_ = difficulty;
    film_gates_crossed_ = 0u;
    total_v_points_bank_ = 0u;
    return begin_episode(start_episode);
}

bool StageFsm::begin_episode(EpisodeId episode) noexcept {
    const EpisodeDescriptor* desc = find_episode(episode);
    if (desc == nullptr || desc->scene_count == 0u) {
        return false;
    }
    current_episode_ = episode;
    current_scene_index_ = 0u;
    phase_ = StagePhase::EpisodeIntro;
    return true;
}

bool StageFsm::advance_from_intro() noexcept {
    if (phase_ != StagePhase::EpisodeIntro) {
        return false;
    }
    const SceneDescriptor* scene = current_scene();
    if (scene == nullptr) {
        return false;
    }
    phase_ = scene->is_boss_encounter ? StagePhase::BossEncounter : StagePhase::ActiveScene;
    return true;
}

bool StageFsm::trigger_film_gate() noexcept {
    if (phase_ != StagePhase::ActiveScene && phase_ != StagePhase::BossEncounter) {
        return false;
    }
    const EpisodeDescriptor* ep = current_episode();
    const SceneDescriptor* scene = current_scene();
    if (ep == nullptr || scene == nullptr) {
        return false;
    }
    if (!scene->has_film_gate || static_cast<uint8_t>(current_scene_index_ + 1u) >= ep->scene_count) {
        return false;
    }
    phase_ = StagePhase::FilmGateTransition;
    return true;
}

bool StageFsm::complete_film_gate_transition() noexcept {
    if (phase_ != StagePhase::FilmGateTransition) {
        return false;
    }
    const EpisodeDescriptor* ep = current_episode();
    if (ep == nullptr || static_cast<uint8_t>(current_scene_index_ + 1u) >= ep->scene_count) {
        return false;
    }
    ++current_scene_index_;
    ++film_gates_crossed_;
    const SceneDescriptor* next_scene = current_scene();
    if (next_scene == nullptr) {
        return false;
    }
    phase_ = next_scene->is_boss_encounter ? StagePhase::BossEncounter : StagePhase::ActiveScene;
    return true;
}

std::optional<StageClearEvaluation> StageFsm::complete_episode(const StageClearMetrics& metrics) noexcept {
    if (phase_ != StagePhase::BossEncounter && phase_ != StagePhase::ActiveScene) {
        return std::nullopt;
    }
    const EpisodeDescriptor* ep = current_episode();
    if (ep == nullptr) {
        return std::nullopt;
    }
    if (static_cast<uint8_t>(current_scene_index_ + 1u) != ep->scene_count) {
        return std::nullopt;
    }

    last_evaluation_ = evaluate_episode_clear(current_episode_, metrics);
    total_v_points_bank_ += static_cast<uint64_t>(metrics.v_points) + last_evaluation_.bonus_v_points_awarded;
    unlocks_.record_episode_clear(current_episode_, difficulty_);

    const uint8_t idx = episode_to_index(current_episode_);
    if (idx < kTotalEpisodes) {
        const auto& prev = best_ranks_[idx];
        if (!prev.has_value() ||
            static_cast<uint8_t>(last_evaluation_.overall_rank) > static_cast<uint8_t>(prev.value())) {
            best_ranks_[idx] = last_evaluation_.overall_rank;
        }
    }

    phase_ = StagePhase::EpisodeResult;
    return last_evaluation_;
}

bool StageFsm::open_inter_episode_shop() noexcept {
    if (phase_ != StagePhase::EpisodeResult) {
        return false;
    }
    if (current_episode_ == EpisodeId::Episode7_FinalBattle) {
        phase_ = StagePhase::CampaignComplete;
    } else {
        phase_ = StagePhase::InterEpisodeShop;
    }
    return true;
}

bool StageFsm::advance_to_next_episode() noexcept {
    if (phase_ != StagePhase::InterEpisodeShop) {
        return false;
    }
    const uint8_t next_num = static_cast<uint8_t>(static_cast<uint8_t>(current_episode_) + 1u);
    if (next_num > kTotalEpisodes) {
        phase_ = StagePhase::CampaignComplete;
        return false;
    }
    return begin_episode(static_cast<EpisodeId>(next_num));
}

void StageFsm::reset_to_idle() noexcept {
    phase_ = StagePhase::Idle;
    current_episode_ = EpisodeId::Episode1_TheaterAndCity;
    current_scene_index_ = 0u;
    film_gates_crossed_ = 0u;
}

const EpisodeDescriptor* StageFsm::current_episode() const noexcept {
    return find_episode(current_episode_);
}

const SceneDescriptor* StageFsm::current_scene() const noexcept {
    const EpisodeDescriptor* ep = current_episode();
    if (ep == nullptr || current_scene_index_ >= ep->scene_count) {
        return nullptr;
    }
    return &ep->scenes[current_scene_index_];
}

std::string_view StageFsm::active_bgm_bank() const noexcept {
    const EpisodeDescriptor* ep = current_episode();
    if (ep == nullptr) {
        return "";
    }
    if (!ep->climax_bgm_bank_path.empty() &&
        phase_ == StagePhase::BossEncounter &&
        static_cast<uint8_t>(current_scene_index_ + 1u) == ep->scene_count) {
        return ep->climax_bgm_bank_path;
    }
    return ep->bgm_bank_path;
}

std::optional<ClearRank> StageFsm::best_rank_for(EpisodeId episode) const noexcept {
    const uint8_t idx = episode_to_index(episode);
    if (idx >= kTotalEpisodes) {
        return std::nullopt;
    }
    return best_ranks_[idx];
}

} // namespace vj::decompiled

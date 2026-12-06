#include "decompiled/vj_decomp_speedrun_split_tracker.hpp"

#include <algorithm>
#include <cstdio>
#include <sstream>

namespace vj::decompiled {

namespace {

inline std::string escape_json_str(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 4u);
    for (char c : s) {
        if (c == '"' || c == '\\') {
            out.push_back('\\');
            out.push_back(c);
        } else if (c == '\n') {
            out += "\\n";
        } else {
            out.push_back(c);
        }
    }
    return out;
}

inline std::string fmt_float2(float v) {
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(v));
    return std::string(buf);
}

constexpr std::array<SpeedrunRankTargets, VjDecompSpeedrunSplitTracker::kEpisodeCount> kDefaultEpisodeTargets = {{
    { 360.0f, 0u, 12000u }, // Ep 1
    { 420.0f, 0u, 15000u }, // Ep 2
    { 480.0f, 0u, 18000u }, // Ep 3
    { 540.0f, 0u, 20000u }, // Ep 4
    { 600.0f, 0u, 22000u }, // Ep 5
    { 540.0f, 0u, 24000u }, // Ep 6
    { 720.0f, 0u, 30000u }  // Ep 7
}};

} // namespace

void VjDecompSpeedrunSplitTracker::start_run(
    CkptSaveHero hero,
    UnlockExtDifficulty difficulty,
    uint8_t save_slot_index
) {
    hero_            = hero;
    difficulty_      = difficulty;
    save_slot_index_ = (save_slot_index < kCkptSaveSlotCount) ? save_slot_index : 0u;
    targets_         = kDefaultEpisodeTargets;
    splits_.clear();
    for (size_t i = 0u; i < kEpisodeCount; ++i) {
        episodes_[i] = SpeedrunEpisodeSummary{};
        episodes_[i].episode_index = static_cast<uint8_t>(i + 1u);
    }
}

void VjDecompSpeedrunSplitTracker::set_episode_targets(
    uint8_t episode_index,
    const SpeedrunRankTargets& targets
) noexcept {
    if (episode_index >= 1u && episode_index <= kEpisodeCount) {
        targets_[static_cast<size_t>(episode_index - 1u)] = targets;
    }
}

SpeedrunRankTargets VjDecompSpeedrunSplitTracker::targets_for_episode(uint8_t episode_index) const noexcept {
    if (episode_index >= 1u && episode_index <= kEpisodeCount) {
        return targets_[static_cast<size_t>(episode_index - 1u)];
    }
    return SpeedrunRankTargets{};
}

CkptSaveRank VjDecompSpeedrunSplitTracker::evaluate_time_rank(float time_sec, float par_sec) noexcept {
    if (par_sec <= 0.0f) return CkptSaveRank::V;
    if (time_sec <= par_sec)        return CkptSaveRank::V;
    if (time_sec <= par_sec * 1.25f) return CkptSaveRank::A;
    if (time_sec <= par_sec * 1.50f) return CkptSaveRank::B;
    if (time_sec <= par_sec * 2.00f) return CkptSaveRank::C;
    return CkptSaveRank::D;
}

CkptSaveRank VjDecompSpeedrunSplitTracker::evaluate_defense_rank(uint32_t damage, uint32_t max_zero_dmg) noexcept {
    if (damage <= max_zero_dmg)     return CkptSaveRank::V;
    if (damage <= max_zero_dmg + 2u) return CkptSaveRank::A;
    if (damage <= max_zero_dmg + 5u) return CkptSaveRank::B;
    if (damage <= max_zero_dmg + 9u) return CkptSaveRank::C;
    return CkptSaveRank::D;
}

CkptSaveRank VjDecompSpeedrunSplitTracker::evaluate_vpoints_rank(uint32_t v_pts, uint32_t target_v_pts) noexcept {
    if (target_v_pts == 0u || v_pts >= target_v_pts) return CkptSaveRank::V;
    if (v_pts * 100u >= target_v_pts * 80u)          return CkptSaveRank::A;
    if (v_pts * 100u >= target_v_pts * 60u)          return CkptSaveRank::B;
    if (v_pts * 100u >= target_v_pts * 40u)          return CkptSaveRank::C;
    return CkptSaveRank::D;
}

CkptSaveRank VjDecompSpeedrunSplitTracker::combine_ranks(
    CkptSaveRank t_rank,
    CkptSaveRank d_rank,
    CkptSaveRank v_rank
) noexcept {
    if (t_rank == CkptSaveRank::V && d_rank == CkptSaveRank::V && v_rank == CkptSaveRank::V) {
        return CkptSaveRank::RainbowV;
    }
    const uint32_t sum = static_cast<uint32_t>(t_rank) +
                         static_cast<uint32_t>(d_rank) +
                         static_cast<uint32_t>(v_rank);
    const uint32_t avg = (sum + 1u) / 3u;
    if (avg >= static_cast<uint32_t>(CkptSaveRank::V)) return CkptSaveRank::V;
    if (avg == static_cast<uint32_t>(CkptSaveRank::A)) return CkptSaveRank::A;
    if (avg == static_cast<uint32_t>(CkptSaveRank::B)) return CkptSaveRank::B;
    if (avg == static_cast<uint32_t>(CkptSaveRank::C)) return CkptSaveRank::C;
    return CkptSaveRank::D;
}

bool VjDecompSpeedrunSplitTracker::record_scene_split(
    uint8_t episode_index,
    uint8_t scene_index,
    std::string_view scene_label,
    float split_time_sec,
    uint32_t damage_taken,
    uint32_t v_points_earned
) {
    if (episode_index < 1u || episode_index > kEpisodeCount || split_time_sec < 0.0f) {
        return false;
    }
    const auto& tgt = targets_[static_cast<size_t>(episode_index - 1u)];
    SpeedrunSceneSplit s{};
    s.episode_index   = episode_index;
    s.scene_index     = scene_index;
    s.scene_label     = std::string(scene_label);
    s.split_time_sec  = split_time_sec;
    s.damage_taken    = damage_taken;
    s.v_points_earned = v_points_earned;
    s.time_rank       = evaluate_time_rank(split_time_sec, tgt.rainbow_v_max_time_sec);
    s.defense_rank    = evaluate_defense_rank(damage_taken, tgt.rainbow_v_max_damage_hit);
    s.v_points_rank   = evaluate_vpoints_rank(v_points_earned, tgt.rainbow_v_min_v_points);
    s.overall_rank    = combine_ranks(s.time_rank, s.defense_rank, s.v_points_rank);
    splits_.push_back(std::move(s));

    auto& ep = episodes_[static_cast<size_t>(episode_index - 1u)];
    ++ep.scenes_cleared;
    ep.total_time_sec += split_time_sec;
    ep.total_damage   += damage_taken;
    ep.total_v_points += v_points_earned;
    return true;
}

bool VjDecompSpeedrunSplitTracker::complete_episode(uint8_t episode_index) {
    if (episode_index < 1u || episode_index > kEpisodeCount) {
        return false;
    }
    const size_t idx = static_cast<size_t>(episode_index - 1u);
    auto& ep  = episodes_[idx];
    const auto& tgt = targets_[idx];

    ep.completed     = true;
    ep.time_rank     = evaluate_time_rank(ep.total_time_sec, tgt.rainbow_v_max_time_sec);
    ep.defense_rank  = evaluate_defense_rank(ep.total_damage, tgt.rainbow_v_max_damage_hit);
    ep.v_points_rank = evaluate_vpoints_rank(ep.total_v_points, tgt.rainbow_v_min_v_points);
    ep.episode_rank  = combine_ranks(ep.time_rank, ep.defense_rank, ep.v_points_rank);
    return true;
}

SpeedrunLivePace VjDecompSpeedrunSplitTracker::live_pace() const noexcept {
    SpeedrunLivePace pace{};
    float par_sum = 0.0f;
    uint32_t rank_sum = 0u;
    bool all_rainbow = true;

    for (size_t i = 0u; i < kEpisodeCount; ++i) {
        const auto& ep = episodes_[i];
        pace.cumulative_time_sec += ep.total_time_sec;
        pace.cumulative_damage   += ep.total_damage;
        pace.cumulative_v_points += ep.total_v_points;
        if (ep.completed) {
            ++pace.episodes_completed;
            par_sum  += targets_[i].rainbow_v_max_time_sec;
            rank_sum += static_cast<uint32_t>(ep.episode_rank);
            if (ep.episode_rank != CkptSaveRank::RainbowV) {
                all_rainbow = false;
            }
        }
    }

    pace.par_time_delta_sec = pace.cumulative_time_sec - par_sum;
    pace.on_rainbow_v_pace  = (pace.episodes_completed > 0u) ? all_rainbow : (pace.cumulative_damage == 0u);

    if (pace.episodes_completed == 0u) {
        pace.projected_campaign_rank = CkptSaveRank::None;
    } else if (all_rainbow) {
        pace.projected_campaign_rank = CkptSaveRank::RainbowV;
    } else {
        const uint32_t avg = rank_sum / static_cast<uint32_t>(pace.episodes_completed);
        pace.projected_campaign_rank = static_cast<CkptSaveRank>(
            std::clamp<uint32_t>(avg, static_cast<uint32_t>(CkptSaveRank::D), static_cast<uint32_t>(CkptSaveRank::V)));
    }
    return pace;
}

const SpeedrunEpisodeSummary& VjDecompSpeedrunSplitTracker::episode_summary(uint8_t episode_index) const noexcept {
    const size_t idx = (episode_index >= 1u && episode_index <= kEpisodeCount)
        ? static_cast<size_t>(episode_index - 1u)
        : 0u;
    return episodes_[idx];
}

CkptSaveSlotData VjDecompSpeedrunSplitTracker::to_ckpt_save_slot(uint32_t timestamp_sec) const noexcept {
    CkptSaveSlotData slot{};
    slot.slot_index         = save_slot_index_;
    slot.hero               = hero_;
    slot.save_timestamp_sec = timestamp_sec;
    slot.v_watch_heart_level = 5u;
    slot.v_watch_vfx_level   = 5u;

    uint8_t cleared_mask = 0u;
    uint8_t next_ep      = 1u;
    float total_time     = 0.0f;
    uint32_t total_vp    = 0u;

    for (size_t i = 0u; i < kEpisodeCount; ++i) {
        total_time += episodes_[i].total_time_sec;
        total_vp   += episodes_[i].total_v_points;
        if (episodes_[i].completed) {
            cleared_mask = static_cast<uint8_t>(cleared_mask | (1u << i));
            slot.best_ranks[i] = episodes_[i].episode_rank;
            if (i + 1u < kEpisodeCount) {
                next_ep = static_cast<uint8_t>(i + 2u);
            } else {
                next_ep = static_cast<uint8_t>(kEpisodeCount);
            }
        }
    }

    slot.cleared_episodes_mask = cleared_mask;
    slot.current_episode       = next_ep;
    slot.v_points              = total_vp;
    slot.playtime_seconds      = static_cast<uint32_t>(total_time);

    if (cleared_mask == 0x7Fu) {
        if (difficulty_ == UnlockExtDifficulty::Sweet) {
            slot.difficulty_flags |= kCkptFlagSweetCleared;
        } else if (difficulty_ == UnlockExtDifficulty::Adult) {
            slot.difficulty_flags |= kCkptFlagVRatedUnlocked;
        } else if (difficulty_ == UnlockExtDifficulty::VRated || difficulty_ == UnlockExtDifficulty::UltraVRated) {
            slot.difficulty_flags |= (kCkptFlagVRatedUnlocked | kCkptFlagUltraVRated);
        }
    }
    return slot;
}

void VjDecompSpeedrunSplitTracker::load_from_ckpt_save_slot(
    const CkptSaveSlotData& slot,
    UnlockExtDifficulty difficulty
) {
    start_run(slot.hero, difficulty, slot.slot_index);
    for (size_t i = 0u; i < kEpisodeCount; ++i) {
        const bool is_cleared = ((slot.cleared_episodes_mask >> i) & 1u) != 0u;
        episodes_[i].completed    = is_cleared;
        episodes_[i].episode_rank = slot.best_ranks[i];
    }
}

std::string VjDecompSpeedrunSplitTracker::export_json() const {
    const auto pace = live_pace();
    std::ostringstream oss;
    oss << "{\n";
    oss << "  \"hero\": \"" << hero_to_string(hero_) << "\",\n";
    oss << "  \"difficulty\": \"" << difficulty_to_string(difficulty_) << "\",\n";
    oss << "  \"episodes_completed\": " << static_cast<uint32_t>(pace.episodes_completed) << ",\n";
    oss << "  \"cumulative_time_sec\": " << fmt_float2(pace.cumulative_time_sec) << ",\n";
    oss << "  \"on_rainbow_v_pace\": " << (pace.on_rainbow_v_pace ? "true" : "false") << ",\n";
    oss << "  \"projected_rank\": \"" << rank_to_string(pace.projected_campaign_rank) << "\",\n";
    oss << "  \"splits\": [\n";
    for (size_t i = 0u; i < splits_.size(); ++i) {
        const auto& s = splits_[i];
        oss << "    {\"episode\": " << static_cast<uint32_t>(s.episode_index)
            << ", \"scene\": " << static_cast<uint32_t>(s.scene_index)
            << ", \"label\": \"" << escape_json_str(s.scene_label) << "\""
            << ", \"time_sec\": " << fmt_float2(s.split_time_sec)
            << ", \"damage\": " << s.damage_taken
            << ", \"v_points\": " << s.v_points_earned
            << ", \"rank\": \"" << rank_to_string(s.overall_rank) << "\"}"
            << ((i + 1u < splits_.size()) ? "," : "") << "\n";
    }
    oss << "  ]\n";
    oss << "}\n";
    return oss.str();
}

std::string VjDecompSpeedrunSplitTracker::export_csv() const {
    std::ostringstream oss;
    oss << "episode,scene,label,time_sec,damage,v_points,rank\n";
    for (const auto& s : splits_) {
        oss << static_cast<uint32_t>(s.episode_index) << ","
            << static_cast<uint32_t>(s.scene_index) << ","
            << s.scene_label << ","
            << fmt_float2(s.split_time_sec) << ","
            << s.damage_taken << ","
            << s.v_points_earned << ","
            << rank_to_string(s.overall_rank) << "\n";
    }
    return oss.str();
}

std::string_view VjDecompSpeedrunSplitTracker::rank_to_string(CkptSaveRank rank) noexcept {
    switch (rank) {
        case CkptSaveRank::None:     return "None";
        case CkptSaveRank::D:        return "D";
        case CkptSaveRank::C:        return "C";
        case CkptSaveRank::B:        return "B";
        case CkptSaveRank::A:        return "A";
        case CkptSaveRank::V:        return "V";
        case CkptSaveRank::RainbowV: return "Rainbow-V";
    }
    return "None";
}

std::string_view VjDecompSpeedrunSplitTracker::hero_to_string(CkptSaveHero hero) noexcept {
    switch (hero) {
        case CkptSaveHero::Joe:         return "Joe";
        case CkptSaveHero::Silvia:      return "Silvia";
        case CkptSaveHero::Alastor:     return "Alastor";
        case CkptSaveHero::CaptainBlue: return "Captain Blue";
    }
    return "Joe";
}

std::string_view VjDecompSpeedrunSplitTracker::difficulty_to_string(UnlockExtDifficulty diff) noexcept {
    switch (diff) {
        case UnlockExtDifficulty::Sweet:       return "Sweet";
        case UnlockExtDifficulty::Kids:        return "Kids";
        case UnlockExtDifficulty::Adult:       return "Adult";
        case UnlockExtDifficulty::VRated:      return "V-Rated";
        case UnlockExtDifficulty::UltraVRated: return "Ultra V-Rated";
    }
    return "Adult";
}

} // namespace vj::decompiled

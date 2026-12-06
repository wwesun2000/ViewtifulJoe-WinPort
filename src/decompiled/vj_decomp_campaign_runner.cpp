#include "vj_decomp_campaign_runner.hpp"

namespace vj::decompiled {

namespace {

uint32_t fnv1a_mix_u32(uint32_t hash, uint32_t val) noexcept {
    for (uint32_t i = 0u; i < 4u; ++i) {
        const uint8_t b = static_cast<uint8_t>((val >> (i * 8u)) & 0xFFu);
        hash ^= static_cast<uint32_t>(b);
        hash *= 16777619u;
    }
    return hash;
}

} // namespace

VjDecompCampaignRunner::VjDecompCampaignRunner() {
    reset_all();
}

void VjDecompCampaignRunner::reset_all() {
    active_                = false;
    difficulty_            = CampaignDifficulty::Adult;
    current_episode_       = CampaignEpisode::Episode1_Theater;
    cleared_episodes_mask_ = 0u;
    v_points_wallet_       = 0u;
    total_campaign_vpts_   = 0u;
    checkpoints_saved_     = 0u;
    campaign_cleared_      = false;
    inventory_             = CampaignShopInventory{};
    unlocks_               = CampaignUnlockMatrix{};
    for (uint8_t i = 0u; i < 7u; ++i) {
        episode_records_[i] = CampaignEpisodeRecord{};
        episode_records_[i].episode = static_cast<CampaignEpisode>(i + 1u);
    }

    coordinator_.reset();
    stage1_.reset();
    stage2_.reset();
    stage3_.reset();
    stage4_.reset();
    stage5_.reset();
    stage6_.reset();
    stage7_.reset();
}

bool VjDecompCampaignRunner::is_difficulty_unlocked(CampaignDifficulty difficulty) const noexcept {
    switch (difficulty) {
        case CampaignDifficulty::Sweet:
        case CampaignDifficulty::Kids:
        case CampaignDifficulty::Adult:
            return true;
        case CampaignDifficulty::VRated:
            return (unlocks_.difficulty_unlock_flags & kCampaignUnlockVRatedBit) != 0u;
        case CampaignDifficulty::UltraVRated:
            return (unlocks_.difficulty_unlock_flags & kCampaignUnlockUltraVRatedBit) != 0u;
        default:
            return false;
    }
}

Stage7Difficulty VjDecompCampaignRunner::to_stage7_difficulty(CampaignDifficulty diff) noexcept {
    switch (diff) {
        case CampaignDifficulty::Sweet:       return Stage7Difficulty::Sweet;
        case CampaignDifficulty::Kids:        return Stage7Difficulty::Kids;
        case CampaignDifficulty::Adult:       return Stage7Difficulty::Adult;
        case CampaignDifficulty::VRated:      return Stage7Difficulty::VRated;
        case CampaignDifficulty::UltraVRated: return Stage7Difficulty::UltraVRated;
        default:                              return Stage7Difficulty::Adult;
    }
}

void VjDecompCampaignRunner::prepare_stage_model_for_current_episode() noexcept {
    switch (current_episode_) {
        case CampaignEpisode::Episode1_Theater:
            stage1_.reset();
            (void)stage1_.start_episode();
            break;
        case CampaignEpisode::Episode2_Castle:
            stage2_.reset();
            (void)stage2_.start_episode();
            break;
        case CampaignEpisode::Episode3_Undersea:
            stage3_.reset();
            (void)stage3_.start_episode();
            break;
        case CampaignEpisode::Episode4_Escape:
            stage4_.reset();
            (void)stage4_.start_episode();
            break;
        case CampaignEpisode::Episode5_Thunder:
            stage5_.reset();
            (void)stage5_.start_episode();
            break;
        case CampaignEpisode::Episode6_Gauntlet:
            stage6_.reset();
            (void)stage6_.start_gauntlet(difficulty_ >= CampaignDifficulty::VRated);
            break;
        case CampaignEpisode::Episode7_Finale:
            stage7_.reset();
            (void)stage7_.start_finale(to_stage7_difficulty(difficulty_), unlocks_.difficulty_unlock_flags);
            break;
    }
}

bool VjDecompCampaignRunner::start_new_campaign(CampaignDifficulty difficulty, uint32_t starting_v_points) {
    if (!is_difficulty_unlocked(difficulty)) {
        return false;
    }
    active_                = true;
    difficulty_            = difficulty;
    current_episode_       = CampaignEpisode::Episode1_Theater;
    cleared_episodes_mask_ = 0u;
    v_points_wallet_       = starting_v_points;
    total_campaign_vpts_   = starting_v_points;
    campaign_cleared_      = false;
    inventory_             = CampaignShopInventory{};
    for (uint8_t i = 0u; i < 7u; ++i) {
        episode_records_[i] = CampaignEpisodeRecord{};
        episode_records_[i].episode = static_cast<CampaignEpisode>(i + 1u);
    }

    coordinator_.reset();
    (void)coordinator_.enter_difficulty_select();
    prepare_stage_model_for_current_episode();
    return true;
}

Stage1StepSnapshot VjDecompCampaignRunner::step_episode1(const Stage1FrameInput& input) noexcept {
    return stage1_.step_frame(input);
}

Stage2StepSnapshot VjDecompCampaignRunner::step_episode2(const Stage2FrameInput& input) noexcept {
    return stage2_.step_frame(input);
}

Stage3StepSnapshot VjDecompCampaignRunner::step_episode3(const Stage3FrameInput& input) noexcept {
    return stage3_.step_frame(input);
}

Stage4StepSnapshot VjDecompCampaignRunner::step_episode4(const Stage4FrameInput& input) noexcept {
    return stage4_.step_frame(input);
}

Stage5StepSnapshot VjDecompCampaignRunner::step_episode5(const Stage5FrameInput& input) noexcept {
    return stage5_.step_frame(input);
}

Stage6StepSnapshot VjDecompCampaignRunner::step_episode6(const Stage6FrameInput& input) noexcept {
    return stage6_.step_frame(input);
}

Stage7StepSnapshot VjDecompCampaignRunner::step_episode7(const Stage7FrameInput& input) noexcept {
    return stage7_.step_frame(input);
}

CampaignClearRank VjDecompCampaignRunner::evaluate_rank(const CampaignEpisodeMetrics& metrics) noexcept {
    uint32_t score = 0u;
    if (metrics.clear_time_seconds <= 240u) {
        score += 2u;
    } else if (metrics.clear_time_seconds <= 420u) {
        score += 1u;
    }
    if (metrics.damage_taken == 0u) {
        score += 2u;
    } else if (metrics.damage_taken <= 20u) {
        score += 1u;
    }
    if (metrics.v_points_earned >= 4000u) {
        score += 2u;
    } else if (metrics.v_points_earned >= 2000u) {
        score += 1u;
    }

    if (score >= 6u) return CampaignClearRank::RainbowV;
    if (score == 5u) return CampaignClearRank::V;
    if (score == 4u) return CampaignClearRank::A;
    if (score == 3u) return CampaignClearRank::B;
    if (score == 2u) return CampaignClearRank::C;
    return CampaignClearRank::D;
}

void VjDecompCampaignRunner::apply_campaign_clear_unlocks() noexcept {
    switch (difficulty_) {
        case CampaignDifficulty::Sweet:
            unlocks_.sweet_cleared = true;
            break;
        case CampaignDifficulty::Kids:
            unlocks_.kids_cleared = true;
            break;
        case CampaignDifficulty::Adult:
            unlocks_.adult_cleared = true;
            unlocks_.difficulty_unlock_flags |= kCampaignUnlockVRatedBit;
            unlocks_.v_rated_unlocked = true;
            unlocks_.silvia_unlocked  = true;
            break;
        case CampaignDifficulty::VRated:
            unlocks_.v_rated_cleared = true;
            unlocks_.difficulty_unlock_flags |= (kCampaignUnlockVRatedBit | kCampaignUnlockUltraVRatedBit);
            unlocks_.v_rated_unlocked       = true;
            unlocks_.ultra_v_rated_unlocked = true;
            unlocks_.silvia_unlocked        = true;
            unlocks_.alastor_unlocked       = true;
            break;
        case CampaignDifficulty::UltraVRated:
            unlocks_.ultra_v_rated_cleared = true;
            unlocks_.difficulty_unlock_flags |= (kCampaignUnlockVRatedBit | kCampaignUnlockUltraVRatedBit);
            unlocks_.v_rated_unlocked       = true;
            unlocks_.ultra_v_rated_unlocked = true;
            unlocks_.silvia_unlocked        = true;
            unlocks_.alastor_unlocked       = true;
            unlocks_.super_joe_unlocked     = true;
            break;
    }
}

bool VjDecompCampaignRunner::complete_current_episode(const CampaignEpisodeMetrics& metrics) noexcept {
    if (!active_ || campaign_cleared_) {
        return false;
    }
    const uint8_t ep_num = static_cast<uint8_t>(current_episode_);
    if (ep_num < 1u || ep_num > 7u) {
        return false;
    }
    const size_t idx = static_cast<size_t>(ep_num - 1u);
    CampaignEpisodeRecord& rec = episode_records_[idx];
    rec.episode            = current_episode_;
    rec.cleared            = true;
    rec.clear_time_seconds = metrics.clear_time_seconds;
    rec.v_points_earned    = metrics.v_points_earned;
    rec.damage_taken       = metrics.damage_taken;
    rec.rank               = evaluate_rank(metrics);

    cleared_episodes_mask_ = static_cast<uint8_t>(cleared_episodes_mask_ | static_cast<uint8_t>(1u << idx));
    v_points_wallet_     += metrics.v_points_earned;
    total_campaign_vpts_ += metrics.v_points_earned;

    if (current_episode_ == CampaignEpisode::Episode7_Finale) {
        campaign_cleared_ = true;
        apply_campaign_clear_unlocks();
        return true;
    }

    current_episode_ = static_cast<CampaignEpisode>(ep_num + 1u);
    prepare_stage_model_for_current_episode();
    return true;
}

uint32_t VjDecompCampaignRunner::upgrade_cost(CampaignShopUpgrade upgrade) const noexcept {
    switch (upgrade) {
        case CampaignShopUpgrade::LifeHeart:
            return 1000u + static_cast<uint32_t>(inventory_.life_hearts - 5u) * 500u;
        case CampaignShopUpgrade::VfxGauge:
            return 1500u + static_cast<uint32_t>(inventory_.vfx_gauge_level - 1u) * 1000u;
        case CampaignShopUpgrade::Sliding:          return 1200u;
        case CampaignShopUpgrade::AirJoe:           return 2000u;
        case CampaignShopUpgrade::RedHotOneHundred: return 2500u;
        case CampaignShopUpgrade::Ukemi:            return 1500u;
        case CampaignShopUpgrade::Voomerang:        return 2200u;
        case CampaignShopUpgrade::ShockingPink:     return 2800u;
        case CampaignShopUpgrade::ViewtifulForever: return 5000u;
        default:                                    return 0u;
    }
}

bool VjDecompCampaignRunner::purchase_upgrade(CampaignShopUpgrade upgrade) noexcept {
    if (!active_) {
        return false;
    }
    const uint32_t cost = upgrade_cost(upgrade);
    if (v_points_wallet_ < cost) {
        return false;
    }

    switch (upgrade) {
        case CampaignShopUpgrade::LifeHeart:
            if (inventory_.life_hearts >= kMaxLifeHearts) return false;
            ++inventory_.life_hearts;
            break;
        case CampaignShopUpgrade::VfxGauge:
            if (inventory_.vfx_gauge_level >= kMaxVfxGaugeLevel) return false;
            ++inventory_.vfx_gauge_level;
            break;
        case CampaignShopUpgrade::Sliding:
            if (inventory_.sliding_rank >= 1u) return false;
            inventory_.sliding_rank = 1u;
            break;
        case CampaignShopUpgrade::AirJoe:
            if (inventory_.air_joe_rank >= 1u) return false;
            inventory_.air_joe_rank = 1u;
            break;
        case CampaignShopUpgrade::RedHotOneHundred:
            if (inventory_.red_hot_rank >= 1u) return false;
            inventory_.red_hot_rank = 1u;
            break;
        case CampaignShopUpgrade::Ukemi:
            if (inventory_.ukemi_rank >= 1u) return false;
            inventory_.ukemi_rank = 1u;
            break;
        case CampaignShopUpgrade::Voomerang:
            if (inventory_.voomerang_rank >= 3u) return false;
            ++inventory_.voomerang_rank;
            break;
        case CampaignShopUpgrade::ShockingPink:
            if (inventory_.shocking_pink_rank >= 3u) return false;
            ++inventory_.shocking_pink_rank;
            break;
        case CampaignShopUpgrade::ViewtifulForever:
            if (inventory_.viewtiful_forever_rank >= 1u) return false;
            inventory_.viewtiful_forever_rank = 1u;
            break;
        default:
            return false;
    }

    v_points_wallet_ -= cost;
    return true;
}

uint32_t VjDecompCampaignRunner::compute_checkpoint_checksum(const CampaignCheckpoint& cp) noexcept {
    uint32_t h = 2166136261u;
    h = fnv1a_mix_u32(h, cp.checkpoint_version);
    h = fnv1a_mix_u32(h, static_cast<uint32_t>(cp.difficulty));
    h = fnv1a_mix_u32(h, static_cast<uint32_t>(cp.current_episode));
    h = fnv1a_mix_u32(h, static_cast<uint32_t>(cp.cleared_episodes_mask));
    h = fnv1a_mix_u32(h, cp.v_points_wallet);
    h = fnv1a_mix_u32(h, cp.total_campaign_vpts);
    h = fnv1a_mix_u32(h, cp.campaign_cleared ? 1u : 0u);
    h = fnv1a_mix_u32(h, cp.unlocks.difficulty_unlock_flags);
    h = fnv1a_mix_u32(h, static_cast<uint32_t>(cp.inventory.life_hearts));
    h = fnv1a_mix_u32(h, static_cast<uint32_t>(cp.inventory.vfx_gauge_level));
    for (const auto& rec : cp.episode_records) {
        h = fnv1a_mix_u32(h, rec.cleared ? 1u : 0u);
        h = fnv1a_mix_u32(h, rec.v_points_earned);
    }
    return h;
}

CampaignCheckpoint VjDecompCampaignRunner::create_checkpoint() noexcept {
    CampaignCheckpoint cp{};
    cp.difficulty            = difficulty_;
    cp.current_episode       = current_episode_;
    cp.cleared_episodes_mask = cleared_episodes_mask_;
    cp.v_points_wallet       = v_points_wallet_;
    cp.total_campaign_vpts   = total_campaign_vpts_;
    cp.campaign_cleared      = campaign_cleared_;
    cp.inventory             = inventory_;
    cp.unlocks               = unlocks_;
    cp.episode_records       = episode_records_;
    cp.checksum              = compute_checkpoint_checksum(cp);
    ++checkpoints_saved_;
    return cp;
}

bool VjDecompCampaignRunner::restore_checkpoint(const CampaignCheckpoint& checkpoint) noexcept {
    if (checkpoint.checkpoint_version != 1u) {
        return false;
    }
    if (checkpoint.checksum != compute_checkpoint_checksum(checkpoint)) {
        return false;
    }
    active_                = true;
    difficulty_            = checkpoint.difficulty;
    current_episode_       = checkpoint.current_episode;
    cleared_episodes_mask_ = checkpoint.cleared_episodes_mask;
    v_points_wallet_       = checkpoint.v_points_wallet;
    total_campaign_vpts_   = checkpoint.total_campaign_vpts;
    campaign_cleared_      = checkpoint.campaign_cleared;
    inventory_             = checkpoint.inventory;
    unlocks_               = checkpoint.unlocks;
    episode_records_       = checkpoint.episode_records;
    prepare_stage_model_for_current_episode();
    return true;
}

CampaignSnapshot VjDecompCampaignRunner::snapshot() const noexcept {
    CampaignSnapshot snap{};
    snap.active                = active_;
    snap.difficulty            = difficulty_;
    snap.current_episode       = current_episode_;
    snap.cleared_episodes_mask = cleared_episodes_mask_;
    snap.v_points_wallet       = v_points_wallet_;
    snap.total_campaign_vpts   = total_campaign_vpts_;
    snap.checkpoints_saved     = checkpoints_saved_;
    snap.campaign_cleared      = campaign_cleared_;
    snap.inventory             = inventory_;
    snap.unlocks               = unlocks_;
    snap.episode_records       = episode_records_;
    return snap;
}

std::string_view VjDecompCampaignRunner::difficulty_to_string(CampaignDifficulty diff) noexcept {
    switch (diff) {
        case CampaignDifficulty::Sweet:       return "Sweet";
        case CampaignDifficulty::Kids:        return "Kids";
        case CampaignDifficulty::Adult:       return "Adult";
        case CampaignDifficulty::VRated:      return "V-Rated";
        case CampaignDifficulty::UltraVRated: return "Ultra V-Rated";
        default:                              return "Unknown";
    }
}

std::string_view VjDecompCampaignRunner::episode_to_string(CampaignEpisode ep) noexcept {
    switch (ep) {
        case CampaignEpisode::Episode1_Theater:  return "Episode 1: Joe the Hero";
        case CampaignEpisode::Episode2_Castle:   return "Episode 2: Some Like It Red Hot";
        case CampaignEpisode::Episode3_Undersea: return "Episode 3: 2,000,000 Leagues Under the Sea";
        case CampaignEpisode::Episode4_Escape:   return "Episode 4: Viewtiful Escape";
        case CampaignEpisode::Episode5_Thunder:  return "Episode 5: Midnight Thunder Boy";
        case CampaignEpisode::Episode6_Gauntlet: return "Episode 6: The Magnificent Five";
        case CampaignEpisode::Episode7_Finale:   return "Episode 7: The Great Blue";
        default:                                 return "Unknown Episode";
    }
}

} // namespace vj::decompiled

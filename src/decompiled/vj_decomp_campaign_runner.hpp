#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Full Campaign Runner (Episodes 1..7 + Unlock Matrix
// + Continuity & Checkpoint Engine)
// Unites Episodes 1..7 clean-room stage models, VjDecompGameplayCoordinator,
// V-Watch shop progression, and save checkpoints into a stateful simulator.
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct Campaign* identifiers to coexist cleanly with all stage headers.
// ============================================================================

#include "vj_decomp_gameplay_coordinator.hpp"
#include "vj_decomp_stage1_theater.hpp"
#include "vj_decomp_stage2_castle.hpp"
#include "vj_decomp_stage3_undersea.hpp"
#include "vj_decomp_stage4_escape.hpp"
#include "vj_decomp_stage5_thunder.hpp"
#include "vj_decomp_stage6_gauntlet.hpp"
#include "vj_decomp_stage7_finale.hpp"

#include <array>
#include <cstdint>
#include <string_view>

namespace vj::decompiled {

inline constexpr uint32_t kCampaignUnlockVRatedBit      = kStage7UnlockVRatedBit;      // 0x01 (g_sys+0xD4)
inline constexpr uint32_t kCampaignUnlockUltraVRatedBit = kStage7UnlockUltraVRatedBit; // 0x02 (g_sys+0xD4)
inline constexpr uint8_t  kCampaignAllEpisodesMask      = 0x7Fu;                       // Bits 0..6

enum class CampaignDifficulty : uint8_t {
    Sweet       = 0u,
    Kids        = 1u,
    Adult       = 2u,
    VRated      = 3u,
    UltraVRated = 4u
};

enum class CampaignEpisode : uint8_t {
    Episode1_Theater   = 1u,
    Episode2_Castle    = 2u,
    Episode3_Undersea  = 3u,
    Episode4_Escape    = 4u,
    Episode5_Thunder   = 5u,
    Episode6_Gauntlet  = 6u,
    Episode7_Finale    = 7u
};

enum class CampaignShopUpgrade : uint8_t {
    LifeHeart        = 0u,
    VfxGauge         = 1u,
    Sliding          = 2u,
    AirJoe           = 3u,
    RedHotOneHundred = 4u,
    Ukemi            = 5u,
    Voomerang        = 6u,
    ShockingPink     = 7u,
    ViewtifulForever = 8u
};

enum class CampaignClearRank : uint8_t {
    D        = 0u,
    C        = 1u,
    B        = 2u,
    A        = 3u,
    V        = 4u,
    RainbowV = 5u
};

struct CampaignEpisodeMetrics {
    uint32_t clear_time_seconds = 180u;
    uint32_t v_points_earned    = 4000u;
    uint32_t damage_taken       = 0u;
};

struct CampaignEpisodeRecord {
    CampaignEpisode   episode            = CampaignEpisode::Episode1_Theater;
    bool              cleared            = false;
    uint32_t          clear_time_seconds = 0u;
    uint32_t          v_points_earned    = 0u;
    uint32_t          damage_taken       = 0u;
    CampaignClearRank rank               = CampaignClearRank::D;
};

struct CampaignUnlockMatrix {
    uint32_t difficulty_unlock_flags = 0u; // Mirrors g_sys+0xD4 (0x01=V-Rated, 0x02=Ultra V-Rated)
    bool     sweet_cleared           = false;
    bool     kids_cleared            = false;
    bool     adult_cleared           = false;
    bool     v_rated_cleared         = false;
    bool     ultra_v_rated_cleared   = false;
    bool     v_rated_unlocked        = false;
    bool     ultra_v_rated_unlocked  = false;
    bool     silvia_unlocked         = false;
    bool     alastor_unlocked        = false;
    bool     super_joe_unlocked      = false;
};

struct CampaignShopInventory {
    uint8_t life_hearts            = 5u;
    uint8_t vfx_gauge_level        = 1u;
    uint8_t sliding_rank           = 0u;
    uint8_t air_joe_rank           = 0u;
    uint8_t red_hot_rank           = 0u;
    uint8_t ukemi_rank             = 0u;
    uint8_t voomerang_rank         = 0u;
    uint8_t shocking_pink_rank     = 0u;
    uint8_t viewtiful_forever_rank = 0u;
};

struct CampaignCheckpoint {
    uint32_t                             checkpoint_version    = 1u;
    CampaignDifficulty                   difficulty            = CampaignDifficulty::Adult;
    CampaignEpisode                      current_episode       = CampaignEpisode::Episode1_Theater;
    uint8_t                              cleared_episodes_mask = 0u;
    uint32_t                             v_points_wallet       = 0u;
    uint32_t                             total_campaign_vpts   = 0u;
    bool                                 campaign_cleared      = false;
    CampaignShopInventory                inventory{};
    CampaignUnlockMatrix                 unlocks{};
    std::array<CampaignEpisodeRecord, 7> episode_records{};
    uint32_t                             checksum              = 0u;
};

struct CampaignSnapshot {
    bool                                 active                = false;
    CampaignDifficulty                   difficulty            = CampaignDifficulty::Adult;
    CampaignEpisode                      current_episode       = CampaignEpisode::Episode1_Theater;
    uint8_t                              cleared_episodes_mask = 0u;
    uint32_t                             v_points_wallet       = 0u;
    uint32_t                             total_campaign_vpts   = 0u;
    uint32_t                             checkpoints_saved     = 0u;
    bool                                 campaign_cleared      = false;
    CampaignShopInventory                inventory{};
    CampaignUnlockMatrix                 unlocks{};
    std::array<CampaignEpisodeRecord, 7> episode_records{};
};

class VjDecompCampaignRunner {
public:
    static constexpr uint8_t kMaxLifeHearts    = 15u;
    static constexpr uint8_t kMaxVfxGaugeLevel = 6u;

    VjDecompCampaignRunner();

    void reset_all();
    bool start_new_campaign(CampaignDifficulty difficulty, uint32_t starting_v_points = 0u);

    [[nodiscard]] bool is_difficulty_unlocked(CampaignDifficulty difficulty) const noexcept;

    // Steps the active clean-room stage model by one 60Hz frame.
    [[nodiscard]] Stage1StepSnapshot step_episode1(const Stage1FrameInput& input) noexcept;
    [[nodiscard]] Stage2StepSnapshot step_episode2(const Stage2FrameInput& input) noexcept;
    [[nodiscard]] Stage3StepSnapshot step_episode3(const Stage3FrameInput& input) noexcept;
    [[nodiscard]] Stage4StepSnapshot step_episode4(const Stage4FrameInput& input) noexcept;
    [[nodiscard]] Stage5StepSnapshot step_episode5(const Stage5FrameInput& input) noexcept;
    [[nodiscard]] Stage6StepSnapshot step_episode6(const Stage6FrameInput& input) noexcept;
    [[nodiscard]] Stage7StepSnapshot step_episode7(const Stage7FrameInput& input) noexcept;

    // Completes the current episode with graded metrics, awards V-Points, and
    // advances to the next episode (or finalizes campaign & unlock matrix on Ep 7).
    [[nodiscard]] bool complete_current_episode(const CampaignEpisodeMetrics& metrics) noexcept;

    // V-Watch Shop upgrade purchase with V-Point balance enforcement.
    [[nodiscard]] uint32_t upgrade_cost(CampaignShopUpgrade upgrade) const noexcept;
    [[nodiscard]] bool purchase_upgrade(CampaignShopUpgrade upgrade) noexcept;

    // Save / restore continuity checkpoints with deterministic integrity checksum.
    [[nodiscard]] CampaignCheckpoint create_checkpoint() noexcept;
    [[nodiscard]] bool restore_checkpoint(const CampaignCheckpoint& checkpoint) noexcept;
    [[nodiscard]] static uint32_t compute_checkpoint_checksum(const CampaignCheckpoint& cp) noexcept;

    [[nodiscard]] CampaignSnapshot snapshot() const noexcept;
    [[nodiscard]] const CampaignUnlockMatrix& unlock_matrix() const noexcept { return unlocks_; }
    [[nodiscard]] uint32_t g_sys_difficulty_unlock_flags() const noexcept {
        return unlocks_.difficulty_unlock_flags;
    }

    [[nodiscard]] VjDecompGameplayCoordinator& coordinator() noexcept { return coordinator_; }
    [[nodiscard]] const VjDecompGameplayCoordinator& coordinator() const noexcept { return coordinator_; }

    [[nodiscard]] VjDecompStage1Theater& stage1() noexcept { return stage1_; }
    [[nodiscard]] VjDecompStage2Castle& stage2() noexcept { return stage2_; }
    [[nodiscard]] VjDecompStage3Undersea& stage3() noexcept { return stage3_; }
    [[nodiscard]] VjDecompStage4Escape& stage4() noexcept { return stage4_; }
    [[nodiscard]] VjDecompStage5Thunder& stage5() noexcept { return stage5_; }
    [[nodiscard]] VjDecompStage6Gauntlet& stage6() noexcept { return stage6_; }
    [[nodiscard]] VjDecompStage7Finale& stage7() noexcept { return stage7_; }

    [[nodiscard]] static std::string_view difficulty_to_string(CampaignDifficulty diff) noexcept;
    [[nodiscard]] static std::string_view episode_to_string(CampaignEpisode ep) noexcept;
    [[nodiscard]] static CampaignClearRank evaluate_rank(const CampaignEpisodeMetrics& metrics) noexcept;

private:
    void prepare_stage_model_for_current_episode() noexcept;
    void apply_campaign_clear_unlocks() noexcept;
    static Stage7Difficulty to_stage7_difficulty(CampaignDifficulty diff) noexcept;

    bool                                 active_                = false;
    CampaignDifficulty                   difficulty_            = CampaignDifficulty::Adult;
    CampaignEpisode                      current_episode_       = CampaignEpisode::Episode1_Theater;
    uint8_t                              cleared_episodes_mask_ = 0u;
    uint32_t                             v_points_wallet_       = 0u;
    uint32_t                             total_campaign_vpts_   = 0u;
    uint32_t                             checkpoints_saved_     = 0u;
    bool                                 campaign_cleared_      = false;
    CampaignShopInventory                inventory_{};
    CampaignUnlockMatrix                 unlocks_{};
    std::array<CampaignEpisodeRecord, 7> episode_records_{};

    VjDecompGameplayCoordinator coordinator_{};
    VjDecompStage1Theater       stage1_{};
    VjDecompStage2Castle        stage2_{};
    VjDecompStage3Undersea      stage3_{};
    VjDecompStage4Escape        stage4_{};
    VjDecompStage5Thunder       stage5_{};
    VjDecompStage6Gauntlet      stage6_{};
    VjDecompStage7Finale        stage7_{};
};

} // namespace vj::decompiled

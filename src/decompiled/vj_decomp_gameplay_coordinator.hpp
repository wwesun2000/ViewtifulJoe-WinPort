#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Decompiled Gameplay Coordinator
// Orchestrates TitleFsmDecoder, StageFsm, VfxCombatSim, VWatchShop, and
// DecompDispatchRegistry against GSysView / GTitleCtxView MEM1 views.
// Enforces Zero Non-Entry Hook validation and clean-room progression sync.
// Standalone C++20, zero Win32 header dependency.
// ============================================================================

#include <cstdint>
#include <optional>
#include <string_view>

#include "vj_decomp_abi_types.hpp"
#include "vj_decomp_dispatch_registry.hpp"
#include "vj_decomp_shop_progression.hpp"
#include "vj_decomp_stage_fsm.hpp"
#include "vj_decomp_title_fsm.hpp"
#include "vj_decomp_vfx_combat_sim.hpp"

namespace vj::decompiled {

enum class GameplaySessionPhase : uint8_t {
    Boot           = 0u,
    Title          = 1u,
    DifficultyPick = 2u,
    InStage        = 3u,
    Shop           = 4u,
    CampaignClear  = 5u
};

struct GameplayCoordinatorConfig {
    VfxCombatConfig       combat_cfg{};
    DifficultyUnlockState initial_unlocks{};
    uint32_t              initial_v_points        = 0u;
    bool                  include_sweet_mode      = true;
    uint32_t              dispatch_text_start_va  = 0u;
    uint32_t              dispatch_text_end_va    = 0u;
};

struct Mem1SyncReport {
    bool     synced_gsys            = false;
    bool     synced_title_ctx       = false;
    uint32_t mirrored_frame_counter = 0u;
    uint32_t mirrored_vfx_bitmask   = 0u;
    uint32_t mirrored_unlock_flags  = 0u;
    int8_t   mirrored_title_major   = 0;
};

struct GameplayCoordinatorSnapshot {
    GameplaySessionPhase session_phase         = GameplaySessionPhase::Boot;
    StageDifficulty      selected_difficulty   = StageDifficulty::Kids;
    StagePhase           stage_phase           = StagePhase::Idle;
    EpisodeId            current_episode       = EpisodeId::Episode1_TheaterAndCity;
    uint32_t             difficulty_unlocks    = 0u;
    uint8_t              cleared_episodes_mask = 0u;
    uint32_t             shop_v_points         = 0u;
    uint8_t              life_hearts           = kBaseLifeHearts;
    uint8_t              vfx_gauge_level       = kBaseVfxGaugeLevel;
    VfxMode              active_vfx_mode       = VfxMode::Normal;
    uint32_t             active_vfx_bitmask    = kVfxMaskNone;
    uint64_t             total_combat_frames   = 0ull;
    DispatchAuditReport  dispatch_audit{};
};

class VjDecompGameplayCoordinator {
public:
    explicit VjDecompGameplayCoordinator(
        const GameplayCoordinatorConfig& cfg = GameplayCoordinatorConfig{}
    );
    ~VjDecompGameplayCoordinator() = default;

    VjDecompGameplayCoordinator(const VjDecompGameplayCoordinator&) = delete;
    VjDecompGameplayCoordinator& operator=(const VjDecompGameplayCoordinator&) = delete;

    void reset();

    // Progression lifecycle: Boot -> Title -> Difficulty -> Stage Episodes 1..7 -> Shop
    DecodedTitleFsmState step_title_state(const RawTitleCtxHeader& raw_title);
    [[nodiscard]] bool enter_difficulty_select();
    [[nodiscard]] bool select_difficulty_and_start(
        StageDifficulty difficulty,
        EpisodeId start_episode = EpisodeId::Episode1_TheaterAndCity
    );

    // Combat simulation & episode clear grading
    [[nodiscard]] CombatFrameResult step_combat_frame(const CombatFrameInput& input) noexcept;
    [[nodiscard]] std::optional<StageClearEvaluation> complete_current_episode(
        const StageClearMetrics& metrics
    ) noexcept;
    [[nodiscard]] bool open_shop() noexcept;
    [[nodiscard]] PurchaseResult purchase_shop_item(
        ShopItemId id,
        bool simulate_commit_failure = false
    ) noexcept;
    [[nodiscard]] bool advance_next_episode() noexcept;

    // Zero Non-Entry Hook dispatch registry wrappers
    void configure_dispatch_bounds(uint32_t text_start_va, uint32_t text_end_va) noexcept;
    [[nodiscard]] bool register_known_entry_point(uint32_t ppc_va, std::string_view symbol_name);
    [[nodiscard]] DispatchRegisterStatus register_lifted_handler(
        uint32_t ppc_va,
        std::string_view handler_label,
        LiftedDispatchFn handler,
        bool allow_override = false
    );
    [[nodiscard]] bool invoke_lifted_handler(
        uint32_t ppc_va,
        void* user_ctx,
        uint32_t arg0,
        uint32_t arg1,
        int32_t& out_return_code
    ) noexcept;

    // Mirrors coordinator state into verified GSysView / GTitleCtxView MEM1 views.
    Mem1SyncReport sync_to_mem1(GSysView* gsys, GTitleCtxView* title_ctx);

    [[nodiscard]] GameplayCoordinatorSnapshot snapshot() const noexcept;

    [[nodiscard]] TitleFsmDecoder& title_fsm() noexcept { return title_fsm_; }
    [[nodiscard]] const TitleFsmDecoder& title_fsm() const noexcept { return title_fsm_; }

    [[nodiscard]] StageFsm& stage_fsm() noexcept { return stage_fsm_; }
    [[nodiscard]] const StageFsm& stage_fsm() const noexcept { return stage_fsm_; }

    [[nodiscard]] VfxCombatSim& combat_sim() noexcept { return combat_sim_; }
    [[nodiscard]] const VfxCombatSim& combat_sim() const noexcept { return combat_sim_; }

    [[nodiscard]] VWatchShop& shop() noexcept { return shop_; }
    [[nodiscard]] const VWatchShop& shop() const noexcept { return shop_; }

    [[nodiscard]] DecompDispatchRegistry& dispatch_registry() noexcept { return dispatch_registry_; }
    [[nodiscard]] const DecompDispatchRegistry& dispatch_registry() const noexcept {
        return dispatch_registry_;
    }

private:
    GameplayCoordinatorConfig cfg_{};
    GameplaySessionPhase      session_phase_       = GameplaySessionPhase::Boot;
    TitleFsmDecoder           title_fsm_{};
    StageFsm                  stage_fsm_{};
    VfxCombatSim              combat_sim_{};
    VWatchShop                shop_{};
    DecompDispatchRegistry    dispatch_registry_{};

    uint32_t last_vfx_bitmask_   = kVfxMaskNone;
    int8_t   last_title_major_   = 0;
    int8_t   last_title_sub_     = 0;
    uint32_t mirrored_frame_cnt_ = 0u;
};

} // namespace vj::decompiled

#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Complete Boss Frame-Data, Armor Break & Difficulty
// Scaling Database (All 8 Campaign Bosses across Sweet..Ultra V-Rated)
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct BossFrame* / BossRoster* identifiers to coexist cleanly with
// vj_decomp_boss_ai_act1.hpp, vj_decomp_boss_ai_act2.hpp, and
// vj_decomp_stage_fsm.hpp.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

#include "vj_decomp_boss_ai_act1.hpp"
#include "vj_decomp_boss_ai_act2.hpp"
#include "vj_decomp_stage_fsm.hpp"

namespace vj::decompiled {

inline constexpr size_t kBossRosterCount = 8u;
inline constexpr size_t kBossMaxSignatureMoves = 3u;

enum class BossRosterId : uint8_t {
    Chopper      = 0u, // Episode 1: Six Machine / Blade Rotor Chopper
    CharlesIII   = 1u, // Episode 2: Bat form dive & stalactite drop
    HulkDavidson = 2u, // Episode 3: Axe sweep & Slow rocket deflect
    GranBruce    = 3u, // Episode 3/4: Underwater dash & sea-mine shockwave
    AnotherJoe   = 4u, // Episode 4: Shadow clone decoys & Six Cannon
    FireLeo      = 5u, // Episode 5: 5-ring flame armor & magma burst
    DarkAlastor  = 6u, // Episode 6/7: Blade Midnight & vortex dash
    KingBlue     = 7u  // Episode 7: Lightning barrier & cockpit shield
};

enum class BossElementWeakness : uint8_t {
    None             = 0u,
    SlowImpact       = 1u,
    MachIgnition     = 2u,
    ZoomCounter      = 3u,
    ShockingPink     = 4u,
    LightningReflect = 5u
};

enum class BossArmorType : uint8_t {
    None             = 0u,
    MetallicShell    = 1u,
    FlameRings       = 2u,
    ShadowClones     = 3u,
    LightningCockpit = 4u
};

struct BossMoveFrameWindow {
    std::string_view move_name{};
    uint16_t         startup_frames      = 16u;
    uint16_t         active_frames       = 8u;
    uint16_t         recovery_frames     = 24u;
    uint16_t         stun_window_frames  = 90u;
    int32_t          base_damage         = 10;
    bool             has_skull_telegraph = true;
    bool             guard_breakable     = true;
};

struct BossDifficultyScalar {
    StageDifficulty difficulty            = StageDifficulty::Adult;
    float           hp_scalar             = 1.0f;
    float           damage_scalar         = 1.0f;
    float           speed_scalar          = 1.0f;
    float           stun_duration_scalar  = 1.0f;
    bool            show_skull_telegraph  = true;
    bool            allow_auto_slow_dodge = false;
};

struct BossFrameProfile {
    BossRosterId                                       id                   = BossRosterId::Chopper;
    EpisodeId                                          episode              = EpisodeId::Episode1_TheaterAndCity;
    std::string_view                                   slug{};
    std::string_view                                   display_name{};
    int32_t                                            base_hp              = 240;
    uint8_t                                            hp_bars              = 2u;
    BossArmorType                                      armor_type           = BossArmorType::None;
    uint8_t                                            armor_layers         = 0u;
    BossElementWeakness                                primary_weakness     = BossElementWeakness::SlowImpact;
    float                                              weakness_damage_mult = 1.5f;
    uint8_t                                            move_count           = 0u;
    std::array<BossMoveFrameWindow, kBossMaxSignatureMoves> moves{};
};

struct BossScaledEncounter {
    BossRosterId                     id                      = BossRosterId::Chopper;
    StageDifficulty                  difficulty              = StageDifficulty::Adult;
    std::string_view                 display_name{};
    int32_t                          scaled_hp               = 240;
    uint8_t                          hp_bars                 = 2u;
    BossArmorType                    armor_type              = BossArmorType::None;
    uint8_t                          armor_layers            = 0u;
    BossElementWeakness              primary_weakness        = BossElementWeakness::SlowImpact;
    float                            weakness_damage_mult    = 1.5f;
    bool                             skull_telegraph_enabled = true;
    std::vector<BossMoveFrameWindow> scaled_moves{};
};

class VjDecompBossFrameDataTable {
public:
    VjDecompBossFrameDataTable() noexcept = default;

    [[nodiscard]] static const std::array<BossFrameProfile, kBossRosterCount>& all_profiles() noexcept;
    [[nodiscard]] static const BossFrameProfile* find_profile(BossRosterId id) noexcept;
    [[nodiscard]] static const BossFrameProfile* find_profile_by_slug(std::string_view slug) noexcept;

    [[nodiscard]] static BossDifficultyScalar difficulty_scalar(StageDifficulty difficulty) noexcept;

    // Scales HP, damage, startup/recovery/stun windows, and applies Ultra V-Rated no-telegraph override.
    [[nodiscard]] static BossScaledEncounter build_scaled_encounter(
        BossRosterId id,
        StageDifficulty difficulty
    );

    // Evaluates deterministic armor mitigation & elemental weakness multiplier for a single hit.
    [[nodiscard]] static int32_t compute_hit_damage(
        BossRosterId id,
        StageDifficulty difficulty,
        int32_t player_base_damage,
        BossElementWeakness applied_element,
        bool armor_broken
    ) noexcept;

    [[nodiscard]] static std::string_view weakness_to_string(BossElementWeakness w) noexcept;
    [[nodiscard]] static std::string_view armor_to_string(BossArmorType a) noexcept;
};

} // namespace vj::decompiled

#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Cross-Region Unlockables Matrix,
// Sweet Mode, g_sys+0xD4 Bitfield & View Movie / BGM / Art Gallery Tracker
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct UnlockExt* identifiers to coexist cleanly with
// vj_decomp_title_fsm.hpp, vj_decomp_stage_fsm.hpp, and vj_region_compat.hpp.
// ============================================================================

#include <cstdint>
#include <string_view>
#include <vector>

namespace vj::decompiled {

inline constexpr uint32_t kUnlockExtBitVRated      = 0x01u; // g_sys+0xD4 bit 0
inline constexpr uint32_t kUnlockExtBitUltraVRated = 0x02u; // g_sys+0xD4 bit 1
inline constexpr uint32_t kUnlockExtBitSilvia      = 0x04u;
inline constexpr uint32_t kUnlockExtBitAlastor     = 0x08u;
inline constexpr uint32_t kUnlockExtBitCaptainBlue = 0x10u;
inline constexpr uint32_t kUnlockExtBitInfiniteVfx = 0x20u; // Super Viewtiful Joe (all Rainbow V)

enum class UnlockExtRegion : uint8_t {
    Gvfj08RevivalJp = 0u, // GVFJ08: Sweet Mode available at boot!
    Gvfe08NtscUs    = 1u, // GVFE08: Kids + Adult at boot (no Sweet Mode)
    Gvfp08PalEu     = 2u  // GVFP08: Kids + Adult at boot (no Sweet Mode)
};

enum class UnlockExtDifficulty : uint8_t {
    Sweet       = 0u,
    Kids        = 1u,
    Adult       = 2u,
    VRated      = 3u,
    UltraVRated = 4u
};

enum class UnlockExtHero : uint8_t {
    Joe         = 0u,
    Silvia      = 1u,
    Alastor     = 2u,
    CaptainBlue = 3u
};

struct UnlockExtExtrasMask {
    uint32_t movie_mask       = 0u; // Bitmask of unlocked View Movie reels (bits 0..15)
    uint32_t bgm_mask         = 0u; // Bitmask of unlocked BGM jukebox tracks (bits 0..31)
    uint32_t gallery_art_mask = 0u; // Bitmask of unlocked Art Gallery plates (bits 0..23)
    bool     view_movie_open  = false;
    bool     sound_test_open  = false;
    bool     art_gallery_open = false;
};

struct UnlockExtSnapshot {
    UnlockExtRegion     region                 = UnlockExtRegion::Gvfj08RevivalJp;
    uint32_t            g_sys_d4_flags         = 0u;
    bool                sweet_mode_available   = true;
    bool                v_rated_unlocked       = false;
    bool                ultra_v_rated_unlocked = false;
    bool                silvia_unlocked        = false;
    bool                alastor_unlocked       = false;
    bool                captain_blue_unlocked  = false;
    bool                infinite_vfx_unlocked  = false;
    UnlockExtExtrasMask extras{};
};

class VjDecompUnlocksAndExtras {
public:
    VjDecompUnlocksAndExtras() noexcept = default;

    void reset(UnlockExtRegion region = UnlockExtRegion::Gvfj08RevivalJp) noexcept;
    [[nodiscard]] static UnlockExtRegion parse_game_id(std::string_view game_id) noexcept;

    // Campaign clear cascade: unlocks difficulties, playable heroes, and View Movie / Gallery extras.
    void record_campaign_clear(UnlockExtDifficulty cleared_diff, bool all_rainbow_v = false) noexcept;

    // Individual movie/BGM/art unlocks during stage progression.
    void unlock_movie(uint8_t movie_index) noexcept;
    void unlock_bgm(uint8_t bgm_index) noexcept;
    void unlock_gallery_art(uint8_t art_index) noexcept;

    // Serialize/deserialize g_sys+0xD4 unlock flags cleanly.
    [[nodiscard]] uint32_t serialize_gsys_d4_flags() const noexcept { return g_sys_d4_flags_; }
    void deserialize_gsys_d4_flags(uint32_t raw_flags) noexcept;

    [[nodiscard]] bool is_difficulty_available(UnlockExtDifficulty diff) const noexcept;
    [[nodiscard]] bool is_hero_available(UnlockExtHero hero) const noexcept;
    [[nodiscard]] std::vector<UnlockExtDifficulty> available_difficulties() const;
    [[nodiscard]] UnlockExtSnapshot snapshot() const noexcept;

private:
    UnlockExtRegion     region_         = UnlockExtRegion::Gvfj08RevivalJp;
    uint32_t            g_sys_d4_flags_ = 0u;
    UnlockExtExtrasMask extras_{};
};

} // namespace vj::decompiled

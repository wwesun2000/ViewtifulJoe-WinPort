#include "vj_decomp_unlocks_and_extras.hpp"

namespace vj::decompiled {

void VjDecompUnlocksAndExtras::reset(UnlockExtRegion region) noexcept {
    region_         = region;
    g_sys_d4_flags_ = 0u;
    extras_         = UnlockExtExtrasMask{};
}

UnlockExtRegion VjDecompUnlocksAndExtras::parse_game_id(std::string_view game_id) noexcept {
    if (game_id.size() >= 4u) {
        if (game_id[3] == 'E' || game_id[3] == 'e') {
            return UnlockExtRegion::Gvfe08NtscUs;
        }
        if (game_id[3] == 'P' || game_id[3] == 'p') {
            return UnlockExtRegion::Gvfp08PalEu;
        }
    }
    return UnlockExtRegion::Gvfj08RevivalJp;
}

void VjDecompUnlocksAndExtras::record_campaign_clear(
    UnlockExtDifficulty cleared_diff,
    bool all_rainbow_v
) noexcept {
    // Clearing any campaign opens View Movie and Sound Test extras.
    extras_.view_movie_open = true;
    extras_.sound_test_open = true;
    extras_.movie_mask |= 0x00FFu;
    extras_.bgm_mask   |= 0x0000FFFFu;

    if (cleared_diff == UnlockExtDifficulty::Adult ||
        cleared_diff == UnlockExtDifficulty::VRated ||
        cleared_diff == UnlockExtDifficulty::UltraVRated) {
        g_sys_d4_flags_ |= (kUnlockExtBitVRated | kUnlockExtBitSilvia);
        extras_.art_gallery_open = true;
        extras_.gallery_art_mask |= 0x0000FFu;
    }

    if (cleared_diff == UnlockExtDifficulty::VRated ||
        cleared_diff == UnlockExtDifficulty::UltraVRated) {
        g_sys_d4_flags_ |= (kUnlockExtBitUltraVRated | kUnlockExtBitAlastor);
        extras_.movie_mask       |= 0x0FFFu;
        extras_.gallery_art_mask |= 0x00FFFFu;
    }

    if (cleared_diff == UnlockExtDifficulty::UltraVRated) {
        g_sys_d4_flags_ |= kUnlockExtBitCaptainBlue;
        extras_.movie_mask       |= 0xFFFFu;
        extras_.bgm_mask         |= 0xFFFFFFFFu;
        extras_.gallery_art_mask |= 0xFFFFFFu;
    }

    if (all_rainbow_v) {
        g_sys_d4_flags_ |= kUnlockExtBitInfiniteVfx;
    }
}

void VjDecompUnlocksAndExtras::unlock_movie(uint8_t movie_index) noexcept {
    if (movie_index < 16u) {
        extras_.movie_mask |= (uint32_t{1u} << movie_index);
        extras_.view_movie_open = true;
    }
}

void VjDecompUnlocksAndExtras::unlock_bgm(uint8_t bgm_index) noexcept {
    if (bgm_index < 32u) {
        extras_.bgm_mask |= (uint32_t{1u} << bgm_index);
        extras_.sound_test_open = true;
    }
}

void VjDecompUnlocksAndExtras::unlock_gallery_art(uint8_t art_index) noexcept {
    if (art_index < 24u) {
        extras_.gallery_art_mask |= (uint32_t{1u} << art_index);
        extras_.art_gallery_open = true;
    }
}

void VjDecompUnlocksAndExtras::deserialize_gsys_d4_flags(uint32_t raw_flags) noexcept {
    constexpr uint32_t kKnownMask =
        kUnlockExtBitVRated | kUnlockExtBitUltraVRated |
        kUnlockExtBitSilvia | kUnlockExtBitAlastor |
        kUnlockExtBitCaptainBlue | kUnlockExtBitInfiniteVfx;
    g_sys_d4_flags_ = raw_flags & kKnownMask;
}

bool VjDecompUnlocksAndExtras::is_difficulty_available(UnlockExtDifficulty diff) const noexcept {
    switch (diff) {
        case UnlockExtDifficulty::Sweet:
            return region_ == UnlockExtRegion::Gvfj08RevivalJp;
        case UnlockExtDifficulty::Kids:
        case UnlockExtDifficulty::Adult:
            return true;
        case UnlockExtDifficulty::VRated:
            return (g_sys_d4_flags_ & kUnlockExtBitVRated) != 0u;
        case UnlockExtDifficulty::UltraVRated:
            return (g_sys_d4_flags_ & kUnlockExtBitUltraVRated) != 0u;
    }
    return false;
}

bool VjDecompUnlocksAndExtras::is_hero_available(UnlockExtHero hero) const noexcept {
    switch (hero) {
        case UnlockExtHero::Joe:         return true;
        case UnlockExtHero::Silvia:      return (g_sys_d4_flags_ & kUnlockExtBitSilvia) != 0u;
        case UnlockExtHero::Alastor:     return (g_sys_d4_flags_ & kUnlockExtBitAlastor) != 0u;
        case UnlockExtHero::CaptainBlue: return (g_sys_d4_flags_ & kUnlockExtBitCaptainBlue) != 0u;
    }
    return false;
}

std::vector<UnlockExtDifficulty> VjDecompUnlocksAndExtras::available_difficulties() const {
    std::vector<UnlockExtDifficulty> out;
    const UnlockExtDifficulty all[] = {
        UnlockExtDifficulty::Sweet,
        UnlockExtDifficulty::Kids,
        UnlockExtDifficulty::Adult,
        UnlockExtDifficulty::VRated,
        UnlockExtDifficulty::UltraVRated
    };
    for (auto d : all) {
        if (is_difficulty_available(d)) {
            out.push_back(d);
        }
    }
    return out;
}

UnlockExtSnapshot VjDecompUnlocksAndExtras::snapshot() const noexcept {
    UnlockExtSnapshot s{};
    s.region                 = region_;
    s.g_sys_d4_flags         = g_sys_d4_flags_;
    s.sweet_mode_available   = is_difficulty_available(UnlockExtDifficulty::Sweet);
    s.v_rated_unlocked       = is_difficulty_available(UnlockExtDifficulty::VRated);
    s.ultra_v_rated_unlocked = is_difficulty_available(UnlockExtDifficulty::UltraVRated);
    s.silvia_unlocked        = is_hero_available(UnlockExtHero::Silvia);
    s.alastor_unlocked       = is_hero_available(UnlockExtHero::Alastor);
    s.captain_blue_unlocked  = is_hero_available(UnlockExtHero::CaptainBlue);
    s.infinite_vfx_unlocked  = (g_sys_d4_flags_ & kUnlockExtBitInfiniteVfx) != 0u;
    s.extras                 = extras_;
    return s;
}

} // namespace vj::decompiled

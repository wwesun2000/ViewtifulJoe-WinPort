#include "vj_decomp_unlocks_and_extras.hpp"

#include <cstdint>
#include <iostream>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check_true(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_EXPECT(expr) check_true(static_cast<bool>(expr), #expr, __LINE__)

void test_three_region_boot_rules() {
    VJ_EXPECT(vj::decompiled::VjDecompUnlocksAndExtras::parse_game_id("GVFJ08") ==
              vj::decompiled::UnlockExtRegion::Gvfj08RevivalJp);
    VJ_EXPECT(vj::decompiled::VjDecompUnlocksAndExtras::parse_game_id("GVFE08") ==
              vj::decompiled::UnlockExtRegion::Gvfe08NtscUs);
    VJ_EXPECT(vj::decompiled::VjDecompUnlocksAndExtras::parse_game_id("GVFP08") ==
              vj::decompiled::UnlockExtRegion::Gvfp08PalEu);

    vj::decompiled::VjDecompUnlocksAndExtras jp;
    jp.reset(vj::decompiled::UnlockExtRegion::Gvfj08RevivalJp);
    VJ_EXPECT(jp.is_difficulty_available(vj::decompiled::UnlockExtDifficulty::Sweet));
    VJ_EXPECT(jp.is_difficulty_available(vj::decompiled::UnlockExtDifficulty::Kids));
    VJ_EXPECT(jp.is_difficulty_available(vj::decompiled::UnlockExtDifficulty::Adult));
    VJ_EXPECT(!jp.is_difficulty_available(vj::decompiled::UnlockExtDifficulty::VRated));
    VJ_EXPECT(jp.available_difficulties().size() == 3u);

    vj::decompiled::VjDecompUnlocksAndExtras us;
    us.reset(vj::decompiled::UnlockExtRegion::Gvfe08NtscUs);
    VJ_EXPECT(!us.is_difficulty_available(vj::decompiled::UnlockExtDifficulty::Sweet));
    VJ_EXPECT(us.available_difficulties().size() == 2u);

    vj::decompiled::VjDecompUnlocksAndExtras eu;
    eu.reset(vj::decompiled::UnlockExtRegion::Gvfp08PalEu);
    VJ_EXPECT(!eu.is_difficulty_available(vj::decompiled::UnlockExtDifficulty::Sweet));
    VJ_EXPECT(eu.available_difficulties().size() == 2u);
}

void test_campaign_clear_cascade_and_gsys_d4_serialization() {
    vj::decompiled::VjDecompUnlocksAndExtras tr;
    tr.reset(vj::decompiled::UnlockExtRegion::Gvfj08RevivalJp);

    // Clearing Kids opens View Movie + Sound Test, but does NOT unlock V-Rated or Silvia
    tr.record_campaign_clear(vj::decompiled::UnlockExtDifficulty::Kids);
    VJ_EXPECT(tr.snapshot().extras.view_movie_open);
    VJ_EXPECT(tr.snapshot().extras.sound_test_open);
    VJ_EXPECT(!tr.snapshot().v_rated_unlocked);
    VJ_EXPECT(!tr.snapshot().silvia_unlocked);

    // Clearing Adult unlocks V-Rated (0x01), Silvia, and Art Gallery
    tr.record_campaign_clear(vj::decompiled::UnlockExtDifficulty::Adult);
    VJ_EXPECT((tr.serialize_gsys_d4_flags() & 0x01u) == 0x01u);
    VJ_EXPECT(tr.snapshot().v_rated_unlocked);
    VJ_EXPECT(tr.snapshot().silvia_unlocked);
    VJ_EXPECT(tr.snapshot().extras.art_gallery_open);
    VJ_EXPECT(!tr.snapshot().ultra_v_rated_unlocked);

    // Clearing V-Rated unlocks Ultra V-Rated (0x02) and Alastor
    tr.record_campaign_clear(vj::decompiled::UnlockExtDifficulty::VRated);
    VJ_EXPECT((tr.serialize_gsys_d4_flags() & 0x03u) == 0x03u);
    VJ_EXPECT(tr.snapshot().ultra_v_rated_unlocked);
    VJ_EXPECT(tr.snapshot().alastor_unlocked);
    VJ_EXPECT(!tr.snapshot().captain_blue_unlocked);

    // Clearing Ultra V-Rated with all Rainbow V unlocks Captain Blue and Infinite VFX
    tr.record_campaign_clear(vj::decompiled::UnlockExtDifficulty::UltraVRated, true);
    VJ_EXPECT(tr.snapshot().captain_blue_unlocked);
    VJ_EXPECT(tr.snapshot().infinite_vfx_unlocked);
    VJ_EXPECT(tr.available_difficulties().size() == 5u);

    // Roundtrip g_sys+0xD4 flags into a fresh instance
    const uint32_t saved_d4 = tr.serialize_gsys_d4_flags();
    vj::decompiled::VjDecompUnlocksAndExtras restored;
    restored.reset(vj::decompiled::UnlockExtRegion::Gvfe08NtscUs);
    restored.deserialize_gsys_d4_flags(saved_d4 | 0xFF000000u); // unknown upper bits masked
    VJ_EXPECT(restored.serialize_gsys_d4_flags() == saved_d4);
    VJ_EXPECT(restored.snapshot().v_rated_unlocked);
    VJ_EXPECT(restored.snapshot().ultra_v_rated_unlocked);
    VJ_EXPECT(restored.snapshot().captain_blue_unlocked);

    // Individual extras unlock
    restored.unlock_movie(3u);
    restored.unlock_bgm(12u);
    restored.unlock_gallery_art(7u);
    VJ_EXPECT((restored.snapshot().extras.movie_mask & (1u << 3u)) != 0u);
    VJ_EXPECT((restored.snapshot().extras.bgm_mask & (1u << 12u)) != 0u);
    VJ_EXPECT((restored.snapshot().extras.gallery_art_mask & (1u << 7u)) != 0u);
}

} // namespace

int main() {
    test_three_region_boot_rules();
    test_campaign_clear_cascade_and_gsys_d4_serialization();

    std::cout << "test_decomp_unlocks_and_extras: " << g_assertions << " assertions, "
              << g_failures << " failures.\n";
    return (g_failures == 0) ? 0 : 1;
}

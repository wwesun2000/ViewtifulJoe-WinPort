#include "l10n/vj_v3_live_combat_l10n_bridge.hpp"

#include <iostream>

namespace {

int g_vj_v3_l10n_failures = 0;

void vj_v3_expect(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "[FAIL] " << msg << "\n";
        ++g_vj_v3_l10n_failures;
    }
}

void test_shadow_mode_and_tutorial_cards() {
    vj::l10n::VjV3LiveCombatL10nBridge bridge{};
    vj_v3_expect(bridge.is_shadow_mode(), "Bridge must default to Read-Only Shadow Mode");

    for (uint8_t card = 1u; card <= 6u; ++card) {
        vj::l10n::VjV3LiveTelemetrySample sample{};
        sample.frame_counter = 1000ull + card;
        sample.vfx_active_bitmask = vj::l10n::kVjV3MaskTutorialCard;
        sample.camera_fovy_deg = 30.0f;
        sample.active_tutorial_card_id = card;
        sample.aspect_mode = vj::l10n::VjV3AspectMode::Widescreen16x9;
        sample.backend = vj::l10n::VjV3RenderBackendId::Vulkan13;

        const auto vk_em = bridge.observe_telemetry(sample);
        sample.backend = vj::l10n::VjV3RenderBackendId::Direct3D11;
        const auto dx_em = bridge.observe_telemetry(sample);

        vj_v3_expect(vk_em.phase == vj::l10n::VjV3CombatL10nPhase::TutorialCard,
            "Tutorial card telemetry must classify as TutorialCard");
        vj_v3_expect(vk_em.cues.size() == 2u, "Tutorial card must emit TopBanner + BottomPlaque cues");
        vj_v3_expect(vk_em.zero_center_demo_overlap,
            "Tutorial plaques must NEVER overlap center 3D Joe vs Bia-ky dodge demo zone");
        vj_v3_expect(vj::l10n::VjV3LiveCombatL10nBridge::verify_dual_backend_parity(vk_em, dx_em),
            "Vulkan 1.3 and D3D11 tutorial plaque emissions must have 100 percent parity");
    }
}

void test_free_practice_and_vwatch_all_aspects() {
    vj::l10n::VjV3LiveCombatL10nBridge bridge{};
    const vj::l10n::VjV3AspectMode aspects[3] = {
        vj::l10n::VjV3AspectMode::Original4x3,
        vj::l10n::VjV3AspectMode::Widescreen16x9,
        vj::l10n::VjV3AspectMode::Ultrawide21x9
    };

    for (auto aspect : aspects) {
        vj::l10n::VjV3LiveTelemetrySample prac{};
        prac.vfx_active_bitmask = vj::l10n::kVjV3MaskFreePractice;
        prac.camera_fovy_deg = 50.0f;
        prac.aspect_mode = aspect;
        const auto prac_em = bridge.observe_telemetry(prac);
        vj_v3_expect(prac_em.phase == vj::l10n::VjV3CombatL10nPhase::FreePracticeRoom,
            "0x00200200 bitmask must classify as FreePracticeRoom");
        vj_v3_expect(prac_em.zero_center_demo_overlap,
            "Free Practice plaques must avoid center demo band across all aspect ratios");
        vj_v3_expect(prac_em.cues.size() == 2u && prac_em.cues[1].dict_key == "VJV3_PRACTICE_EXIT_Z",
            "Free Practice must emit Z-exit prompt cue");

        vj::l10n::VjV3LiveTelemetrySample vwatch{};
        vwatch.vfx_active_bitmask = vj::l10n::kVjV3MaskForestLive;
        vwatch.vwatch_just_acquired = true;
        vwatch.aspect_mode = aspect;
        const auto vw_em = bridge.observe_telemetry(vwatch);
        vj_v3_expect(vw_em.phase == vj::l10n::VjV3CombatL10nPhase::VWatchUnlocked,
            "V-Watch acquisition flag must emit VWatchUnlocked phase");
        vj_v3_expect(vw_em.zero_center_demo_overlap,
            "V-Watch plaques must avoid center demo band across all aspect ratios");
    }
}

void test_forest_lockin_and_low_life() {
    vj::l10n::VjV3LiveCombatL10nBridge bridge{};
    vj::l10n::VjV3LiveTelemetrySample combat{};
    combat.vfx_active_bitmask = vj::l10n::kVjV3MaskForestLive;
    combat.camera_fovy_deg = 50.0f;
    combat.arena_lockin_active = true;
    combat.low_life_warning = true;
    combat.aspect_mode = vj::l10n::VjV3AspectMode::Ultrawide21x9;

    const auto em = bridge.observe_telemetry(combat);
    vj_v3_expect(em.phase == vj::l10n::VjV3CombatL10nPhase::ForestLiveCombat,
        "0x00008000 must classify as ForestLiveCombat");
    vj_v3_expect(em.cues.size() == 2u, "Lock-in + low life must emit 2 non-overlapping cues");
    vj_v3_expect(em.zero_center_demo_overlap, "Combat banners must stay outside center action band");
}

} // namespace

int main() {
    test_shadow_mode_and_tutorial_cards();
    test_free_practice_and_vwatch_all_aspects();
    test_forest_lockin_and_low_life();

    if (g_vj_v3_l10n_failures != 0) {
        std::cerr << "VjV3LiveCombatL10nBridge tests FAILED: " << g_vj_v3_l10n_failures << " failure(s).\n";
        return 1;
    }
    std::cout << "VjV3LiveCombatL10nBridge tests PASSED (all assertions green).\n";
    return 0;
}

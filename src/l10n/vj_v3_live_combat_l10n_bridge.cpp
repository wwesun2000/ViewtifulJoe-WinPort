#include "vj_v3_live_combat_l10n_bridge.hpp"

#include <cmath>

namespace vj::l10n {
namespace {

inline float vj_v3_aspect_canvas_width(VjV3AspectMode mode) noexcept {
    constexpr float kBaseH = 448.0f;
    switch (mode) {
        case VjV3AspectMode::Widescreen16x9:
            return kBaseH * (16.0f / 9.0f);
        case VjV3AspectMode::Ultrawide21x9:
            return kBaseH * (21.0f / 9.0f);
        case VjV3AspectMode::Original4x3:
        default:
            return 512.0f;
    }
}

inline VjV3PlaqueCue vj_v3_make_cue(
    const char* key,
    VjV3ComicPlaqueSlot slot,
    VjV3PlaqueScope scope,
    uint32_t fill_rgba,
    VjV3AspectMode aspect_mode
) {
    VjV3PlaqueCue cue{};
    cue.dict_key = key;
    cue.slot = slot;
    cue.scope = scope;
    cue.fill_rgba = fill_rgba;
    cue.outline_rgba = kVjV3ColorOutlineBlack;
    cue.safe_box = VjV3LiveCombatL10nBridge::compute_safe_box(slot, aspect_mode);
    return cue;
}

inline bool vj_v3_near_equal(float a, float b) noexcept {
    return std::fabs(a - b) <= 1e-4f;
}

} // namespace

VjV3LiveCombatL10nBridge::VjV3LiveCombatL10nBridge(const VjV3BridgeConfig& config) noexcept
    : config_(config) {}

VjV3CombatL10nPhase VjV3LiveCombatL10nBridge::classify_phase(
    uint32_t vfx_active_bitmask,
    float camera_fovy_deg,
    bool vwatch_just_acquired
) noexcept {
    if (vwatch_just_acquired) {
        return VjV3CombatL10nPhase::VWatchUnlocked;
    }
    if (vfx_active_bitmask == kVjV3MaskTutorialCard ||
        (camera_fovy_deg >= 25.0f && camera_fovy_deg <= 35.0f && (vfx_active_bitmask & 0x00200000u) != 0u)) {
        return VjV3CombatL10nPhase::TutorialCard;
    }
    if (vfx_active_bitmask == kVjV3MaskFreePractice) {
        return VjV3CombatL10nPhase::FreePracticeRoom;
    }
    if ((vfx_active_bitmask & kVjV3MaskForestLive) != 0u) {
        return VjV3CombatL10nPhase::ForestLiveCombat;
    }
    return VjV3CombatL10nPhase::Inactive;
}

VjV3PlaqueSafeBox VjV3LiveCombatL10nBridge::compute_safe_box(
    VjV3ComicPlaqueSlot slot,
    VjV3AspectMode aspect_mode
) noexcept {
    VjV3PlaqueSafeBox box{};
    constexpr float kBase43W = 512.0f;
    constexpr float kBaseH = 448.0f;
    const float canvas_w = vj_v3_aspect_canvas_width(aspect_mode);
    const float hud_left = (canvas_w - kBase43W) * 0.5f;

    box.canvas_w = canvas_w;
    box.canvas_h = kBaseH;

    // Keep plaques inside the centered 4:3 HUD safe zone horizontally (Rule 3)
    // and strictly outside the center 3D demo band [0.22, 0.74] vertically.
    const float inner_margin_x = 24.0f;
    box.logical_x = hud_left + inner_margin_x;
    box.logical_w = kBase43W - (2.0f * inner_margin_x);

    if (slot == VjV3ComicPlaqueSlot::TopBanner) {
        box.norm_y = 0.04f;
        box.norm_h = 0.14f; // Ends at 0.18 < 0.22 center demo top
    } else {
        box.norm_y = 0.78f; // Starts at 0.78 > 0.74 center demo bottom
        box.norm_h = 0.17f; // Ends at 0.95
    }

    box.logical_y = box.norm_y * kBaseH;
    box.logical_h = box.norm_h * kBaseH;
    box.norm_x = box.logical_x / canvas_w;
    box.norm_w = box.logical_w / canvas_w;
    return box;
}

bool VjV3LiveCombatL10nBridge::intersects_center_demo_zone(
    const VjV3PlaqueSafeBox& box,
    float demo_min_y,
    float demo_max_y
) noexcept {
    const float box_top = box.norm_y;
    const float box_bottom = box.norm_y + box.norm_h;
    return (box_bottom > demo_min_y) && (box_top < demo_max_y);
}

VjV3PlaqueEmission VjV3LiveCombatL10nBridge::observe_telemetry(
    const VjV3LiveTelemetrySample& sample
) const {
    VjV3PlaqueEmission out{};
    out.frame_counter = sample.frame_counter;
    out.aspect_mode = sample.aspect_mode;
    out.backend = sample.backend;
    out.shadow_mode_active = config_.shadow_observation_only;
    out.phase = classify_phase(
        sample.vfx_active_bitmask,
        sample.camera_fovy_deg,
        sample.vwatch_just_acquired
    );

    switch (out.phase) {
        case VjV3CombatL10nPhase::TutorialCard: {
            switch (sample.active_tutorial_card_id) {
                case 2u:
                    out.cues.push_back(vj_v3_make_cue(
                        "VJV3_TUT_VJ02_HEADER", VjV3ComicPlaqueSlot::TopBanner,
                        VjV3PlaqueScope::FunctionalMenu, kVjV3ColorVfxGold, sample.aspect_mode));
                    out.cues.push_back(vj_v3_make_cue(
                        "VJV3_TUT_VJ02_INPUT", VjV3ComicPlaqueSlot::BottomPlaque,
                        VjV3PlaqueScope::SystemPrompt, kVjV3ColorSystemCyan, sample.aspect_mode));
                    break;
                case 3u:
                    out.cues.push_back(vj_v3_make_cue(
                        "VJV3_TUT_VJ03_HEADER", VjV3ComicPlaqueSlot::TopBanner,
                        VjV3PlaqueScope::FunctionalMenu, kVjV3ColorVfxGold, sample.aspect_mode));
                    out.cues.push_back(vj_v3_make_cue(
                        "VJV3_TUT_VJ03_INPUT", VjV3ComicPlaqueSlot::BottomPlaque,
                        VjV3PlaqueScope::SystemPrompt, kVjV3ColorSystemCyan, sample.aspect_mode));
                    break;
                case 4u:
                    out.cues.push_back(vj_v3_make_cue(
                        "VJV3_TUT_VJ04_HEADER", VjV3ComicPlaqueSlot::TopBanner,
                        VjV3PlaqueScope::FunctionalMenu, kVjV3ColorVfxGold, sample.aspect_mode));
                    out.cues.push_back(vj_v3_make_cue(
                        "VJV3_TUT_VJ04_INPUT", VjV3ComicPlaqueSlot::BottomPlaque,
                        VjV3PlaqueScope::SystemPrompt, kVjV3ColorSystemCyan, sample.aspect_mode));
                    break;
                case 5u:
                    out.cues.push_back(vj_v3_make_cue(
                        "VJV3_TUT_VJ05_HEADER", VjV3ComicPlaqueSlot::TopBanner,
                        VjV3PlaqueScope::FunctionalMenu, kVjV3ColorVfxGold, sample.aspect_mode));
                    out.cues.push_back(vj_v3_make_cue(
                        "VJV3_TUT_VJ05_INPUT", VjV3ComicPlaqueSlot::BottomPlaque,
                        VjV3PlaqueScope::SystemPrompt, kVjV3ColorSystemCyan, sample.aspect_mode));
                    break;
                case 6u:
                    out.cues.push_back(vj_v3_make_cue(
                        "VJV3_TUT_VJ06_HEADER", VjV3ComicPlaqueSlot::TopBanner,
                        VjV3PlaqueScope::FunctionalMenu, kVjV3ColorVfxGold, sample.aspect_mode));
                    out.cues.push_back(vj_v3_make_cue(
                        "VJV3_TUT_VJ06_INPUT", VjV3ComicPlaqueSlot::BottomPlaque,
                        VjV3PlaqueScope::SystemPrompt, kVjV3ColorSystemCyan, sample.aspect_mode));
                    break;
                case 1u:
                default:
                    out.cues.push_back(vj_v3_make_cue(
                        "VJV3_TUT_VJ01_HEADER", VjV3ComicPlaqueSlot::TopBanner,
                        VjV3PlaqueScope::FunctionalMenu, kVjV3ColorVfxGold, sample.aspect_mode));
                    out.cues.push_back(vj_v3_make_cue(
                        "VJV3_TUT_VJ01_INPUT", VjV3ComicPlaqueSlot::BottomPlaque,
                        VjV3PlaqueScope::SystemPrompt, kVjV3ColorSystemCyan, sample.aspect_mode));
                    break;
            }
            break;
        }
        case VjV3CombatL10nPhase::FreePracticeRoom:
            out.cues.push_back(vj_v3_make_cue(
                "VJV3_PRACTICE_BANNER", VjV3ComicPlaqueSlot::TopBanner,
                VjV3PlaqueScope::FunctionalMenu, kVjV3ColorVfxGold, sample.aspect_mode));
            out.cues.push_back(vj_v3_make_cue(
                "VJV3_PRACTICE_EXIT_Z", VjV3ComicPlaqueSlot::BottomPlaque,
                VjV3PlaqueScope::SystemPrompt, kVjV3ColorSystemCyan, sample.aspect_mode));
            break;
        case VjV3CombatL10nPhase::VWatchUnlocked:
            out.cues.push_back(vj_v3_make_cue(
                "VJV3_JOE_HENSHIN_CALL", VjV3ComicPlaqueSlot::TopBanner,
                VjV3PlaqueScope::StoryDialogue, kVjV3ColorHeroRed, sample.aspect_mode));
            out.cues.push_back(vj_v3_make_cue(
                "VJV3_VWATCH_ACQUIRED", VjV3ComicPlaqueSlot::BottomPlaque,
                VjV3PlaqueScope::SystemPrompt, kVjV3ColorVfxGold, sample.aspect_mode));
            break;
        case VjV3CombatL10nPhase::ForestLiveCombat:
            if (sample.arena_lockin_active) {
                out.cues.push_back(vj_v3_make_cue(
                    "VJV3_COMBAT_LOCKIN_X03", VjV3ComicPlaqueSlot::TopBanner,
                    VjV3PlaqueScope::FunctionalMenu, kVjV3ColorHeroRed, sample.aspect_mode));
            }
            if (sample.low_life_warning) {
                out.cues.push_back(vj_v3_make_cue(
                    "VJV3_COMBAT_LOW_LIFE", VjV3ComicPlaqueSlot::BottomPlaque,
                    VjV3PlaqueScope::SystemPrompt, kVjV3ColorHeroRed, sample.aspect_mode));
            }
            break;
        case VjV3CombatL10nPhase::Inactive:
        default:
            break;
    }

    out.zero_center_demo_overlap = true;
    for (const auto& cue : out.cues) {
        if (intersects_center_demo_zone(cue.safe_box, config_.center_demo_min_y, config_.center_demo_max_y)) {
            out.zero_center_demo_overlap = false;
            break;
        }
    }
    return out;
}

bool VjV3LiveCombatL10nBridge::verify_dual_backend_parity(
    const VjV3PlaqueEmission& vulkan_emission,
    const VjV3PlaqueEmission& d3d11_emission
) noexcept {
    if (vulkan_emission.phase != d3d11_emission.phase ||
        vulkan_emission.cues.size() != d3d11_emission.cues.size()) {
        return false;
    }
    for (size_t i = 0u; i < vulkan_emission.cues.size(); ++i) {
        const auto& a = vulkan_emission.cues[i];
        const auto& b = d3d11_emission.cues[i];
        if (a.dict_key != b.dict_key ||
            a.slot != b.slot ||
            a.scope != b.scope ||
            a.fill_rgba != b.fill_rgba ||
            !vj_v3_near_equal(a.safe_box.logical_x, b.safe_box.logical_x) ||
            !vj_v3_near_equal(a.safe_box.logical_y, b.safe_box.logical_y) ||
            !vj_v3_near_equal(a.safe_box.logical_w, b.safe_box.logical_w) ||
            !vj_v3_near_equal(a.safe_box.logical_h, b.safe_box.logical_h)) {
            return false;
        }
    }
    return true;
}

} // namespace vj::l10n

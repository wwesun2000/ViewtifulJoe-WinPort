#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace vj::l10n {

// Verified GVFJ08 Rev 0 g_sys+0xAB8 state bitmasks (DEC-037)
inline constexpr uint32_t kVjV3MaskForestLive = 0x00008000u;
inline constexpr uint32_t kVjV3MaskTutorialCard = 0x00200300u;
inline constexpr uint32_t kVjV3MaskFreePractice = 0x00200200u;

// Comic palette RGBA8 values matching src/l10n/vj_l10n.hpp::ComicPaletteToken
inline constexpr uint32_t kVjV3ColorDialogueWhite = 0xFFFDF8FFu;
inline constexpr uint32_t kVjV3ColorHeroRed = 0xE62117FFu;
inline constexpr uint32_t kVjV3ColorVfxGold = 0xFFD21EFFu;
inline constexpr uint32_t kVjV3ColorAlertYellow = 0xFFE94AFFu;
inline constexpr uint32_t kVjV3ColorSystemCyan = 0x4CE8FFFFu;
inline constexpr uint32_t kVjV3ColorOutlineBlack = 0x101014FFu;

enum class VjV3AspectMode : uint8_t {
    Original4x3 = 0u,
    Widescreen16x9 = 1u,
    Ultrawide21x9 = 2u
};

enum class VjV3RenderBackendId : uint8_t {
    Vulkan13 = 0u,
    Direct3D11 = 1u
};

enum class VjV3CombatL10nPhase : uint8_t {
    Inactive = 0u,
    TutorialCard = 1u,
    FreePracticeRoom = 2u,
    ForestLiveCombat = 3u,
    VWatchUnlocked = 4u
};

enum class VjV3ComicPlaqueSlot : uint8_t {
    TopBanner = 0u,
    BottomPlaque = 1u
};

enum class VjV3PlaqueScope : uint8_t {
    StoryDialogue = 0u,
    FunctionalMenu = 1u,
    SystemPrompt = 2u
};

struct VjV3PlaqueSafeBox {
    // Normalized [0, 1] screen coordinates for backend-agnostic overlap checks.
    float norm_x = 0.0f;
    float norm_y = 0.0f;
    float norm_w = 0.0f;
    float norm_h = 0.0f;
    // Aspect-calibrated logical coordinates matching centered 4:3 HUD safe zone.
    float logical_x = 0.0f;
    float logical_y = 0.0f;
    float logical_w = 0.0f;
    float logical_h = 0.0f;
    float canvas_w = 512.0f;
    float canvas_h = 448.0f;
};

struct VjV3PlaqueCue {
    std::string dict_key;
    VjV3ComicPlaqueSlot slot = VjV3ComicPlaqueSlot::BottomPlaque;
    VjV3PlaqueScope scope = VjV3PlaqueScope::SystemPrompt;
    uint32_t fill_rgba = kVjV3ColorDialogueWhite;
    uint32_t outline_rgba = kVjV3ColorOutlineBlack;
    VjV3PlaqueSafeBox safe_box{};
};

struct VjV3LiveTelemetrySample {
    uint64_t frame_counter = 0ull;
    uint32_t vfx_active_bitmask = 0u;
    float camera_fovy_deg = 50.0f;
    uint8_t active_tutorial_card_id = 0u; // 1..6 for VJ01/06..VJ06/06; 0 if unknown/none
    bool vwatch_just_acquired = false;
    bool arena_lockin_active = false;
    bool low_life_warning = false;
    VjV3AspectMode aspect_mode = VjV3AspectMode::Widescreen16x9;
    VjV3RenderBackendId backend = VjV3RenderBackendId::Vulkan13;
};

struct VjV3BridgeConfig {
    // Default Read-Only Shadow Mode per HOST_RUNTIME_SAFETY:
    // strictly observes telemetry and computes overlay cues without mutating Guest RAM.
    bool shadow_observation_only = true;
    // Protected center 3D Joe vs Bia-ky dodge demonstration vertical band (normalized Y).
    float center_demo_min_y = 0.22f;
    float center_demo_max_y = 0.74f;
};

struct VjV3PlaqueEmission {
    VjV3CombatL10nPhase phase = VjV3CombatL10nPhase::Inactive;
    uint64_t frame_counter = 0ull;
    VjV3AspectMode aspect_mode = VjV3AspectMode::Widescreen16x9;
    VjV3RenderBackendId backend = VjV3RenderBackendId::Vulkan13;
    bool shadow_mode_active = true;
    bool zero_center_demo_overlap = true;
    std::vector<VjV3PlaqueCue> cues;
};

class VjV3LiveCombatL10nBridge {
public:
    explicit VjV3LiveCombatL10nBridge(const VjV3BridgeConfig& config = VjV3BridgeConfig{}) noexcept;

    [[nodiscard]] const VjV3BridgeConfig& config() const noexcept { return config_; }
    [[nodiscard]] bool is_shadow_mode() const noexcept { return config_.shadow_observation_only; }

    // Observes live read-only telemetry and emits non-overlapping comic plaque cues.
    [[nodiscard]] VjV3PlaqueEmission observe_telemetry(const VjV3LiveTelemetrySample& sample) const;

    // Computes aspect-safe plaque coordinates that stay strictly outside the center 3D demo band.
    [[nodiscard]] static VjV3PlaqueSafeBox compute_safe_box(
        VjV3ComicPlaqueSlot slot,
        VjV3AspectMode aspect_mode
    ) noexcept;

    // Verifies that a plaque safe box never intersects the center 3D Joe vs Bia-ky demo band.
    [[nodiscard]] static bool intersects_center_demo_zone(
        const VjV3PlaqueSafeBox& box,
        float demo_min_y = 0.22f,
        float demo_max_y = 0.74f
    ) noexcept;

    // Verifies 100 percent cue and coordinate parity between Vulkan 1.3 and Direct3D 11 emissions.
    [[nodiscard]] static bool verify_dual_backend_parity(
        const VjV3PlaqueEmission& vulkan_emission,
        const VjV3PlaqueEmission& d3d11_emission
    ) noexcept;

    [[nodiscard]] static VjV3CombatL10nPhase classify_phase(
        uint32_t vfx_active_bitmask,
        float camera_fovy_deg,
        bool vwatch_just_acquired
    ) noexcept;

private:
    VjV3BridgeConfig config_{};
};

} // namespace vj::l10n

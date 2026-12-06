#pragma once

#include "vj_v3_live_combat_l10n_bridge.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace vj::l10n {

struct VjV7SubtitleRect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
};

struct VjV7ComicPlaqueDrawCmd {
    std::string dict_key;
    std::vector<std::string> wrapped_lines;
    uint32_t current_page_index = 0u;
    uint32_t total_pages = 1u;
    uint32_t text_rgba = kVjV3ColorDialogueWhite;
    uint32_t outline_rgba = kVjV3ColorOutlineBlack;
    uint32_t plaque_bg_rgba = 0x101014D8u;
    VjV7SubtitleRect plaque_rect{};
    VjV3PlaqueSafeBox safe_box{};
    VjV3RenderBackendId backend = VjV3RenderBackendId::Vulkan13;
};

struct VjV7SubtitleFrameOutput {
    VjV3CombatL10nPhase phase = VjV3CombatL10nPhase::Inactive;
    bool zero_center_overlap = true;
    std::vector<VjV7ComicPlaqueDrawCmd> draw_commands;
};

class VjV7LiveSubtitleEngine {
public:
    explicit VjV7LiveSubtitleEngine(const VjV3BridgeConfig& cfg = VjV3BridgeConfig{}) noexcept;

    // Splits UTF-8 text on <04> pagination tags.
    [[nodiscard]] static std::vector<std::string> split_pages(const std::string& utf8_text);

    // Wraps UTF-8 text to max_display_cols (CJK=2, ASCII=1) enforcing kinsoku rules
    // (no orphaned leading punctuation: 。、！？』】).
    [[nodiscard]] static std::vector<std::string> wrap_kinsoku_lines(
        const std::string& utf8_page,
        size_t max_display_cols = 36u
    );

    // Builds ready-to-render dual-backend comic plaque draw commands from live telemetry + text.
    [[nodiscard]] VjV7SubtitleFrameOutput build_frame_commands(
        const VjV3LiveTelemetrySample& telemetry,
        const std::string& observed_utf8_text,
        uint32_t requested_page_index = 0u,
        size_t max_display_cols = 36u
    ) const;

    // Verifies 100% layout and color parity between Vulkan 1.3 and Direct3D 11 draw commands.
    [[nodiscard]] static bool verify_dual_backend_parity(
        const VjV7SubtitleFrameOutput& vulkan_out,
        const VjV7SubtitleFrameOutput& d3d11_out
    ) noexcept;

private:
    static bool is_kinsoku_no_start(const std::string& cp) noexcept;
    static size_t utf8_codepoint_len(unsigned char lead) noexcept;
    static size_t display_width_of_cp(const std::string& cp) noexcept;

    VjV3LiveCombatL10nBridge bridge_{};
};

} // namespace vj::l10n

#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Multi-Choice Comic Prompt Box Layout
// Supports 2..6 selectable options (Yes/No, Shop Buy, Save Overwrite, etc.)
// with CJK/Latin width balancing, symmetric comic cursor badge spacing,
// and 4:3 / 16:9 / 21:9 safe-box containment.
// Standalone C++20, zero <windows.h> dependency, zero name collisions.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vj::l10n {

enum class ChoiceMenuPreset : uint8_t {
    YesNo         = 0u,
    ShopBuy       = 1u,
    SaveOverwrite = 2u,
    Custom        = 3u
};

enum class ChoiceMenuAspect : uint8_t {
    Ratio4x3  = 0u,
    Ratio16x9 = 1u,
    Ratio21x9 = 2u
};

enum class ChoiceMenuOrientation : uint8_t {
    VerticalStack = 0u,
    HorizontalRow = 1u
};

struct ChoiceMenuRect {
    float x      = 0.0f;
    float y      = 0.0f;
    float width  = 0.0f;
    float height = 0.0f;

    [[nodiscard]] constexpr float right() const noexcept { return x + width; }
    [[nodiscard]] constexpr float bottom() const noexcept { return y + height; }
    [[nodiscard]] constexpr float center_x() const noexcept { return x + width * 0.5f; }
    [[nodiscard]] constexpr float center_y() const noexcept { return y + height * 0.5f; }
};

struct ChoiceMenuSafeBox {
    float canvas_w      = 640.0f;
    float canvas_h      = 480.0f;
    float x             = 0.0f;
    float y             = 0.0f;
    float width         = 0.0f;
    float height        = 0.0f;
    float margin_left   = 0.0f;
    float margin_right  = 0.0f;
    float margin_top    = 0.0f;
    float margin_bottom = 0.0f;

    [[nodiscard]] constexpr float right() const noexcept { return x + width; }
    [[nodiscard]] constexpr float bottom() const noexcept { return y + height; }
};

struct ChoiceMenuOptionInput {
    std::string id{};
    std::string label_utf8{};
    std::string badge_utf8{};
    bool        enabled = true;
};

struct ChoiceMenuLayoutRequest {
    ChoiceMenuPreset                   preset             = ChoiceMenuPreset::Custom;
    ChoiceMenuAspect                   aspect             = ChoiceMenuAspect::Ratio16x9;
    ChoiceMenuOrientation              orientation        = ChoiceMenuOrientation::VerticalStack;
    std::string                        prompt_title_utf8{};
    std::vector<ChoiceMenuOptionInput> options{};
    std::size_t                        selected_index     = 0u;
    float                              preferred_width_px = 420.0f;
    float                              base_half_col_px   = 10.5f;
    float                              base_line_h_px     = 24.0f;
    float                              pad_x_px           = 20.0f;
    float                              pad_y_px           = 16.0f;
    float                              option_gap_px      = 10.0f;
    float                              cursor_badge_w_px  = 22.0f;
    float                              cursor_badge_h_px  = 20.0f;
    float                              cursor_gap_px      = 10.0f;
    float                              min_font_scale     = 0.58f;
    float                              max_font_scale     = 1.00f;
    std::size_t                        max_option_lines   = 3u;
    std::size_t                        max_title_lines    = 3u;
    bool                               symmetric_cursor   = true;
};

struct ChoiceMenuOptionBox {
    std::size_t    index            = 0u;
    std::string    id{};
    std::string    wrapped_label{};
    std::string    badge_utf8{};
    std::size_t    line_count       = 1u;
    std::size_t    max_line_cols    = 0u;
    ChoiceMenuRect slot_rect{};
    ChoiceMenuRect text_rect{};
    ChoiceMenuRect left_cursor_rect{};
    ChoiceMenuRect right_cursor_rect{};
    bool           enabled          = true;
    bool           selected         = false;
};

struct ChoiceMenuLayoutResult {
    bool                             valid               = false;
    ChoiceMenuOrientation            resolved_orientation = ChoiceMenuOrientation::VerticalStack;
    ChoiceMenuSafeBox                safe_box{};
    ChoiceMenuRect                   panel_rect{};
    ChoiceMenuRect                   title_rect{};
    std::string                      wrapped_title{};
    std::size_t                      title_line_count    = 0u;
    std::vector<ChoiceMenuOptionBox> option_boxes{};
    std::size_t                      selected_index      = 0u;
    ChoiceMenuRect                   active_left_cursor{};
    ChoiceMenuRect                   active_right_cursor{};
    float                            resolved_font_scale = 1.0f;
    bool                             shrunk_to_fit       = false;
    bool                             clamped_to_safe_box = false;
    bool                             all_within_safe_box = false;
};

class VjDialogueChoiceMenuLayout {
public:
    static constexpr std::size_t kMinOptions = 2u;
    static constexpr std::size_t kMaxOptions = 6u;

    VjDialogueChoiceMenuLayout() = default;

    // Computes aspect-ratio safe box on a 480p logical height canvas (4:3, 16:9, 21:9).
    [[nodiscard]] static ChoiceMenuSafeBox compute_safe_box(ChoiceMenuAspect aspect) noexcept;

    // UTF-8 CJK/Latin display column width (ASCII/halfwidth = 1, CJK/fullwidth = 2).
    [[nodiscard]] static std::size_t measure_display_cols(std::string_view utf8_text) noexcept;

    // Balanced CJK/Latin line wrapper (obeys basic CJK kinsoku punctuation rules
    // and balances line lengths across lines when wrapping long strings).
    [[nodiscard]] static std::string wrap_balanced_cjk(std::string_view utf8_text,
                                                       std::size_t max_cols,
                                                       std::size_t max_lines = 4u);

    // Returns true if inner rect is fully contained inside outer safe box (within eps).
    [[nodiscard]] static bool rect_inside_safe_box(const ChoiceMenuRect& r,
                                                   const ChoiceMenuSafeBox& box,
                                                   float eps = 0.01f) noexcept;

    // Builds a full multi-choice comic prompt layout for 2..6 options.
    [[nodiscard]] ChoiceMenuLayoutResult compute_layout(const ChoiceMenuLayoutRequest& req) const;

private:
    static uint32_t decode_utf8_cp(std::string_view s, std::size_t& idx, std::size_t& out_len) noexcept;
    static std::size_t cp_cols(uint32_t cp) noexcept;
    static bool is_no_line_start(uint32_t cp) noexcept;
    static bool is_no_line_end(uint32_t cp) noexcept;
    static std::vector<std::string> wrap_greedy_lines(std::string_view utf8_text, std::size_t max_cols);
    static std::size_t max_cols_of_lines(const std::vector<std::string>& lines) noexcept;
};

} // namespace vj::l10n

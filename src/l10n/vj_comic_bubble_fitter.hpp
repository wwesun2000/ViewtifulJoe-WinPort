#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Comic Speech-Bubble Geometry, Narrator Box &
// Portrait Safe Auto-Fitter (CJK Kinsoku + 4:3/16:9/21:9 Safe Bounds)
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct BubbleSafeBounds / Bubble* identifiers so it NEVER collides
// with vj::l10n::OverlaySafeBox or vj::l10n::DialogueLayout.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vj::l10n {

enum class BubbleKind : uint8_t {
    SpeechBubble    = 0u,
    NarratorBox     = 1u,
    BossIntroBanner = 2u
};

enum class BubbleAspectMode : uint8_t {
    Ratio4x3  = 0u,
    Ratio16x9 = 1u,
    Ratio21x9 = 2u
};

enum class BubblePortraitSide : uint8_t {
    None  = 0u,
    Left  = 1u,
    Right = 2u
};

struct BubbleRect {
    float x      = 0.0f;
    float y      = 0.0f;
    float width  = 0.0f;
    float height = 0.0f;

    [[nodiscard]] constexpr float right() const noexcept { return x + width; }
    [[nodiscard]] constexpr float bottom() const noexcept { return y + height; }
};

struct BubbleSafeBounds {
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
};

struct BubblePortraitExclusion {
    BubblePortraitSide side = BubblePortraitSide::None;
    BubbleRect         rect{};
    float              padding_px = 12.0f;
};

struct BubbleFitRequest {
    std::string             utf8_text{};
    BubbleKind              kind               = BubbleKind::SpeechBubble;
    BubbleAspectMode        aspect             = BubbleAspectMode::Ratio16x9;
    float                   anchor_x           = 320.0f;
    float                   anchor_y           = 340.0f;
    float                   preferred_width_px = 420.0f;
    float                   base_glyph_w_px    = 11.0f; // half-width column advance at scale 1.0
    float                   base_line_h_px     = 26.0f;
    float                   pad_x_px           = 18.0f;
    float                   pad_y_px           = 14.0f;
    float                   min_font_scale     = 0.60f;
    float                   max_font_scale     = 1.00f;
    std::size_t             max_lines          = 4u;
    BubblePortraitExclusion portrait{};
};

struct BubbleFitResult {
    BubbleRect       bubble_rect{};
    BubbleSafeBounds safe_bounds{};
    std::string      wrapped_text{};
    std::size_t      line_count           = 1u;
    std::size_t      max_line_cols        = 0u;
    float            resolved_font_scale  = 1.0f;
    bool             shifted_for_portrait = false;
    bool             clamped_to_safe_zone = false;
    bool             shrunk_to_fit        = false;
    bool             overlaps_portrait    = false;
};

class VjComicBubbleFitter {
public:
    VjComicBubbleFitter() = default;

    // Computes aspect-ratio safe bounds (4:3, 16:9, 21:9) on a 480p logical height canvas,
    // keeping HUD / film-sprocket bottom margin and ultrawide side safe zones intact.
    [[nodiscard]] static BubbleSafeBounds compute_safe_bounds(BubbleAspectMode aspect,
                                                              BubbleKind kind = BubbleKind::SpeechBubble) noexcept;

    // UTF-8 CJK display column counter (ASCII/halfwidth = 1, CJK/fullwidth = 2).
    [[nodiscard]] static std::size_t measure_display_cols(std::string_view utf8_line) noexcept;

    // CJK kinsoku-aware line wrapper (no leading closing punctuation, no trailing opening brackets).
    [[nodiscard]] static std::string wrap_text_kinsoku(std::string_view utf8_text,
                                                       std::size_t max_cols);

    // Axis-aligned rectangle intersection test.
    [[nodiscard]] static bool rects_overlap(const BubbleRect& a, const BubbleRect& b) noexcept;

    // Sizes, wraps, avoids speaker portrait exclusion, and clamps a comic bubble inside safe bounds.
    [[nodiscard]] BubbleFitResult fit_bubble(const BubbleFitRequest& req) const;

private:
    static uint32_t decode_utf8_cp(std::string_view s, std::size_t& idx, std::size_t& out_len) noexcept;
    static std::size_t cp_cols(uint32_t cp) noexcept;
    static bool is_no_line_start(uint32_t cp) noexcept;
    static bool is_no_line_end(uint32_t cp) noexcept;
};

} // namespace vj::l10n

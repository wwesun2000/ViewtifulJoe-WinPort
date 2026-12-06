#pragma once

// ============================================================================
// Viewtiful Joe Revival (GVFJ08) — Story Dialogue Pagination, Control-Code
// Color Token Parser, Speaker Layout & Shift-JIS Stream Slicer (Milestone 4)
//
// Strictly follows the single-active-page pointer tracking rule:
//   only the currently active page is surfaced per frame (never dumps all pages).
// ============================================================================

#include "ngc_game_adapter.hpp"
#include "vj_l10n.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vj::l10n {

// Safe-zone margins inside the centered 512x448 logical 4:3 dialogue frame:
// avoids side character portrait busts and bottom Slow/VFX film sprocket holes.
inline constexpr float kDialogueSafeTopMargin            = 16.0f;
inline constexpr float kDialogueSafeBottomSprocketMargin = 36.0f;
inline constexpr float kDialogueSafePortraitSideMargin   = 44.0f;

enum class DialogueControlEvent : uint8_t {
    None = 0u,
    LineBreak,
    WaitInput,
    PageBreak
};

struct DialogueColorSpan {
    std::string       text;
    ComicPaletteToken token           = ComicPaletteToken::DialogueWhite;
    uint32_t          rgba            = static_cast<uint32_t>(ComicPaletteToken::DialogueWhite);
    bool              starts_new_line = false;
    uint32_t          wait_frames     = 0u;
};

struct DialoguePage {
    size_t                         page_index          = 0u;
    std::string                    speaker_name;
    ComicPaletteToken              speaker_palette     = ComicPaletteToken::VfxGold;
    std::vector<DialogueColorSpan> spans;
    std::string                    plain_text;
    std::string                    wrapped_text;
    bool                           requires_wait_input = false;
    uint32_t                       wait_frames         = 0u;
};

struct DialoguePageLayout {
    DialoguePage   page{};
    DialogueLayout box{};
    float          logical_canvas_w = 512.0f;
    float          logical_canvas_h = 448.0f;
    float          safe_x           = 0.0f;
    float          safe_y           = 0.0f;
    float          safe_w           = 0.0f;
    float          safe_h           = 0.0f;
    float          scale_x          = 0.74f;
    float          scale_y          = 0.74f;
};

// Maps named color tags ("HeroRed", "CelCyan", "SystemCyan", "VfxGold", "AlertYellow",
// "DialogueWhite") or "#RRGGBB" hex codes to ComicPaletteToken & RGBA8888.
[[nodiscard]] ComicPaletteToken resolve_dialogue_color_tag(
    std::string_view tag_value,
    uint32_t& out_rgba
) noexcept;

// Resolves a speaker's signature comic palette token (Joe -> HeroRed, Silvia -> VfxGold, etc.).
[[nodiscard]] ComicPaletteToken resolve_speaker_palette(std::string_view speaker_name) noexcept;

// Shift-JIS double-byte safe helpers (never splits a 2-byte glyph on control byte values).
[[nodiscard]] constexpr bool is_shift_jis_lead_byte(uint8_t b) noexcept {
    return (b >= 0x81u && b <= 0x9Fu) || (b >= 0xE0u && b <= 0xFCu);
}

[[nodiscard]] constexpr bool is_shift_jis_trail_byte(uint8_t b) noexcept {
    return (b >= 0x40u && b <= 0x7Eu) || (b >= 0x80u && b <= 0xFCu);
}

// Slices a raw Shift-JIS byte stream by single-byte page-break control code (default 0x04)
// without misinterpreting trail bytes inside 2-byte Shift-JIS characters.
[[nodiscard]] std::vector<std::vector<uint8_t>> split_shift_jis_pages(
    std::span<const uint8_t> raw_bytes,
    uint8_t page_break_byte = 0x04u
);

// Stateful multi-page dialogue parser and paginator.
// Tracks the active guest text pointer and exposes ONLY the active page at a time.
class DialoguePaginator {
public:
    DialoguePaginator() = default;

    // Parses a UTF-8 dialogue string containing control tags:
    //   [PAGE] / <04>                -> PageBreak (empty/whitespace-only pages pruned)
    //   [NL] / <01> / <0A> / \n      -> LineBreak
    //   [WAIT] / [WAIT=N] / <05>     -> WaitInput
    //   [SPEAKER=Name]               -> Speaker header & palette persistence across pages
    //   [COLOR=Name|#RRGGBB] / <C1..C4> -> Push active ComicPaletteToken onto color stack
    //   [/COLOR] / </C1..C4> / </C>  -> Pop color stack (restoring enclosing color or DialogueWhite)
    //   <C0>                         -> Reset color stack to DialogueWhite
    void load_script(std::string_view utf8_script, size_t max_cols = 40u);

    // Updates from a live guest text pointer; resets pagination ONLY when pointer or script changes.
    void update_active_pointer(uint32_t guest_text_ptr, std::string_view utf8_script, size_t max_cols = 40u);

    void reset() noexcept;

    [[nodiscard]] bool empty() const noexcept { return pages_.empty(); }
    [[nodiscard]] size_t page_count() const noexcept { return pages_.size(); }
    [[nodiscard]] size_t active_page_index() const noexcept { return active_page_idx_; }
    [[nodiscard]] uint32_t active_guest_pointer() const noexcept { return active_guest_ptr_; }
    [[nodiscard]] bool is_waiting_for_input() const noexcept { return waiting_for_input_; }
    [[nodiscard]] bool is_finished() const noexcept;

    // Returns ONLY the currently active page (never dumps all pages at once).
    [[nodiscard]] const DialoguePage* active_page() const noexcept;

    // Advances state machine on player confirm input (clears WaitInput or steps to next page).
    // Returns true if another page or continuation remains active; false when dialogue completes.
    bool confirm_input() noexcept;
    bool advance_page() noexcept;
    bool seek_page(size_t page_index) noexcept;

    // Computes uniform (scale_x == scale_y) aspect-safe layout for the currently active page,
    // clamping inside portrait side margins and above bottom film sprocket holes across 4:3/16:9/21:9.
    [[nodiscard]] DialoguePageLayout layout_active_page(
        float base_x,
        float base_y,
        const ngc::LocalizationOverlayConfig& cfg,
        ngc::AspectRatioMode aspect_mode,
        size_t max_cols = 40u
    ) const;

private:
    std::vector<DialoguePage> pages_;
    size_t                    active_page_idx_   = 0u;
    uint32_t                  active_guest_ptr_  = 0u;
    std::string               last_script_;
    bool                      waiting_for_input_ = false;
    bool                      finished_          = false;
};

} // namespace vj::l10n

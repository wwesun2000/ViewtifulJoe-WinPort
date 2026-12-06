#pragma once

#include "ngc_game_adapter.hpp"
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace vj::l10n {

// Comic-book palette tokens calibrated to Viewtiful Joe's cel-shaded UI aesthetic.
enum class ComicPaletteToken : uint32_t {
    DialogueWhite = 0xFFFDF8FFu, // Warm comic-paper white
    HeroRed       = 0xE62117FFu, // Joe's signature crimson
    VfxGold       = 0xFFD21EFFu, // VFX meter / highlight gold
    AlertYellow   = 0xFFE94AFFu, // Action callout yellow
    SystemCyan    = 0x4CE8FFFFu, // System / HUD info cyan
    OutlineBlack  = 0x101014FFu, // Deep comic ink black
    ShadowDark    = 0x000000D9u  // 85% alpha drop shadow
};

// DEC-022 Localization Overlay Scope:
// Localization focuses on story dialogue, functional menus (shop/pause/options),
// and system prompts (disc/memcard/progressive scan). Stylized title/logo art fonts
// are tagged StylizedArtSkip and skipped by default so original art remains untouched.
enum class OverlayScope : uint8_t {
    StoryDialogue   = 0u,
    FunctionalMenu  = 1u,
    SystemPrompt    = 2u,
    StylizedArtSkip = 3u
};

[[nodiscard]] inline OverlayScope parse_overlay_scope_name(const std::string& name) noexcept {
    if (name == "StoryDialogue")   return OverlayScope::StoryDialogue;
    if (name == "SystemPrompt")    return OverlayScope::SystemPrompt;
    if (name == "StylizedArtSkip") return OverlayScope::StylizedArtSkip;
    return OverlayScope::FunctionalMenu;
}

[[nodiscard]] inline OverlayScope classify_default_overlay_scope(const std::string& key_or_text) {
    std::string up;
    up.reserve(key_or_text.size());
    bool prev_sp = false;
    for (unsigned char c : key_or_text) {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            if (!up.empty() && !prev_sp) {
                up.push_back(' ');
                prev_sp = true;
            }
        } else {
            up.push_back(static_cast<char>(std::toupper(c)));
            prev_sp = false;
        }
    }
    if (!up.empty() && up.back() == ' ') {
        up.pop_back();
    }

    if (up == "NEW GAME" || up == "LOAD GAME" || up == "OPTION" || up == "OPTIONS" ||
        up == "VIEW MOVIE" || up == "KIDS" || up == "ADULT" || up == "SWEET" ||
        up == "SWEET MODE" || up == "V-RATED" || up == "@-RATED" || up == "ULTRA V-RATED" ||
        up == "CAPCOM" || up == "CAPCOM LOGO" || up == "PRESS START" ||
        up == "TITLE_LOGO" || up == "VIEWTIFUL JOE") {
        return OverlayScope::StylizedArtSkip;
    }
    if (up.rfind("SYS_", 0u) == 0u || up.rfind("DISC_", 0u) == 0u || up.rfind("MEMCARD_", 0u) == 0u) {
        return OverlayScope::SystemPrompt;
    }
    if (up.rfind("DLG_", 0u) == 0u || up.rfind("STORY_", 0u) == 0u || up.rfind("CUTSCENE_", 0u) == 0u) {
        return OverlayScope::StoryDialogue;
    }
    return OverlayScope::FunctionalMenu;
}

struct ComicTextStyle {
    std::wstring font_family      = L"Microsoft YaHei";
    int          pixel_height     = 24;
    int          font_weight      = 800; // FW_EXTRABOLD for comic punch
    bool         italic           = false;
    int          max_width_px     = 540;
    int          max_height_px    = 220;
    int          outline_px       = 2;   // Comic ink outline radius (0..3)
    uint32_t     fill_rgba        = static_cast<uint32_t>(ComicPaletteToken::DialogueWhite);
    uint32_t     outline_rgba     = static_cast<uint32_t>(ComicPaletteToken::OutlineBlack);
    bool         bake_fill_color  = false; // When false, outputs white glyph + optional ink outline for GPU tinting
};

struct RasterizedText {
    int                  width  = 0;
    int                  height = 0;
    std::vector<uint8_t> rgba8; // Straight-alpha RGBA8, row-major top-down
};

struct DialogueLayout {
    float       x      = 0.0f;
    float       y      = 0.0f;
    float       width  = 0.0f;
    float       height = 0.0f;
    float       scale  = 0.74f;
    size_t      lines  = 1u;
    std::string wrapped_text;
};

struct DictionaryEntry {
    std::string       text;
    ComicPaletteToken palette  = ComicPaletteToken::DialogueWhite;
    std::string       page_tag = "04";
    OverlayScope      scope    = OverlayScope::FunctionalMenu;
};

ComicPaletteToken parse_palette_token_name(const std::string& name) noexcept;

// UTF-8 decoding and CJK width / kinsoku helpers
uint32_t    next_utf8_cp(const std::string& s, size_t& io_index, size_t& out_byte_len) noexcept;
size_t      cp_display_cols(uint32_t cp) noexcept;
bool        cp_no_line_start(uint32_t cp) noexcept;
bool        cp_no_line_end(uint32_t cp) noexcept;
size_t      display_cols(const std::string& utf8_line) noexcept;

// Wraps UTF-8 text to at most max_cols half-width columns, obeying CJK kinsoku rules
// and keeping ASCII words intact whenever possible.
std::string wrap_text_kinsoku(const std::string& utf8_text, size_t max_cols);

// Text cleanup and page slicing utilities
std::string trim_ascii(const std::string& s);
std::string strip_hex_control_tags(const std::string& s, const std::string& page_tag = "04");
std::string normalize_lookup_key(const std::string& s);
size_t      count_page_segments(const std::string& raw_with_tags, const std::string& page_tag = "04");
std::string extract_page_segment(const std::string& raw_with_tags, size_t page_idx, const std::string& page_tag = "04");

// Computes safe-box dialogue layout using Card 2 (ngc::LocalizationOverlayConfig)
DialogueLayout layout_dialogue_box(
    float base_x,
    float base_y,
    const std::string& utf8_display,
    const ngc::LocalizationOverlayConfig& cfg,
    size_t max_cols = 44u
);

// Win32 GDI UTF-8 rasterizer with DT_NOPREFIX and optional comic-book ink outline
bool rasterize_utf8_text_rgba8(
    const std::string& utf8_text,
    const ComicTextStyle& style,
    RasterizedText& out_bitmap
);

// External UTF-8 JSON dictionary store (zero hardcoded game strings)
class DictionaryStore {
public:
    bool load_from_json(const std::string& json_path);
    bool load_from_json_string(const std::string& json_content);
    void clear();

    bool            has_id(uint32_t msg_id) const;
    bool            has_text(const std::string& source_text) const;
    std::string     translate_by_id(uint32_t msg_id) const;
    std::string     translate_text(const std::string& source_text) const;
    DictionaryEntry lookup_entry_by_id(uint32_t msg_id) const;
    DictionaryEntry lookup_entry_text(const std::string& source_text) const;

    const std::string& locale() const noexcept { return locale_; }
    size_t id_entry_count() const noexcept { return id_to_entry_.size(); }
    size_t text_entry_count() const noexcept { return exact_to_entry_.size(); }
    bool   empty() const noexcept { return id_to_entry_.empty() && exact_to_entry_.empty(); }

private:
    std::string                                    locale_ = "zh-CN";
    std::unordered_map<uint32_t, DictionaryEntry>  id_to_entry_;
    std::unordered_map<std::string, DictionaryEntry> exact_to_entry_;
    std::unordered_map<std::string, DictionaryEntry> norm_to_entry_;
};

} // namespace vj::l10n

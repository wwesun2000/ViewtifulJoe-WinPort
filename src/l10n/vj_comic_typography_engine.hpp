#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Comic Typography Kerning, Drop-Shadow Scale (1x..6x)
// & Japanese Ruby Furigana Annotation Layout Engine
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct Typo* identifiers to coexist cleanly with vj_l10n.hpp,
// vj_ruby_furigana_stripper.hpp, and vj_comic_font_atlas.hpp.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vj::l10n {

enum class TypoLocale : uint8_t {
    ZhCn = 0u,
    EnUs = 1u,
    JaJp = 2u
};

enum class TypoPaletteToken : uint8_t {
    DialogueWhite = 0u,
    HeroRed       = 1u,
    VfxGold       = 2u,
    AlertYellow   = 3u,
    SystemCyan    = 4u
};

struct TypoPaletteStyle {
    uint32_t fill_rgba    = 0xFFFDF8FFu;
    uint32_t outline_rgba = 0x101014FFu;
    uint32_t shadow_rgba  = 0x000000D9u;
};

struct TypoStrokeShadowMetrics {
    uint32_t scale_factor = 1u;   // clamped 1..6
    float    outline_px   = 1.5f;
    float    shadow_dx_px = 1.5f;
    float    shadow_dy_px = 1.5f;
};

struct TypoLayoutConfig {
    TypoLocale       locale            = TypoLocale::ZhCn;
    TypoPaletteToken palette           = TypoPaletteToken::DialogueWhite;
    uint32_t         efb_scale_factor  = 3u;     // 1..6
    float            base_font_px      = 24.0f;
    float            ruby_scale_ratio  = 0.50f;
    float            ruby_gap_px       = 2.0f;
    bool             enable_cjk_squeeze = true;
    bool             enable_latin_kern  = true;
};

struct TypoPlacedGlyph {
    uint32_t codepoint     = 0u;
    float    x             = 0.0f;
    float    y             = 0.0f;
    float    advance_x     = 0.0f;
    float    font_px       = 24.0f;
    float    kerning_delta = 0.0f;
    bool     is_ruby       = false;
    uint32_t fill_rgba     = 0xFFFDF8FFu;
    uint32_t outline_rgba  = 0x101014FFu;
};

struct TypoLayoutResult {
    std::string                  plain_base_text{};
    std::vector<TypoPlacedGlyph> base_glyphs{};
    std::vector<TypoPlacedGlyph> ruby_glyphs{};
    TypoStrokeShadowMetrics      stroke_metrics{};
    TypoPaletteStyle             palette_style{};
    float                        total_width_px       = 0.0f;
    float                        total_height_px      = 0.0f;
    std::size_t                  cjk_squeeze_count    = 0u;
    std::size_t                  latin_kern_count     = 0u;
    std::size_t                  ruby_segments_found  = 0u;
    std::size_t                  ruby_segments_emitted = 0u;
};

class VjComicTypographyEngine {
public:
    VjComicTypographyEngine() = default;

    [[nodiscard]] static TypoPaletteStyle resolve_palette(TypoPaletteToken token) noexcept;
    [[nodiscard]] static TypoStrokeShadowMetrics compute_stroke_shadow(uint32_t efb_scale_factor) noexcept;

    // Computes kerning adjustment (negative = tighter) for a pair of adjacent codepoints.
    [[nodiscard]] static float compute_pair_kerning(uint32_t prev_cp,
                                                    uint32_t next_cp,
                                                    float font_px,
                                                    bool enable_latin_kern,
                                                    bool enable_cjk_squeeze,
                                                    bool& out_was_cjk_squeeze,
                                                    bool& out_was_latin_kern) noexcept;

    // Lays out UTF-8 comic text containing optional ruby annotations:
    // {base|ruby}, <RUBY=base|ruby>, or ｜base《ruby》.
    // Emits ruby_glyphs above base glyphs ONLY for TypoLocale::JaJp; cleanly strips ruby for ZhCn/EnUs.
    [[nodiscard]] TypoLayoutResult layout_text(std::string_view utf8_input,
                                               const TypoLayoutConfig& cfg) const;

private:
    struct ParsedSegment {
        std::string base_text{};
        std::string ruby_text{};
        bool        has_ruby = false;
    };

    static uint32_t decode_utf8(std::string_view s, std::size_t& idx) noexcept;
    static std::vector<uint32_t> to_codepoints(std::string_view s);
    static std::vector<ParsedSegment> parse_ruby_segments(std::string_view input);
    static float base_advance_for_cp(uint32_t cp, float font_px) noexcept;
    static bool is_cjk_closing_punct(uint32_t cp) noexcept;
    static bool is_cjk_opening_punct(uint32_t cp) noexcept;
};

} // namespace vj::l10n

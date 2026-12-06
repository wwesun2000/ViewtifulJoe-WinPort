#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Wave 7 Comic UTF-8/Shift-JIS GPU Text & Dynamic
// Glyph Atlas Compositor (Vulkan 1.3 + D3D11 2D Ortho HUD Parity)
// Enforces DEC-022 original comic palette, StylizedArtSkip bypass, <04>/[PAGE]
// single-page pagination, nested <C1..C4>/<02:N> color tags, CJK kinsoku
// wrapping, portrait & film-sprocket safe-box clamping, and 3-layer indexed
// GPU quad + RGBA8 atlas dirty-rect emission.
// Standalone C++20 (/std:c++20 /W4 /utf-8 clean), zero Win32 headers.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace vj::l10n {

enum class W7ComicOverlayScope : uint8_t {
    StoryDialogue   = 0u,
    FunctionalMenu  = 1u,
    SystemPrompt    = 2u,
    StylizedArtSkip = 3u // DEC-022: never overwrite comic impact art / logos
};

enum class W7ComicAspectMode : uint8_t {
    Classic43     = 0u,
    Widescreen169 = 1u,
    Ultrawide219  = 2u
};

enum class W7ComicPaletteToken : uint32_t {
    DialogueWhite = 0xFFFDF8FFu,
    HeroRed       = 0xE62117FFu,
    VfxGold       = 0xFFD21EFFu,
    AlertYellow   = 0xFFE94AFFu,
    SystemCyan    = 0x4CE8FFFFu,
    OutlineBlack  = 0x101014FFu,
    ShadowDark    = 0x000000D9u
};

enum class W7ComicQuadLayer : uint8_t {
    DropShadow     = 0u,
    InkOutline     = 1u,
    ForegroundFill = 2u
};

struct W7ComicSafeBox {
    float left   = 32.0f;
    float top    = 24.0f;
    float right  = 608.0f;
    float bottom = 456.0f;
};

struct W7ComicAtlasDirtyRect {
    uint32_t x      = 0u;
    uint32_t y      = 0u;
    uint32_t width  = 0u;
    uint32_t height = 0u;
    uint32_t codepoint = 0u;
};

struct W7ComicGlyphSlot {
    uint32_t codepoint = 0u;
    uint32_t atlas_x   = 0u;
    uint32_t atlas_y   = 0u;
    uint32_t width_px  = 16u;
    uint32_t height_px = 24u;
    float    u0        = 0.0f;
    float    v0        = 0.0f;
    float    u1        = 0.0f;
    float    v1        = 0.0f;
    float    advance_x = 16.0f;
};

struct W7ComicGpuVertex {
    float            pos_x = 0.0f;
    float            pos_y = 0.0f;
    float            ndc_x = 0.0f;
    float            ndc_y = 0.0f;
    float            u     = 0.0f;
    float            v     = 0.0f;
    uint32_t         rgba8 = static_cast<uint32_t>(W7ComicPaletteToken::DialogueWhite);
    W7ComicQuadLayer layer = W7ComicQuadLayer::ForegroundFill;
};

struct W7ComicComposeConfig {
    W7ComicAspectMode   aspect_mode               = W7ComicAspectMode::Widescreen169;
    uint32_t            atlas_width               = 512u;
    uint32_t            atlas_height              = 512u;
    float               base_font_px              = 20.0f;
    float               line_height_px            = 24.0f;
    float               outline_expand_px         = 1.5f;
    float               shadow_dx_px              = 2.0f;
    float               shadow_dy_px              = 2.0f;
    float               portrait_left_reserve_px  = 0.0f;
    float               portrait_right_reserve_px = 0.0f;
    bool                vfx_sprocket_active       = false;
    float               sprocket_band_px          = 48.0f;
    bool                skip_stylized_art         = true; // DEC-022
    bool                emit_drop_shadow          = true;
    bool                emit_ink_outline          = true;
    W7ComicSafeBox      base_safe_box{};
};

struct W7ComicStyledGlyph {
    uint32_t            codepoint = 0u;
    W7ComicPaletteToken palette   = W7ComicPaletteToken::DialogueWhite;
};

struct W7ComicComposeResult {
    bool                          emitted              = false;
    bool                          skipped_stylized_art = false;
    size_t                        active_page_index    = 0u;
    size_t                        total_pages          = 0u;
    size_t                        line_count           = 0u;
    size_t                        kinsoku_adjustments  = 0u;
    W7ComicSafeBox                effective_safe_box{};
    float                         ortho_left           = 0.0f;
    float                         ortho_right          = 640.0f;
    uint32_t                      shadow_quads         = 0u;
    uint32_t                      outline_quads        = 0u;
    uint32_t                      fill_quads           = 0u;
    std::vector<W7ComicGpuVertex> vertices{};
    std::vector<uint32_t>         indices{};
    std::vector<std::string>      wrapped_lines_utf8{};
};

class VjW7ComicGpuTextCompositor {
public:
    explicit VjW7ComicGpuTextCompositor(const W7ComicComposeConfig& cfg = W7ComicComposeConfig{});

    void configure(const W7ComicComposeConfig& cfg);
    void reset_atlas();

    // Pagination control: splits <04> and [PAGE] delimiters without dumping all pages at once
    void set_active_script(std::string_view utf8_script, W7ComicOverlayScope scope = W7ComicOverlayScope::StoryDialogue);
    bool advance_page() noexcept;
    void reset_page() noexcept { active_page_index_ = 0u; }
    [[nodiscard]] size_t current_page_index() const noexcept { return active_page_index_; }
    [[nodiscard]] size_t total_pages() const noexcept { return script_pages_.size(); }
    [[nodiscard]] std::string_view current_page_text() const noexcept;

    // Composes the active page (or a direct single-page string) into 3-layer indexed GPU quads
    [[nodiscard]] W7ComicComposeResult compose_active_page(
        W7ComicPaletteToken default_palette = W7ComicPaletteToken::DialogueWhite
    );

    [[nodiscard]] W7ComicComposeResult compose_text(
        std::string_view utf8_text,
        W7ComicOverlayScope scope,
        W7ComicPaletteToken default_palette = W7ComicPaletteToken::DialogueWhite
    );

    // Dynamic RGBA8 glyph atlas management
    [[nodiscard]] W7ComicGlyphSlot ensure_glyph_cached(uint32_t codepoint);
    [[nodiscard]] std::vector<W7ComicAtlasDirtyRect> consume_dirty_rects();
    [[nodiscard]] const std::vector<uint8_t>& atlas_rgba8() const noexcept { return atlas_rgba8_; }
    [[nodiscard]] size_t cached_glyph_count() const noexcept { return glyph_cache_.size(); }

    // Deterministic static helpers
    [[nodiscard]] static std::vector<std::string> split_pages(std::string_view utf8_script);
    [[nodiscard]] static std::vector<W7ComicStyledGlyph> parse_color_tags(
        std::string_view utf8_page,
        W7ComicPaletteToken default_palette
    );
    [[nodiscard]] static bool is_kinsoku_no_line_start(uint32_t cp) noexcept;
    [[nodiscard]] static bool is_kinsoku_no_line_end(uint32_t cp) noexcept;
    [[nodiscard]] static W7ComicSafeBox compute_effective_safe_box(const W7ComicComposeConfig& cfg) noexcept;
    static void compute_ortho_horizontal(
        W7ComicAspectMode mode,
        float& out_left,
        float& out_right
    ) noexcept;

    [[nodiscard]] const W7ComicComposeConfig& config() const noexcept { return cfg_; }

private:
    static uint32_t decode_utf8(std::string_view s, size_t& idx) noexcept;
    static void encode_utf8(uint32_t cp, std::string& dst);
    static W7ComicPaletteToken palette_for_tag_index(int tag_idx, W7ComicPaletteToken base) noexcept;

    void emit_quad(
        W7ComicComposeResult& res,
        float x0, float y0, float x1, float y1,
        float u0, float v0, float u1, float v1,
        uint32_t rgba8,
        W7ComicQuadLayer layer,
        float ortho_left,
        float ortho_right
    ) const;

    W7ComicComposeConfig                       cfg_{};
    W7ComicOverlayScope                        active_scope_      = W7ComicOverlayScope::StoryDialogue;
    std::vector<std::string>                   script_pages_{};
    size_t                                     active_page_index_ = 0u;

    std::vector<uint8_t>                       atlas_rgba8_{};
    std::unordered_map<uint32_t, W7ComicGlyphSlot> glyph_cache_{};
    std::vector<W7ComicAtlasDirtyRect>         dirty_rects_{};
    uint32_t                                   shelf_x_           = 2u;
    uint32_t                                   shelf_y_           = 2u;
    uint32_t                                   shelf_row_h_       = 0u;
};

} // namespace vj::l10n

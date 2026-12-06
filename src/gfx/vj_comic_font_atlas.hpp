#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <unordered_map>
#include <vector>

namespace vj::gfx {

enum class ComicPaletteToken : uint8_t {
    HeroYellowRed = 0u, // Viewtiful Joe comic yellow -> crimson-orange gradient
    VfxCyanBlue   = 1u, // Slow/Zoom electric cyan -> cobalt gradient
    DangerCrimson = 2u, // Boss/Warning bright red -> deep crimson
    SystemWhite   = 3u, // Crisp dialogue white -> warm ivory
    MenuGold      = 4u  // V-Watch shop gold -> amber
};

struct Rgba8 {
    uint8_t r = 0u;
    uint8_t g = 0u;
    uint8_t b = 0u;
    uint8_t a = 255u;

    bool operator==(const Rgba8&) const noexcept = default;
};

struct ComicPaletteColors {
    Rgba8 fill_top{};
    Rgba8 fill_bottom{};
    Rgba8 outline{};
    Rgba8 shadow{};
};

struct ComicAtlasConfig {
    uint32_t atlas_width    = 1024u; // 1024x1024 or 2048x2048
    uint32_t atlas_height   = 1024u;
    uint32_t gutter_px      = 1u;
    uint32_t outline_px     = 2u;
    int32_t  shadow_dx      = 2;
    int32_t  shadow_dy      = 2;
};

struct GlyphCoverageBitmap {
    uint32_t             width  = 0u;
    uint32_t             height = 0u;
    std::vector<uint8_t> alpha{}; // 0..255 coverage per pixel
};

struct ComicGlyphEntry {
    uint32_t          codepoint    = 0u;
    uint16_t          pixel_height = 0u;
    ComicPaletteToken palette      = ComicPaletteToken::SystemWhite;
    uint32_t          atlas_x      = 0u;
    uint32_t          atlas_y      = 0u;
    uint32_t          width        = 0u;
    uint32_t          height       = 0u;
    float             u0           = 0.0f;
    float             v0           = 0.0f;
    float             u1           = 0.0f;
    float             v1           = 0.0f;
    int32_t           advance_x    = 0;
};

struct ComicAtlasStats {
    uint32_t atlas_width    = 0u;
    uint32_t atlas_height   = 0u;
    size_t   glyph_count    = 0u;
    size_t   shelf_count    = 0u;
    uint64_t used_pixels    = 0u;
    float    occupancy_rate = 0.0f;
    uint64_t dirty_revision = 0u;
};

class VjComicFontAtlas {
public:
    explicit VjComicFontAtlas(ComicAtlasConfig cfg = {});

    void reset();

    [[nodiscard]] static ComicPaletteColors palette_colors(ComicPaletteToken token) noexcept;

    // Cross-platform headless procedural SDF/bitmap fallback glyph rasterizer
    [[nodiscard]] static GlyphCoverageBitmap rasterize_procedural_glyph(uint32_t codepoint, uint16_t pixel_height);

    // Composes a glyph coverage mask into an RGBA8 tile with outline dilation + hard comic drop-shadow
    [[nodiscard]] std::vector<uint8_t> bake_comic_tile(
        const GlyphCoverageBitmap& mask,
        ComicPaletteToken palette,
        uint32_t& out_tile_w,
        uint32_t& out_tile_h
    ) const;

    // Allocates shelf space, bakes RGBA8 pixels into the atlas, and caches UV metrics.
    // If custom_mask is nullptr, uses the headless procedural fallback rasterizer.
    const ComicGlyphEntry* get_or_bake_glyph(
        uint32_t codepoint,
        uint16_t pixel_height,
        ComicPaletteToken palette,
        const GlyphCoverageBitmap* custom_mask = nullptr
    );

    [[nodiscard]] const ComicGlyphEntry* find_glyph(
        uint32_t codepoint,
        uint16_t pixel_height,
        ComicPaletteToken palette
    ) const noexcept;

    [[nodiscard]] Rgba8 sample_atlas_pixel(uint32_t x, uint32_t y) const noexcept;
    [[nodiscard]] std::span<const uint8_t> atlas_rgba8() const noexcept { return pixels_; }
    [[nodiscard]] ComicAtlasStats stats() const noexcept;

private:
    struct Shelf {
        uint32_t y        = 0u;
        uint32_t height   = 0u;
        uint32_t cursor_x = 0u;
    };

    static uint64_t make_glyph_key(uint32_t cp, uint16_t px_h, ComicPaletteToken pal) noexcept;
    bool allocate_shelf_rect(uint32_t w, uint32_t h, uint32_t& out_x, uint32_t& out_y);

    ComicAtlasConfig                             cfg_{};
    std::vector<uint8_t>                         pixels_{};
    std::vector<Shelf>                           shelves_{};
    uint32_t                                     next_shelf_y_   = 0u;
    uint64_t                                     used_pixels_    = 0u;
    uint64_t                                     dirty_revision_ = 0u;
    std::unordered_map<uint64_t, ComicGlyphEntry> glyphs_{};
};

} // namespace vj::gfx

#include "vj_comic_font_atlas.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace vj::gfx {

namespace {

inline uint8_t lerp_u8(uint8_t a, uint8_t b, float t) noexcept {
    const float clamped = std::clamp(t, 0.0f, 1.0f);
    const float val     = static_cast<float>(a) + (static_cast<float>(b) - static_cast<float>(a)) * clamped;
    return static_cast<uint8_t>(std::clamp(std::lround(val), 0L, 255L));
}

inline Rgba8 blend_over(Rgba8 dst, Rgba8 src, uint8_t coverage) noexcept {
    if (coverage == 0u || src.a == 0u) {
        return dst;
    }
    const float sa = (static_cast<float>(src.a) / 255.0f) * (static_cast<float>(coverage) / 255.0f);
    if (sa >= 0.999f) {
        return Rgba8{ src.r, src.g, src.b, 255u };
    }
    const float da    = static_cast<float>(dst.a) / 255.0f;
    const float out_a = sa + da * (1.0f - sa);
    if (out_a <= 1e-6f) {
        return Rgba8{ 0u, 0u, 0u, 0u };
    }
    auto blend_c = [&](uint8_t sc, uint8_t dc) -> uint8_t {
        const float v = (static_cast<float>(sc) * sa + static_cast<float>(dc) * da * (1.0f - sa)) / out_a;
        return static_cast<uint8_t>(std::clamp(std::lround(v), 0L, 255L));
    };
    return Rgba8{
        blend_c(src.r, dst.r),
        blend_c(src.g, dst.g),
        blend_c(src.b, dst.b),
        static_cast<uint8_t>(std::clamp(std::lround(out_a * 255.0f), 0L, 255L))
    };
}

} // namespace

VjComicFontAtlas::VjComicFontAtlas(ComicAtlasConfig cfg)
    : cfg_(cfg) {
    cfg_.atlas_width  = std::max(64u, cfg_.atlas_width);
    cfg_.atlas_height = std::max(64u, cfg_.atlas_height);
    cfg_.outline_px   = std::min(cfg_.outline_px, 8u);
    reset();
}

void VjComicFontAtlas::reset() {
    pixels_.assign(static_cast<size_t>(cfg_.atlas_width) * static_cast<size_t>(cfg_.atlas_height) * 4u, 0u);
    shelves_.clear();
    glyphs_.clear();
    next_shelf_y_   = cfg_.gutter_px;
    used_pixels_    = 0u;
    dirty_revision_ = 0u;
}

ComicPaletteColors VjComicFontAtlas::palette_colors(ComicPaletteToken token) noexcept {
    switch (token) {
        case ComicPaletteToken::HeroYellowRed:
            return ComicPaletteColors{
                Rgba8{ 255u, 238u, 48u, 255u },  // Vivid comic yellow
                Rgba8{ 240u, 64u,  24u, 255u },  // Fiery orange-red
                Rgba8{ 12u,  10u,  14u, 255u },  // Deep ink outline
                Rgba8{ 24u,  12u,  36u, 235u }   // Hard comic drop shadow
            };
        case ComicPaletteToken::VfxCyanBlue:
            return ComicPaletteColors{
                Rgba8{ 120u, 245u, 255u, 255u },
                Rgba8{ 28u,  112u, 248u, 255u },
                Rgba8{ 8u,   16u,  32u,  255u },
                Rgba8{ 10u,  14u,  28u,  230u }
            };
        case ComicPaletteToken::DangerCrimson:
            return ComicPaletteColors{
                Rgba8{ 255u, 96u,  72u,  255u },
                Rgba8{ 176u, 16u,  24u,  255u },
                Rgba8{ 14u,  8u,   10u,  255u },
                Rgba8{ 36u,  8u,   12u,  235u }
            };
        case ComicPaletteToken::SystemWhite:
            return ComicPaletteColors{
                Rgba8{ 255u, 255u, 255u, 255u },
                Rgba8{ 230u, 232u, 240u, 255u },
                Rgba8{ 10u,  10u,  12u,  255u },
                Rgba8{ 20u,  20u,  26u,  220u }
            };
        case ComicPaletteToken::MenuGold:
            return ComicPaletteColors{
                Rgba8{ 255u, 232u, 112u, 255u },
                Rgba8{ 218u, 138u, 20u,  255u },
                Rgba8{ 22u,  14u,  8u,   255u },
                Rgba8{ 32u,  18u,  8u,   230u }
            };
    }
    return palette_colors(ComicPaletteToken::SystemWhite);
}

GlyphCoverageBitmap VjComicFontAtlas::rasterize_procedural_glyph(uint32_t codepoint, uint16_t pixel_height) {
    GlyphCoverageBitmap bmp{};
    const uint32_t h = std::clamp<uint32_t>(pixel_height, 8u, 128u);
    const bool is_cjk = (codepoint >= 0x3000u);
    const uint32_t w = is_cjk ? h : std::max(6u, (h * 5u) / 8u);

    bmp.width  = w;
    bmp.height = h;
    bmp.alpha.assign(static_cast<size_t>(w) * static_cast<size_t>(h), 0u);

    if (codepoint == 0x20u || codepoint == 0x3000u) {
        return bmp; // Space has empty coverage
    }

    // Deterministic procedural SDF glyph stroke pattern unique to codepoint
    const float cx      = static_cast<float>(w) * 0.5f;
    const float cy      = static_cast<float>(h) * 0.5f;
    const float rx      = std::max(2.0f, static_cast<float>(w) * 0.36f);
    const float ry      = std::max(2.0f, static_cast<float>(h) * 0.38f);
    const uint32_t seed = codepoint * 2654435761u;
    const bool has_bar  = (seed & 1u) != 0u;
    const bool has_ring = (seed & 2u) != 0u;

    for (uint32_t y = 0u; y < h; ++y) {
        for (uint32_t x = 0u; x < w; ++x) {
            const float dx = (static_cast<float>(x) + 0.5f - cx) / rx;
            const float dy = (static_cast<float>(y) + 0.5f - cy) / ry;
            const float r  = std::sqrt(dx * dx + dy * dy);

            float cov = 0.0f;
            if (has_ring) {
                const float d_ring = std::abs(r - 0.72f);
                cov = std::max(cov, std::clamp(1.0f - (d_ring - 0.16f) * 4.0f, 0.0f, 1.0f));
            } else {
                const float d_box = std::max(std::abs(dx), std::abs(dy));
                if (d_box <= 0.85f && (std::abs(dx) >= 0.45f || std::abs(dy) >= 0.45f)) {
                    cov = 1.0f;
                }
            }
            if (has_bar && std::abs(dy) <= 0.18f && std::abs(dx) <= 0.82f) {
                cov = 1.0f;
            }
            bmp.alpha[static_cast<size_t>(y) * w + x] = static_cast<uint8_t>(std::lround(cov * 255.0f));
        }
    }
    return bmp;
}

std::vector<uint8_t> VjComicFontAtlas::bake_comic_tile(
    const GlyphCoverageBitmap& mask,
    ComicPaletteToken palette,
    uint32_t& out_tile_w,
    uint32_t& out_tile_h
) const {
    const int32_t pad_l = static_cast<int32_t>(cfg_.outline_px) + std::max(0, -cfg_.shadow_dx);
    const int32_t pad_t = static_cast<int32_t>(cfg_.outline_px) + std::max(0, -cfg_.shadow_dy);
    const int32_t pad_r = static_cast<int32_t>(cfg_.outline_px) + std::max(0, cfg_.shadow_dx);
    const int32_t pad_b = static_cast<int32_t>(cfg_.outline_px) + std::max(0, cfg_.shadow_dy);

    out_tile_w = mask.width + static_cast<uint32_t>(pad_l + pad_r);
    out_tile_h = mask.height + static_cast<uint32_t>(pad_t + pad_b);

    std::vector<uint8_t> rgba(static_cast<size_t>(out_tile_w) * static_cast<size_t>(out_tile_h) * 4u, 0u);
    if (mask.width == 0u || mask.height == 0u || mask.alpha.size() != static_cast<size_t>(mask.width) * mask.height) {
        return rgba;
    }

    const ComicPaletteColors pal = palette_colors(palette);
    const int32_t out_r          = static_cast<int32_t>(cfg_.outline_px);
    const int32_t out_r_sq       = out_r * out_r;

    auto sample_mask = [&](int32_t gx, int32_t gy) noexcept -> uint8_t {
        if (gx < 0 || gy < 0 || gx >= static_cast<int32_t>(mask.width) || gy >= static_cast<int32_t>(mask.height)) {
            return 0u;
        }
        return mask.alpha[static_cast<size_t>(gy) * mask.width + static_cast<size_t>(gx)];
    };

    for (uint32_t ty = 0u; ty < out_tile_h; ++ty) {
        for (uint32_t tx = 0u; tx < out_tile_w; ++tx) {
            const int32_t gx = static_cast<int32_t>(tx) - pad_l;
            const int32_t gy = static_cast<int32_t>(ty) - pad_t;

            // 1. Hard comic drop-shadow (offset silhouette + outline dilation)
            uint8_t shadow_cov = 0u;
            for (int32_t dy = -out_r; dy <= out_r; ++dy) {
                for (int32_t dx = -out_r; dx <= out_r; ++dx) {
                    if (dx * dx + dy * dy <= out_r_sq) {
                        shadow_cov = std::max(shadow_cov, sample_mask(gx - cfg_.shadow_dx + dx, gy - cfg_.shadow_dy + dy));
                    }
                }
            }

            // 2. Outline dilation around glyph silhouette
            uint8_t outline_cov = 0u;
            for (int32_t dy = -out_r; dy <= out_r; ++dy) {
                for (int32_t dx = -out_r; dx <= out_r; ++dx) {
                    if (dx * dx + dy * dy <= out_r_sq) {
                        outline_cov = std::max(outline_cov, sample_mask(gx + dx, gy + dy));
                    }
                }
            }

            // 3. Interior fill with vertical ComicPaletteToken gradient
            const uint8_t fill_cov = sample_mask(gx, gy);
            const float   grad_t   = (mask.height > 1u)
                                         ? std::clamp(static_cast<float>(gy) / static_cast<float>(mask.height - 1u), 0.0f, 1.0f)
                                         : 0.0f;
            const Rgba8 fill_col{
                lerp_u8(pal.fill_top.r, pal.fill_bottom.r, grad_t),
                lerp_u8(pal.fill_top.g, pal.fill_bottom.g, grad_t),
                lerp_u8(pal.fill_top.b, pal.fill_bottom.b, grad_t),
                255u
            };

            Rgba8 px{ 0u, 0u, 0u, 0u };
            px = blend_over(px, pal.shadow, shadow_cov);
            px = blend_over(px, pal.outline, outline_cov);
            px = blend_over(px, fill_col, fill_cov);

            const size_t dst = (static_cast<size_t>(ty) * out_tile_w + tx) * 4u;
            rgba[dst + 0u] = px.r;
            rgba[dst + 1u] = px.g;
            rgba[dst + 2u] = px.b;
            rgba[dst + 3u] = px.a;
        }
    }
    return rgba;
}

uint64_t VjComicFontAtlas::make_glyph_key(uint32_t cp, uint16_t px_h, ComicPaletteToken pal) noexcept {
    return (static_cast<uint64_t>(cp) << 24u) |
           (static_cast<uint64_t>(px_h) << 8u) |
           static_cast<uint64_t>(pal);
}

bool VjComicFontAtlas::allocate_shelf_rect(uint32_t w, uint32_t h, uint32_t& out_x, uint32_t& out_y) {
    const uint32_t padded_w = w + cfg_.gutter_px;
    const uint32_t padded_h = h + cfg_.gutter_px;
    if (padded_w > cfg_.atlas_width || padded_h > cfg_.atlas_height) {
        return false;
    }

    // Best-fit existing shelf with minimal vertical waste
    Shelf* best_shelf = nullptr;
    uint32_t best_waste = 0xFFFFFFFFu;
    for (auto& s : shelves_) {
        if (s.height >= h && (s.cursor_x + padded_w) <= cfg_.atlas_width) {
            const uint32_t waste = s.height - h;
            if (waste < best_waste) {
                best_waste = waste;
                best_shelf = &s;
            }
        }
    }

    if (best_shelf != nullptr) {
        out_x = best_shelf->cursor_x;
        out_y = best_shelf->y;
        best_shelf->cursor_x += padded_w;
        return true;
    }

    // Open a new shelf
    if (next_shelf_y_ + padded_h > cfg_.atlas_height) {
        return false;
    }
    Shelf s{};
    s.y        = next_shelf_y_;
    s.height   = h;
    s.cursor_x = cfg_.gutter_px + padded_w;
    if (s.cursor_x > cfg_.atlas_width) {
        return false;
    }
    out_x = cfg_.gutter_px;
    out_y = s.y;
    next_shelf_y_ += padded_h;
    shelves_.push_back(s);
    return true;
}

const ComicGlyphEntry* VjComicFontAtlas::get_or_bake_glyph(
    uint32_t codepoint,
    uint16_t pixel_height,
    ComicPaletteToken palette,
    const GlyphCoverageBitmap* custom_mask
) {
    const uint64_t key = make_glyph_key(codepoint, pixel_height, palette);
    const auto it = glyphs_.find(key);
    if (it != glyphs_.end()) {
        return &it->second;
    }

    GlyphCoverageBitmap fallback{};
    const GlyphCoverageBitmap& src_mask = (custom_mask != nullptr)
                                              ? *custom_mask
                                              : (fallback = rasterize_procedural_glyph(codepoint, pixel_height));

    uint32_t tile_w = 0u;
    uint32_t tile_h = 0u;
    const auto tile_rgba = bake_comic_tile(src_mask, palette, tile_w, tile_h);

    uint32_t ax = 0u;
    uint32_t ay = 0u;
    if (!allocate_shelf_rect(tile_w, tile_h, ax, ay)) {
        return nullptr;
    }

    for (uint32_t row = 0u; row < tile_h; ++row) {
        const size_t dst_off = (static_cast<size_t>(ay + row) * cfg_.atlas_width + ax) * 4u;
        const size_t src_off = static_cast<size_t>(row) * tile_w * 4u;
        std::memcpy(&pixels_[dst_off], &tile_rgba[src_off], static_cast<size_t>(tile_w) * 4u);
    }

    ComicGlyphEntry entry{};
    entry.codepoint    = codepoint;
    entry.pixel_height = pixel_height;
    entry.palette      = palette;
    entry.atlas_x      = ax;
    entry.atlas_y      = ay;
    entry.width        = tile_w;
    entry.height       = tile_h;
    entry.u0           = static_cast<float>(ax) / static_cast<float>(cfg_.atlas_width);
    entry.v0           = static_cast<float>(ay) / static_cast<float>(cfg_.atlas_height);
    entry.u1           = static_cast<float>(ax + tile_w) / static_cast<float>(cfg_.atlas_width);
    entry.v1           = static_cast<float>(ay + tile_h) / static_cast<float>(cfg_.atlas_height);
    entry.advance_x    = static_cast<int32_t>(src_mask.width) + 2;

    used_pixels_ += static_cast<uint64_t>(tile_w) * static_cast<uint64_t>(tile_h);
    ++dirty_revision_;
    auto [ins, ok] = glyphs_.emplace(key, entry);
    (void)ok;
    return &ins->second;
}

const ComicGlyphEntry* VjComicFontAtlas::find_glyph(
    uint32_t codepoint,
    uint16_t pixel_height,
    ComicPaletteToken palette
) const noexcept {
    const auto it = glyphs_.find(make_glyph_key(codepoint, pixel_height, palette));
    return (it == glyphs_.end()) ? nullptr : &it->second;
}

Rgba8 VjComicFontAtlas::sample_atlas_pixel(uint32_t x, uint32_t y) const noexcept {
    if (x >= cfg_.atlas_width || y >= cfg_.atlas_height) {
        return Rgba8{ 0u, 0u, 0u, 0u };
    }
    const size_t off = (static_cast<size_t>(y) * cfg_.atlas_width + x) * 4u;
    return Rgba8{ pixels_[off], pixels_[off + 1u], pixels_[off + 2u], pixels_[off + 3u] };
}

ComicAtlasStats VjComicFontAtlas::stats() const noexcept {
    const uint64_t total = static_cast<uint64_t>(cfg_.atlas_width) * static_cast<uint64_t>(cfg_.atlas_height);
    return ComicAtlasStats{
        cfg_.atlas_width,
        cfg_.atlas_height,
        glyphs_.size(),
        shelves_.size(),
        used_pixels_,
        (total > 0u) ? (static_cast<float>(used_pixels_) / static_cast<float>(total)) : 0.0f,
        dirty_revision_
    };
}

} // namespace vj::gfx

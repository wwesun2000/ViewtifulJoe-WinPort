#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Unified HD Assets & Comic Font Atlas Hot-Reload Bridge
// Coordinates Dolphin HD Texture Pack Directory Scanning, Bounded LRU Cache,
// VjComicFontAtlas Glyph Baking with Exact ComicPaletteToken Colors, and
// RuntimeConfig Synchronization.
// Standalone C++20, zero <windows.h> dependency.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <span>
#include <string_view>
#include <vector>

#include "vj_comic_font_atlas.hpp"
#include "vj_config.hpp"
#include "vj_hd_texture_pack.hpp"

namespace vj::gfx {

struct HdAssetsBridgeConfig {
    std::filesystem::path hd_pack_root{};
    size_t                texture_cache_budget_bytes = 64u * 1024u * 1024u;
    ComicAtlasConfig      font_atlas_cfg{};
    bool                  enable_hd_textures         = true;
    bool                  enable_hd_chinese_font     = true;
};

using HdTextureDecodeFn = std::function<bool(const HdPackIndexEntry& entry, HdTextureSurface& out_surface)>;

struct HdTextureLookupResult {
    bool                    found_in_pack        = false;
    bool                    cache_hit            = false;
    bool                    decoded_now          = false;
    bool                    fallback_to_original = true;
    uint64_t                lookup_key           = 0ull;
    const HdTextureSurface* surface              = nullptr;
};

struct HdAssetsReloadReport {
    HdPackScanReport scan{};
    bool             cleared_texture_cache = false;
    bool             reset_font_atlas      = false;
    uint64_t         reload_generation     = 0ull;
};

struct HdAssetsBridgeStats {
    size_t              indexed_hd_textures     = 0u;
    HdTextureCacheStats texture_cache{};
    ComicAtlasStats     font_atlas{};
    uint64_t            reload_generation       = 0ull;
    uint64_t            fallback_count          = 0ull;
    bool                hd_textures_enabled     = true;
    bool                hd_chinese_font_enabled = true;
};

class VjHdAssetsBridge {
public:
    explicit VjHdAssetsBridge(const HdAssetsBridgeConfig& cfg = HdAssetsBridgeConfig{});
    ~VjHdAssetsBridge() = default;

    VjHdAssetsBridge(const VjHdAssetsBridge&) = delete;
    VjHdAssetsBridge& operator=(const VjHdAssetsBridge&) = delete;

    // Registers an optional host PNG/DDS decoder callback for matched HD texture pack files.
    void set_texture_decoder(HdTextureDecodeFn decoder);

    // Synchronizes font/asset toggles from RuntimeConfig.
    void apply_runtime_config(const vj::RuntimeConfig& rt_cfg) noexcept;

    // Scans a Dolphin-style HD texture pack directory and optionally clears the LRU cache.
    HdAssetsReloadReport reload_hd_pack(
        const std::filesystem::path& root_dir,
        bool clear_cache = true
    );

    // Hot-reloads the currently configured HD texture pack directory and optionally resets the font atlas.
    HdAssetsReloadReport hot_reload(bool reset_font_atlas = false);

    // Clears pack index, LRU texture cache, font atlas, and fallback counters.
    void reset();

    void set_hd_textures_enabled(bool enabled) noexcept { enable_hd_textures_ = enabled; }
    void set_hd_chinese_font_enabled(bool enabled) noexcept { enable_hd_chinese_font_ = enabled; }

    // Fingerprints a GameCube texture and resolves a cached or decoded HD replacement.
    // Falls back cleanly (surface == nullptr, fallback_to_original == true) when absent or disabled.
    [[nodiscard]] HdTextureLookupResult resolve_gc_texture(
        uint32_t width,
        uint32_t height,
        uint8_t gx_format,
        std::span<const uint8_t> tex_bytes,
        std::span<const uint8_t> tlut_bytes = {}
    );

    [[nodiscard]] HdTextureLookupResult resolve_fingerprint(const GcTextureFingerprint& fp);

    // Directly inserts a pre-decoded RGBA8 surface into the bounded LRU cache.
    bool cache_decoded_surface(HdTextureSurface surface);

    // Allocates shelf UV space and bakes a single comic glyph with exact ComicPaletteToken colors.
    const ComicGlyphEntry* get_or_bake_glyph(
        uint32_t codepoint,
        uint16_t pixel_height,
        ComicPaletteToken palette,
        const GlyphCoverageBitmap* custom_mask = nullptr
    );

    // Decodes a UTF-8 string into Unicode codepoints and bakes all glyphs into the comic font atlas.
    [[nodiscard]] std::vector<const ComicGlyphEntry*> bake_utf8_string(
        std::string_view utf8_text,
        uint16_t pixel_height,
        ComicPaletteToken palette
    );

    [[nodiscard]] static ComicPaletteColors palette_colors(ComicPaletteToken token) noexcept {
        return VjComicFontAtlas::palette_colors(token);
    }

    [[nodiscard]] HdAssetsBridgeStats stats() const noexcept;

    [[nodiscard]] const VjHdTexturePack& texture_pack() const noexcept { return pack_; }
    [[nodiscard]] VjHdTexturePack& texture_pack() noexcept { return pack_; }

    [[nodiscard]] const VjHdTextureCache& texture_cache() const noexcept { return cache_; }
    [[nodiscard]] VjHdTextureCache& texture_cache() noexcept { return cache_; }

    [[nodiscard]] const VjComicFontAtlas& font_atlas() const noexcept { return atlas_; }
    [[nodiscard]] VjComicFontAtlas& font_atlas() noexcept { return atlas_; }

private:
    static std::vector<uint32_t> decode_utf8_codepoints(std::string_view utf8_text);

    std::filesystem::path hd_pack_root_{};
    VjHdTexturePack       pack_{};
    VjHdTextureCache      cache_;
    VjComicFontAtlas      atlas_;
    HdTextureDecodeFn     decoder_{};

    bool     enable_hd_textures_     = true;
    bool     enable_hd_chinese_font_ = true;
    uint64_t reload_generation_      = 0ull;
    uint64_t fallback_count_         = 0ull;
};

} // namespace vj::gfx

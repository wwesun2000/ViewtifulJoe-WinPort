// ============================================================================
// Viewtiful Joe WinPort — Headless Unit Tests for VjHdAssetsBridge
// ============================================================================

#include "gfx/vj_hd_assets_bridge.hpp"

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <system_error>
#include <vector>

namespace {

int g_failures = 0;

void check_impl(bool condition, const char* expr, int line) {
    if (!condition) {
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
        ++g_failures;
    }
}

#define VJ_CHECK(expr) check_impl((expr), #expr, __LINE__)

using vj::RuntimeConfig;
using vj::gfx::ComicGlyphEntry;
using vj::gfx::ComicPaletteColors;
using vj::gfx::ComicPaletteToken;
using vj::gfx::DolphinTexNameInfo;
using vj::gfx::GcTextureFingerprint;
using vj::gfx::HdAssetsBridgeConfig;
using vj::gfx::HdAssetsBridgeStats;
using vj::gfx::HdAssetsReloadReport;
using vj::gfx::HdPackIndexEntry;
using vj::gfx::HdTextureLookupResult;
using vj::gfx::HdTextureSurface;
using vj::gfx::VjHdAssetsBridge;
using vj::gfx::VjHdTexturePack;

void test_hd_pack_scan_and_lru_eviction() {
    const std::filesystem::path tmp_dir =
        std::filesystem::temp_directory_path() / "vj_hd_assets_bridge_test_pack";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir, ec);
    VJ_CHECK(!ec);

    // Create 3 synthetic dummy files with valid Dolphin naming (zero copyrighted assets)
    std::vector<GcTextureFingerprint> fps;
    for (uint64_t i = 1ull; i <= 3ull; ++i) {
        DolphinTexNameInfo info{};
        info.valid = true;
        info.width = 64u;
        info.height = 64u;
        info.tex_hash = 0x1000000000000000ull + i;
        info.gx_format = 14u;
        info.extension = "png";

        const std::string fname = VjHdTexturePack::format_dolphin_filename(info);
        const std::filesystem::path fpath = tmp_dir / fname;
        {
            std::ofstream out(fpath, std::ios::binary | std::ios::trunc);
            VJ_CHECK(out.is_open());
            out << "SYNTHETIC_TEST_PLACEHOLDER";
            out.close();
        }

        GcTextureFingerprint fp{};
        fp.width = info.width;
        fp.height = info.height;
        fp.gx_format = info.gx_format;
        fp.tex_hash = info.tex_hash;
        fps.push_back(fp);
    }

    // Tight LRU cache budget: fits exactly 2 surfaces of 4096 bytes each (8192 bytes)
    HdAssetsBridgeConfig cfg{};
    cfg.texture_cache_budget_bytes = 8192u;
    VjHdAssetsBridge bridge(cfg);

    bridge.set_texture_decoder([](const HdPackIndexEntry&, HdTextureSurface& out_surface) -> bool {
        out_surface.width = 32u;
        out_surface.height = 32u;
        out_surface.rgba8.assign(32u * 32u * 4u, uint8_t{0xCCu}); // 4096 bytes
        return true;
    });

    const HdAssetsReloadReport rep = bridge.reload_hd_pack(tmp_dir, true);
    VJ_CHECK(rep.scan.ok);
    VJ_CHECK(rep.scan.indexed_count == 3u);
    VJ_CHECK(rep.reload_generation == 1ull);

    // Resolve #1 -> decode & cache
    const HdTextureLookupResult r1 = bridge.resolve_fingerprint(fps[0]);
    VJ_CHECK(r1.found_in_pack && r1.decoded_now && !r1.fallback_to_original && r1.surface != nullptr);

    // Resolve #2 -> decode & cache (cache now full at 8192B)
    const HdTextureLookupResult r2 = bridge.resolve_fingerprint(fps[1]);
    VJ_CHECK(r2.found_in_pack && r2.decoded_now && !r2.fallback_to_original);

    // Touch #1 again -> cache hit (so #2 becomes LRU victim)
    const HdTextureLookupResult r1_hit = bridge.resolve_fingerprint(fps[0]);
    VJ_CHECK(r1_hit.cache_hit && !r1_hit.decoded_now && r1_hit.surface != nullptr);

    // Resolve #3 -> triggers eviction of #2
    const HdTextureLookupResult r3 = bridge.resolve_fingerprint(fps[2]);
    VJ_CHECK(r3.found_in_pack && r3.decoded_now && !r3.fallback_to_original);

    const HdAssetsBridgeStats st = bridge.stats();
    VJ_CHECK(st.indexed_hd_textures == 3u);
    VJ_CHECK(st.texture_cache.used_bytes <= 8192u);
    VJ_CHECK(st.texture_cache.evictions >= 1ull);
    VJ_CHECK(st.texture_cache.hits >= 1ull);

    std::filesystem::remove_all(tmp_dir, ec);
    VJ_CHECK(!ec);
}

void test_comic_font_atlas_uv_allocation_and_palettes() {
    VjHdAssetsBridge bridge{};

    const ComicPaletteColors hero = VjHdAssetsBridge::palette_colors(ComicPaletteToken::HeroYellowRed);
    VJ_CHECK(hero.fill_top.a > 0u);
    VJ_CHECK(hero.outline.a > 0u);

    const std::vector<const ComicGlyphEntry*> glyphs =
        bridge.bake_utf8_string("Henshin! \xE5\x8F\x98\xE8\xBA\xAB!", 24u, ComicPaletteToken::HeroYellowRed);
    VJ_CHECK(glyphs.size() == 12u);

    for (const ComicGlyphEntry* g : glyphs) {
        VJ_CHECK(g != nullptr);
        VJ_CHECK(g->palette == ComicPaletteToken::HeroYellowRed);
        VJ_CHECK(g->width > 0u && g->height > 0u);
        VJ_CHECK(g->u0 >= 0.0f && g->u1 <= 1.0f && g->u0 < g->u1);
        VJ_CHECK(g->v0 >= 0.0f && g->v1 <= 1.0f && g->v0 < g->v1);
    }

    const ComicGlyphEntry* cyan_glyph =
        bridge.get_or_bake_glyph(static_cast<uint32_t>('V'), 32u, ComicPaletteToken::VfxCyanBlue);
    VJ_CHECK(cyan_glyph != nullptr);
    VJ_CHECK(cyan_glyph->palette == ComicPaletteToken::VfxCyanBlue);
}

void test_zero_copyright_clean_fallback_and_hot_reload() {
    VjHdAssetsBridge bridge{};

    const std::vector<uint8_t> raw_tex(64u, uint8_t{0x33u});
    const HdTextureLookupResult miss = bridge.resolve_gc_texture(8u, 8u, 14u, raw_tex);
    VJ_CHECK(!miss.found_in_pack);
    VJ_CHECK(miss.fallback_to_original);
    VJ_CHECK(miss.surface == nullptr);

    RuntimeConfig rt{};
    rt.enable_hd_chinese_font = false;
    bridge.apply_runtime_config(rt);
    VJ_CHECK(!bridge.stats().hd_chinese_font_enabled);
    VJ_CHECK(bridge.stats().fallback_count >= 1ull);

    const HdAssetsReloadReport hr = bridge.hot_reload(true);
    VJ_CHECK(hr.cleared_texture_cache);
    VJ_CHECK(hr.reset_font_atlas);
    VJ_CHECK(hr.reload_generation == 1ull);
}

} // namespace

int main() {
    test_hd_pack_scan_and_lru_eviction();
    test_comic_font_atlas_uv_allocation_and_palettes();
    test_zero_copyright_clean_fallback_and_hot_reload();

    if (g_failures != 0) {
        std::cerr << "test_hd_assets_bridge FAILED with " << g_failures << " failure(s).\n";
        return EXIT_FAILURE;
    }

    std::cout << "test_hd_assets_bridge PASSED (all 3 test suites).\n";
    return EXIT_SUCCESS;
}

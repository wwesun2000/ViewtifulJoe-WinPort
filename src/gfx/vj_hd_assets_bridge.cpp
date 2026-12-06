#include "vj_hd_assets_bridge.hpp"

#include <utility>

namespace vj::gfx {

VjHdAssetsBridge::VjHdAssetsBridge(const HdAssetsBridgeConfig& cfg)
    : hd_pack_root_(cfg.hd_pack_root),
      cache_(cfg.texture_cache_budget_bytes == 0u ? (16u * 1024u * 1024u) : cfg.texture_cache_budget_bytes),
      atlas_(cfg.font_atlas_cfg),
      enable_hd_textures_(cfg.enable_hd_textures),
      enable_hd_chinese_font_(cfg.enable_hd_chinese_font) {
    if (!hd_pack_root_.empty()) {
        (void)reload_hd_pack(hd_pack_root_, false);
    }
}

void VjHdAssetsBridge::set_texture_decoder(HdTextureDecodeFn decoder) {
    decoder_ = std::move(decoder);
}

void VjHdAssetsBridge::apply_runtime_config(const vj::RuntimeConfig& rt_cfg) noexcept {
    enable_hd_chinese_font_ = rt_cfg.enable_hd_chinese_font;
}

HdAssetsReloadReport VjHdAssetsBridge::reload_hd_pack(
    const std::filesystem::path& root_dir,
    bool clear_cache
) {
    hd_pack_root_ = root_dir;
    HdAssetsReloadReport rep{};
    if (clear_cache) {
        cache_.clear();
        rep.cleared_texture_cache = true;
    }
    pack_.clear_index();
    if (!hd_pack_root_.empty()) {
        rep.scan = pack_.scan_directory(hd_pack_root_);
    }
    ++reload_generation_;
    rep.reload_generation = reload_generation_;
    return rep;
}

HdAssetsReloadReport VjHdAssetsBridge::hot_reload(bool reset_font_atlas) {
    HdAssetsReloadReport rep = reload_hd_pack(hd_pack_root_, true);
    if (reset_font_atlas) {
        atlas_.reset();
        rep.reset_font_atlas = true;
    }
    return rep;
}

void VjHdAssetsBridge::reset() {
    pack_.clear_index();
    cache_.clear();
    atlas_.reset();
    reload_generation_ = 0ull;
    fallback_count_ = 0ull;
}

HdTextureLookupResult VjHdAssetsBridge::resolve_gc_texture(
    uint32_t width,
    uint32_t height,
    uint8_t gx_format,
    std::span<const uint8_t> tex_bytes,
    std::span<const uint8_t> tlut_bytes
) {
    const GcTextureFingerprint fp = VjHdTexturePack::fingerprint_gc_texture(
        width,
        height,
        gx_format,
        tex_bytes,
        tlut_bytes
    );
    return resolve_fingerprint(fp);
}

HdTextureLookupResult VjHdAssetsBridge::resolve_fingerprint(const GcTextureFingerprint& fp) {
    HdTextureLookupResult res{};
    res.lookup_key = fp.lookup_key();

    if (!enable_hd_textures_) {
        ++fallback_count_;
        return res;
    }

    const HdPackIndexEntry* entry = pack_.find_replacement(fp);
    if (entry == nullptr) {
        ++fallback_count_;
        return res;
    }
    res.found_in_pack = true;

    if (const HdTextureSurface* cached = cache_.get(res.lookup_key); cached != nullptr) {
        res.cache_hit = true;
        res.fallback_to_original = false;
        res.surface = cached;
        return res;
    }

    if (!decoder_) {
        ++fallback_count_;
        return res;
    }

    HdTextureSurface decoded{};
    decoded.lookup_key = res.lookup_key;
    if (!decoder_(*entry, decoded) || decoded.rgba8.empty()) {
        ++fallback_count_;
        return res;
    }
    decoded.lookup_key = res.lookup_key;

    if (!cache_.put(std::move(decoded))) {
        ++fallback_count_;
        return res;
    }

    const HdTextureSurface* inserted = cache_.get(res.lookup_key);
    if (inserted == nullptr) {
        ++fallback_count_;
        return res;
    }

    res.decoded_now = true;
    res.fallback_to_original = false;
    res.surface = inserted;
    return res;
}

bool VjHdAssetsBridge::cache_decoded_surface(HdTextureSurface surface) {
    return cache_.put(std::move(surface));
}

const ComicGlyphEntry* VjHdAssetsBridge::get_or_bake_glyph(
    uint32_t codepoint,
    uint16_t pixel_height,
    ComicPaletteToken palette,
    const GlyphCoverageBitmap* custom_mask
) {
    return atlas_.get_or_bake_glyph(codepoint, pixel_height, palette, custom_mask);
}

std::vector<uint32_t> VjHdAssetsBridge::decode_utf8_codepoints(std::string_view utf8_text) {
    std::vector<uint32_t> cps;
    cps.reserve(utf8_text.size());
    size_t i = 0u;
    const size_t n = utf8_text.size();
    while (i < n) {
        const uint8_t b0 = static_cast<uint8_t>(utf8_text[i]);
        if (b0 < 0x80u) {
            cps.push_back(b0);
            ++i;
        } else if ((b0 & 0xE0u) == 0xC0u && i + 1u < n) {
            const uint8_t b1 = static_cast<uint8_t>(utf8_text[i + 1u]);
            const uint32_t cp = ((static_cast<uint32_t>(b0 & 0x1Fu)) << 6u) |
                                static_cast<uint32_t>(b1 & 0x3Fu);
            cps.push_back(cp);
            i += 2u;
        } else if ((b0 & 0xF0u) == 0xE0u && i + 2u < n) {
            const uint8_t b1 = static_cast<uint8_t>(utf8_text[i + 1u]);
            const uint8_t b2 = static_cast<uint8_t>(utf8_text[i + 2u]);
            const uint32_t cp = ((static_cast<uint32_t>(b0 & 0x0Fu)) << 12u) |
                                ((static_cast<uint32_t>(b1 & 0x3Fu)) << 6u) |
                                static_cast<uint32_t>(b2 & 0x3Fu);
            cps.push_back(cp);
            i += 3u;
        } else if ((b0 & 0xF8u) == 0xF0u && i + 3u < n) {
            const uint8_t b1 = static_cast<uint8_t>(utf8_text[i + 1u]);
            const uint8_t b2 = static_cast<uint8_t>(utf8_text[i + 2u]);
            const uint8_t b3 = static_cast<uint8_t>(utf8_text[i + 3u]);
            const uint32_t cp = ((static_cast<uint32_t>(b0 & 0x07u)) << 18u) |
                                ((static_cast<uint32_t>(b1 & 0x3Fu)) << 12u) |
                                ((static_cast<uint32_t>(b2 & 0x3Fu)) << 6u) |
                                static_cast<uint32_t>(b3 & 0x3Fu);
            cps.push_back(cp);
            i += 4u;
        } else {
            cps.push_back(0xFFFDu);
            ++i;
        }
    }
    return cps;
}

std::vector<const ComicGlyphEntry*> VjHdAssetsBridge::bake_utf8_string(
    std::string_view utf8_text,
    uint16_t pixel_height,
    ComicPaletteToken palette
) {
    const std::vector<uint32_t> cps = decode_utf8_codepoints(utf8_text);
    std::vector<const ComicGlyphEntry*> out;
    out.reserve(cps.size());
    for (uint32_t cp : cps) {
        const ComicGlyphEntry* entry = atlas_.get_or_bake_glyph(cp, pixel_height, palette, nullptr);
        if (entry != nullptr) {
            out.push_back(entry);
        }
    }
    return out;
}

HdAssetsBridgeStats VjHdAssetsBridge::stats() const noexcept {
    HdAssetsBridgeStats st{};
    st.indexed_hd_textures = pack_.indexed_count();
    st.texture_cache = cache_.stats();
    st.font_atlas = atlas_.stats();
    st.reload_generation = reload_generation_;
    st.fallback_count = fallback_count_;
    st.hd_textures_enabled = enable_hd_textures_;
    st.hd_chinese_font_enabled = enable_hd_chinese_font_;
    return st;
}

} // namespace vj::gfx

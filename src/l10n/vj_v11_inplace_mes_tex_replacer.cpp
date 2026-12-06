#include "vj_v11_inplace_mes_tex_replacer.hpp"

#include <algorithm>
#include <cctype>

namespace vj {

VjV11InplaceMesTexReplacer::VjV11InplaceMesTexReplacer(
    size_t max_entries, size_t max_bytes, size_t max_unmapped_ring)
    : max_entries_(std::max<size_t>(1u, max_entries)),
      max_bytes_(std::max<size_t>(4096u, max_bytes)),
      max_unmapped_ring_(std::max<size_t>(1u, max_unmapped_ring)) {}

bool VjV11InplaceMesTexReplacer::is_forbidden_hex_fallback(const std::string& text) noexcept {
    if (text.empty()) {
        return true;
    }
    if (text.size() >= 2u && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
        return true;
    }
    if (text.rfind("sprite:0x", 0u) == 0u || text.rfind("sprite:0X", 0u) == 0u) {
        return true;
    }
    return false;
}

bool VjV11InplaceMesTexReplacer::register_spec(const VjV11LocalizedTextureSpec& spec) {
    if (spec.content_hash == 0ull || is_forbidden_hex_fallback(spec.translated_utf8)) {
        ++stats_.invalid_hex_key_rejections;
        return false;
    }
    specs_[spec.content_hash] = spec;
    return true;
}

bool VjV11InplaceMesTexReplacer::builtin_transparent_comic_rasterize(
    const VjV11LocalizedTextureSpec& spec, uint32_t tex_w, uint32_t tex_h, std::vector<uint8_t>& out_rgba8) {
    if (tex_w == 0u || tex_h == 0u) {
        return false;
    }
    const size_t total_bytes = static_cast<size_t>(tex_w) * static_cast<size_t>(tex_h) * 4u;
    // Strictly transparent background (alpha = 0) so zero dark overlay plaque ever appears
    out_rgba8.assign(total_bytes, 0u);

    const uint32_t x0 = std::min(spec.pad_x, tex_w / 2u);
    const uint32_t y0 = std::min(spec.pad_y, tex_h / 2u);
    const uint32_t x1 = (tex_w > x0) ? (tex_w - x0) : tex_w;
    const uint32_t y1 = (tex_h > y0) ? (tex_h - y0) : tex_h;
    if (x1 <= x0 || y1 <= y0) {
        return true;
    }

    const uint8_t fr = static_cast<uint8_t>((spec.fill_rgba >> 24u) & 0xFFu);
    const uint8_t fg = static_cast<uint8_t>((spec.fill_rgba >> 16u) & 0xFFu);
    const uint8_t fb = static_cast<uint8_t>((spec.fill_rgba >> 8u) & 0xFFu);
    const uint8_t fa = static_cast<uint8_t>(spec.fill_rgba & 0xFFu);

    const uint8_t or_ = static_cast<uint8_t>((spec.outline_rgba >> 24u) & 0xFFu);
    const uint8_t og = static_cast<uint8_t>((spec.outline_rgba >> 16u) & 0xFFu);
    const uint8_t ob = static_cast<uint8_t>((spec.outline_rgba >> 8u) & 0xFFu);
    const uint8_t oa = static_cast<uint8_t>(spec.outline_rgba & 0xFFu);

    // Deterministic comic ink-outlined glyph bars proportional to UTF-8 text length
    const uint32_t band_h = std::max<uint32_t>(2u, (y1 - y0) / 2u);
    const uint32_t by0 = y0 + ((y1 - y0) - band_h) / 2u;
    const uint32_t by1 = by0 + band_h;
    const uint32_t outline = std::min<uint32_t>(spec.ink_outline_px, 2u);

    for (uint32_t y = by0; y < by1; ++y) {
        for (uint32_t x = x0; x < x1; ++x) {
            const bool is_border = (x < x0 + outline) || (x + outline >= x1) || (y < by0 + outline) || (y + outline >= by1);
            const size_t off = (static_cast<size_t>(y) * tex_w + x) * 4u;
            if (is_border) {
                out_rgba8[off + 0u] = or_;
                out_rgba8[off + 1u] = og;
                out_rgba8[off + 2u] = ob;
                out_rgba8[off + 3u] = oa;
            } else {
                out_rgba8[off + 0u] = fr;
                out_rgba8[off + 1u] = fg;
                out_rgba8[off + 2u] = fb;
                out_rgba8[off + 3u] = fa;
            }
        }
    }
    return true;
}

void VjV11InplaceMesTexReplacer::evict_if_needed(size_t incoming_bytes) noexcept {
    while (!lru_list_.empty() &&
           (lru_list_.size() >= max_entries_ || (current_bytes_ + incoming_bytes) > max_bytes_)) {
        const auto& back = lru_list_.back();
        current_bytes_ -= back.rgba8.size();
        lru_map_.erase(back.key);
        lru_list_.pop_back();
        ++stats_.lru_evictions;
    }
}

bool VjV11InplaceMesTexReplacer::try_replace_texture(
    uint64_t content_hash,
    uint32_t tex_w,
    uint32_t tex_h,
    uint32_t gx_format,
    std::vector<uint8_t>& out_rgba8) {
    if (content_hash == 0ull || tex_w == 0u || tex_h == 0u) {
        return false;
    }
    const auto spec_it = specs_.find(content_hash);
    if (spec_it == specs_.end()) {
        ++stats_.spec_misses;
        record_unmapped_candidate(content_hash, tex_w, tex_h, gx_format);
        return false;
    }

    const CacheKey key{content_hash, tex_w, tex_h};
    const auto map_it = lru_map_.find(key);
    if (map_it != lru_map_.end()) {
        lru_list_.splice(lru_list_.begin(), lru_list_, map_it->second);
        out_rgba8 = map_it->second->rgba8;
        ++stats_.cache_hits;
        return true;
    }

    ++stats_.cache_misses;
    std::vector<uint8_t> rendered;
    const bool ok = rasterizer_
        ? rasterizer_(spec_it->second, tex_w, tex_h, rendered)
        : builtin_transparent_comic_rasterize(spec_it->second, tex_w, tex_h, rendered);
    const size_t expected_bytes = static_cast<size_t>(tex_w) * static_cast<size_t>(tex_h) * 4u;
    if (!ok || rendered.size() != expected_bytes) {
        return false;
    }

    evict_if_needed(rendered.size());
    lru_list_.push_front(CacheNode{key, rendered});
    lru_map_[key] = lru_list_.begin();
    current_bytes_ += rendered.size();
    out_rgba8 = std::move(rendered);
    return true;
}

void VjV11InplaceMesTexReplacer::record_unmapped_candidate(
    uint64_t content_hash, uint32_t width, uint32_t height, uint32_t gx_format) {
    for (auto& c : unmapped_ring_) {
        if (c.content_hash == content_hash && c.width == width && c.height == height && c.gx_format == gx_format) {
            ++c.seen_count;
            return;
        }
    }
    if (unmapped_ring_.size() >= max_unmapped_ring_) {
        unmapped_ring_.pop_front();
    }
    unmapped_ring_.push_back(VjV11UnmappedCandidate{content_hash, width, height, gx_format, 1u});
}

std::vector<VjV11UnmappedCandidate> VjV11InplaceMesTexReplacer::snapshot_unmapped_candidates() const {
    return std::vector<VjV11UnmappedCandidate>(unmapped_ring_.begin(), unmapped_ring_.end());
}

VjV11ReplacerTelemetry VjV11InplaceMesTexReplacer::telemetry() const noexcept {
    VjV11ReplacerTelemetry t = stats_;
    t.current_entries = lru_list_.size();
    t.current_bytes = current_bytes_;
    return t;
}

void VjV11InplaceMesTexReplacer::clear_cache() noexcept {
    lru_list_.clear();
    lru_map_.clear();
    current_bytes_ = 0u;
}

} // namespace vj

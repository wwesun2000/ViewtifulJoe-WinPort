#include "vj_v8_comic_bubble_atlas.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace vj::l10n {

VjV8ComicBubbleAtlas::VjV8ComicBubbleAtlas(const VjV8AtlasConfig& cfg) : cfg_(cfg) {
    cols_ = std::max(1u, cfg_.atlas_width / std::max(1u, cfg_.cell_width));
    rows_ = std::max(1u, cfg_.atlas_height / std::max(1u, cfg_.cell_height));
    max_slots_ = static_cast<size_t>(cols_) * static_cast<size_t>(rows_);
    reset();
}

void VjV8ComicBubbleAtlas::reset() {
    tick_counter_ = 0ull;
    evictions_ = 0ull;
    slots_.assign(max_slots_, VjV8GlyphAtlasSlot{});
    occupied_.assign(max_slots_, false);
    lru_map_.clear();
}

std::vector<uint32_t> VjV8ComicBubbleAtlas::decode_utf8(const std::string& utf8) {
    std::vector<uint32_t> cps;
    size_t i = 0u;
    while (i < utf8.size()) {
        const uint8_t b0 = static_cast<uint8_t>(utf8[i]);
        if (b0 < 0x80u) {
            cps.push_back(b0);
            ++i;
        } else if ((b0 & 0xE0u) == 0xC0u && i + 1u < utf8.size()) {
            const uint8_t b1 = static_cast<uint8_t>(utf8[i + 1u]);
            cps.push_back(((static_cast<uint32_t>(b0 & 0x1Fu)) << 6u) | static_cast<uint32_t>(b1 & 0x3Fu));
            i += 2u;
        } else if ((b0 & 0xF0u) == 0xE0u && i + 2u < utf8.size()) {
            const uint8_t b1 = static_cast<uint8_t>(utf8[i + 1u]);
            const uint8_t b2 = static_cast<uint8_t>(utf8[i + 2u]);
            cps.push_back(((static_cast<uint32_t>(b0 & 0x0Fu)) << 12u) |
                          ((static_cast<uint32_t>(b1 & 0x3Fu)) << 6u) |
                          static_cast<uint32_t>(b2 & 0x3Fu));
            i += 3u;
        } else if ((b0 & 0xF8u) == 0xF0u && i + 3u < utf8.size()) {
            const uint8_t b1 = static_cast<uint8_t>(utf8[i + 1u]);
            const uint8_t b2 = static_cast<uint8_t>(utf8[i + 2u]);
            const uint8_t b3 = static_cast<uint8_t>(utf8[i + 3u]);
            cps.push_back(((static_cast<uint32_t>(b0 & 0x07u)) << 18u) |
                          ((static_cast<uint32_t>(b1 & 0x3Fu)) << 12u) |
                          ((static_cast<uint32_t>(b2 & 0x3Fu)) << 6u) |
                          static_cast<uint32_t>(b3 & 0x3Fu));
            i += 4u;
        } else {
            cps.push_back(0xFFFDu);
            ++i;
        }
    }
    return cps;
}

std::vector<uint32_t> VjV8ComicBubbleAtlas::decode_shift_jis_keys(const std::vector<uint8_t>& sjis_bytes) {
    std::vector<uint32_t> keys;
    size_t i = 0u;
    while (i < sjis_bytes.size()) {
        const uint8_t lead = sjis_bytes[i];
        const bool is_double = ((lead >= 0x81u && lead <= 0x9Fu) || (lead >= 0xE0u && lead <= 0xFCu));
        if (is_double && i + 1u < sjis_bytes.size()) {
            const uint32_t key = 0x100000u | (static_cast<uint32_t>(lead) << 8u) | static_cast<uint32_t>(sjis_bytes[i + 1u]);
            keys.push_back(key);
            i += 2u;
        } else {
            keys.push_back(static_cast<uint32_t>(lead));
            ++i;
        }
    }
    return keys;
}

VjV8GlyphAtlasSlot VjV8ComicBubbleAtlas::acquire_glyph(uint32_t codepoint, uint32_t glyph_w, uint32_t glyph_h) {
    ++tick_counter_;
    const auto it = lru_map_.find(codepoint);
    if (it != lru_map_.end()) {
        auto& existing = slots_[it->second];
        existing.last_used_tick = tick_counter_;
        return existing;
    }

    size_t target_slot = max_slots_;
    for (size_t i = 0u; i < max_slots_; ++i) {
        if (!occupied_[i]) {
            target_slot = i;
            break;
        }
    }
    if (target_slot == max_slots_) {
        // Deterministic LRU eviction (lowest last_used_tick, tie-break lowest slot_index)
        uint64_t oldest_tick = std::numeric_limits<uint64_t>::max();
        target_slot = 0u;
        for (size_t i = 0u; i < max_slots_; ++i) {
            if (slots_[i].last_used_tick < oldest_tick) {
                oldest_tick = slots_[i].last_used_tick;
                target_slot = i;
            }
        }
        lru_map_.erase(slots_[target_slot].codepoint);
        ++evictions_;
    }

    const uint32_t col = static_cast<uint32_t>(target_slot % static_cast<size_t>(cols_));
    const uint32_t row = static_cast<uint32_t>(target_slot / static_cast<size_t>(cols_));
    const uint32_t pad_w = std::min(cfg_.cell_width, glyph_w + cfg_.outline_stroke_px * 2u + cfg_.drop_shadow_dx_px);
    const uint32_t pad_h = std::min(cfg_.cell_height, glyph_h + cfg_.outline_stroke_px * 2u + cfg_.drop_shadow_dy_px);

    VjV8GlyphAtlasSlot slot{};
    slot.codepoint = codepoint;
    slot.slot_index = static_cast<uint32_t>(target_slot);
    slot.pixel_x = col * cfg_.cell_width;
    slot.pixel_y = row * cfg_.cell_height;
    slot.advance_px = glyph_w;
    slot.padded_w = pad_w;
    slot.padded_h = pad_h;
    slot.u0 = static_cast<float>(slot.pixel_x) / static_cast<float>(cfg_.atlas_width);
    slot.v0 = static_cast<float>(slot.pixel_y) / static_cast<float>(cfg_.atlas_height);
    slot.u1 = static_cast<float>(slot.pixel_x + pad_w) / static_cast<float>(cfg_.atlas_width);
    slot.v1 = static_cast<float>(slot.pixel_y + pad_h) / static_cast<float>(cfg_.atlas_height);
    slot.last_used_tick = tick_counter_;

    slots_[target_slot] = slot;
    occupied_[target_slot] = true;
    lru_map_[codepoint] = target_slot;
    return slot;
}

double VjV8ComicBubbleAtlas::srgb_to_linear(uint8_t channel) noexcept {
    const double c = static_cast<double>(channel) / 255.0;
    return (c <= 0.03928) ? (c / 12.92) : std::pow((c + 0.055) / 1.055, 2.4);
}

double VjV8ComicBubbleAtlas::relative_luminance(uint32_t rgba) noexcept {
    const uint8_t r = static_cast<uint8_t>((rgba >> 24u) & 0xFFu);
    const uint8_t g = static_cast<uint8_t>((rgba >> 16u) & 0xFFu);
    const uint8_t b = static_cast<uint8_t>((rgba >> 8u) & 0xFFu);
    return 0.2126 * srgb_to_linear(r) + 0.7152 * srgb_to_linear(g) + 0.0722 * srgb_to_linear(b);
}

double VjV8ComicBubbleAtlas::compute_contrast_ratio(uint32_t fg_rgba, uint32_t bg_rgba) noexcept {
    const double l1 = relative_luminance(fg_rgba);
    const double l2 = relative_luminance(bg_rgba);
    const double hi = std::max(l1, l2);
    const double lo = std::min(l1, l2);
    return (hi + 0.05) / (lo + 0.05);
}

VjV8PaletteFidelityReport VjV8ComicBubbleAtlas::verify_palette_fidelity(uint32_t plaque_bg_rgba) noexcept {
    static constexpr std::array<std::pair<VjV8PaletteToken, uint32_t>, 5> kPalette{{
        {VjV8PaletteToken::HeroRed,       kVjV8ColorHeroRed},
        {VjV8PaletteToken::VfxGold,       kVjV8ColorVfxGold},
        {VjV8PaletteToken::AlertYellow,   kVjV8ColorAlertYellow},
        {VjV8PaletteToken::SystemCyan,    kVjV8ColorSystemCyan},
        {VjV8PaletteToken::DialogueWhite, kVjV8ColorDialogueWhite}
    }};

    VjV8PaletteFidelityReport rep{};
    rep.all_tokens_pass = true;
    rep.min_contrast_ratio = 21.0;

    for (size_t i = 0u; i < kPalette.size(); ++i) {
        const double cr = compute_contrast_ratio(kPalette[i].second, plaque_bg_rgba);
        const bool pass = (cr >= 4.5);
        rep.entries[i] = VjV8PaletteAuditEntry{kPalette[i].first, kPalette[i].second, plaque_bg_rgba, cr, pass};
        rep.min_contrast_ratio = std::min(rep.min_contrast_ratio, cr);
        if (!pass) {
            rep.all_tokens_pass = false;
        }
    }
    return rep;
}

} // namespace vj::l10n

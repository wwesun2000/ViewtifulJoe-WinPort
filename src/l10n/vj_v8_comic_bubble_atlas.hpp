#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace vj::l10n {

// Verified GVFJ08 comic plaque palette tokens (RGBA8888)
inline constexpr uint32_t kVjV8ColorHeroRed       = 0xFF4D4DFFu;
inline constexpr uint32_t kVjV8ColorVfxGold       = 0xFFD700FFu;
inline constexpr uint32_t kVjV8ColorAlertYellow   = 0xFFEE33FFu;
inline constexpr uint32_t kVjV8ColorSystemCyan    = 0x33E5FFFFu;
inline constexpr uint32_t kVjV8ColorDialogueWhite = 0xF8F8F8FFu;
inline constexpr uint32_t kVjV8ColorPlaqueBgDark  = 0x101014D8u;

enum class VjV8PaletteToken : uint8_t {
    HeroRed = 0u,
    VfxGold = 1u,
    AlertYellow = 2u,
    SystemCyan = 3u,
    DialogueWhite = 4u
};

struct VjV8AtlasConfig {
    uint32_t atlas_width = 1024u;
    uint32_t atlas_height = 1024u;
    uint32_t cell_width = 40u;
    uint32_t cell_height = 40u;
    uint32_t outline_stroke_px = 2u;
    uint32_t drop_shadow_dx_px = 2u;
    uint32_t drop_shadow_dy_px = 2u;
};

struct VjV8GlyphAtlasSlot {
    uint32_t codepoint = 0u;
    uint32_t slot_index = 0u;
    uint32_t pixel_x = 0u;
    uint32_t pixel_y = 0u;
    uint32_t advance_px = 0u;
    uint32_t padded_w = 0u;
    uint32_t padded_h = 0u;
    float u0 = 0.0f;
    float v0 = 0.0f;
    float u1 = 0.0f;
    float v1 = 0.0f;
    uint64_t last_used_tick = 0ull;
};

struct VjV8PaletteAuditEntry {
    VjV8PaletteToken token = VjV8PaletteToken::DialogueWhite;
    uint32_t fg_rgba = 0u;
    uint32_t bg_rgba = kVjV8ColorPlaqueBgDark;
    double contrast_ratio = 1.0;
    bool passes_wcag_aa = false;
};

struct VjV8PaletteFidelityReport {
    bool all_tokens_pass = false;
    double min_contrast_ratio = 0.0;
    std::array<VjV8PaletteAuditEntry, 5> entries{};
};

class VjV8ComicBubbleAtlas {
public:
    explicit VjV8ComicBubbleAtlas(const VjV8AtlasConfig& cfg = VjV8AtlasConfig{});

    void reset();
    [[nodiscard]] size_t capacity_slots() const noexcept { return max_slots_; }
    [[nodiscard]] size_t resident_count() const noexcept { return lru_map_.size(); }
    [[nodiscard]] uint64_t eviction_count() const noexcept { return evictions_; }

    // Decodes UTF-8 string into Unicode codepoints (ASCII + CJK + punctuation).
    [[nodiscard]] static std::vector<uint32_t> decode_utf8(const std::string& utf8);

    // Decodes Shift-JIS byte buffer into deterministic glyph IDs (ASCII + 2-byte SJIS keys).
    [[nodiscard]] static std::vector<uint32_t> decode_shift_jis_keys(const std::vector<uint8_t>& sjis_bytes);

    // Fetches or packs a glyph into the deterministic LRU atlas with outline + drop-shadow padding.
    [[nodiscard]] VjV8GlyphAtlasSlot acquire_glyph(uint32_t codepoint, uint32_t glyph_w, uint32_t glyph_h);

    // WCAG 2.1 contrast ratio & GVFJ08 palette fidelity audit (>= 4.5:1 on dark comic plaque).
    [[nodiscard]] static double compute_contrast_ratio(uint32_t fg_rgba, uint32_t bg_rgba) noexcept;
    [[nodiscard]] static VjV8PaletteFidelityReport verify_palette_fidelity(uint32_t plaque_bg_rgba = kVjV8ColorPlaqueBgDark) noexcept;

private:
    static double relative_luminance(uint32_t rgba) noexcept;
    static double srgb_to_linear(uint8_t channel) noexcept;

    VjV8AtlasConfig cfg_{};
    uint32_t cols_ = 1u;
    uint32_t rows_ = 1u;
    size_t max_slots_ = 1u;
    uint64_t tick_counter_ = 0ull;
    uint64_t evictions_ = 0ull;
    std::vector<VjV8GlyphAtlasSlot> slots_;
    std::vector<bool> occupied_;
    std::unordered_map<uint32_t, size_t> lru_map_;
};

} // namespace vj::l10n

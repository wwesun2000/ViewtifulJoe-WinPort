#pragma once

#include "ngc_game_adapter.hpp"
#include "vj_l10n.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace vj::l10n {

inline constexpr float kOverlayMinVerticalGap = 4.0f;

struct OverlaySafeBox {
    float x                = 0.0f;
    float y                = 0.0f;
    float width            = 0.0f;
    float height           = 0.0f;
    float scale_x          = 1.0f;
    float scale_y          = 1.0f;
    float logical_canvas_w = 512.0f;
    float logical_canvas_h = 448.0f;
};

struct OverlayRenderBatch {
    std::string       source_key;
    std::string       display_text;
    std::string       wrapped_text;
    ComicPaletteToken palette      = ComicPaletteToken::DialogueWhite;
    OverlayScope      scope        = OverlayScope::FunctionalMenu;
    uint32_t          fill_rgba    = static_cast<uint32_t>(ComicPaletteToken::DialogueWhite);
    uint32_t          outline_rgba = static_cast<uint32_t>(ComicPaletteToken::OutlineBlack);
    uint64_t          dedup_key    = 0ull;
    size_t            page_index   = 0u;
    size_t            total_pages  = 1u;
    size_t            lines        = 1u;
    OverlaySafeBox    box{};
};

// Non-invasive HD localization tracker bridging Card 2 font/sprite anchors,
// external DictionaryStore packs, DEC-022 OverlayScope filtering, per-frame
// FNV-1a deduplication (key + text + page_index + scope), vertical multi-line
// collision avoidance, and aspect-safe (4:3 / 16:9 / 21:9) rendering batches.
class OverlayTextTracker {
public:
    OverlayTextTracker() = default;

    void set_overlay_config(const ngc::LocalizationOverlayConfig& cfg) noexcept { overlay_cfg_ = cfg; }
    void set_dictionary(const DictionaryStore* dict) noexcept { dict_ = dict; }

    // DEC-022 scope filter controls (StylizedArtSkip is skipped by default)
    void set_skip_stylized_art(bool skip) noexcept;
    [[nodiscard]] bool skip_stylized_art() const noexcept;
    void set_scope_enabled(OverlayScope scope, bool enabled) noexcept;
    [[nodiscard]] bool is_scope_enabled(OverlayScope scope) const noexcept;
    [[nodiscard]] uint64_t skipped_stylized_art_count() const noexcept { return skipped_stylized_art_count_; }
    [[nodiscard]] uint64_t deduplicated_batch_count() const noexcept { return deduplicated_batch_count_; }
    [[nodiscard]] uint64_t vertical_collision_adjustments() const noexcept { return vertical_collision_adjustments_; }

    void register_sprite_key(
        uint64_t texture_hash,
        std::string dict_key,
        std::optional<OverlayScope> explicit_scope = std::nullopt
    );
    void clear_sprite_keys();

    void begin_frame(uint64_t frame_index, ngc::AspectRatioMode aspect_mode);

    void observe_font_draw(
        const std::string& key_or_raw_text,
        float base_x,
        float base_y,
        size_t page_index = 0u,
        uint32_t msg_id = 0u,
        std::optional<OverlayScope> explicit_scope = std::nullopt
    );

    void observe_sprite_bind(
        uint64_t texture_hash,
        float base_x,
        float base_y,
        size_t page_index = 0u
    );

    [[nodiscard]] const std::vector<OverlayRenderBatch>& batches() const noexcept { return batches_; }
    [[nodiscard]] uint64_t current_frame() const noexcept { return current_frame_; }
    [[nodiscard]] ngc::AspectRatioMode current_aspect() const noexcept { return aspect_mode_; }

    // Deterministic FNV-1a 64-bit per-frame deduplication key combining key, display_text, page_idx & scope.
    [[nodiscard]] static uint64_t compute_dedup_key(
        std::string_view source_key,
        std::string_view display_text,
        size_t page_index,
        OverlayScope scope
    ) noexcept;

    [[nodiscard]] static OverlaySafeBox compute_aspect_safe_box(
        float base_x,
        float base_y,
        const DialogueLayout& layout,
        ngc::AspectRatioMode aspect_mode
    ) noexcept;

private:
    struct SpriteBinding {
        std::string                 dict_key;
        std::optional<OverlayScope> explicit_scope;
    };

    void emit_batch(
        const std::string& key,
        const DictionaryEntry& entry,
        OverlayScope scope,
        float base_x,
        float base_y,
        size_t page_index
    );

    void resolve_vertical_collisions(OverlaySafeBox& box) noexcept;

    ngc::LocalizationOverlayConfig              overlay_cfg_{};
    const DictionaryStore*                      dict_ = nullptr;
    std::unordered_map<uint64_t, SpriteBinding> hash_to_binding_;
    std::vector<OverlayRenderBatch>             batches_;
    std::unordered_set<uint64_t>                emitted_dedup_keys_;
    std::array<bool, 4>                         scope_enabled_{true, true, true, false};
    uint64_t                                    skipped_stylized_art_count_     = 0ull;
    uint64_t                                    deduplicated_batch_count_       = 0ull;
    uint64_t                                    vertical_collision_adjustments_ = 0ull;
    uint64_t                                    current_frame_                  = 0u;
    ngc::AspectRatioMode                        aspect_mode_                    = ngc::AspectRatioMode::Original_4_3;
};

} // namespace vj::l10n

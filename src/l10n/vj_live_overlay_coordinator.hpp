#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Live Overlay Coordinator
// Unifies VjL10nPipeline, ComicCalloutLocalizer, and optional
// vj::gfx::VjComicFontAtlas glyph pre-baking while enforcing DEC-022
// StylizedArtSkip exclusion and safe-box clamping.
// Standalone C++20, zero Win32 header dependency.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "gfx/vj_comic_font_atlas.hpp"
#include "vj_comic_callout_localizer.hpp"
#include "vj_l10n.hpp"
#include "vj_l10n_pipeline.hpp"

namespace vj::l10n {

enum class OverlayItemKind : uint8_t {
    Dialogue = 0u,
    Callout  = 1u
};

struct CoordinatorSafeBox {
    float left   = 16.0f;
    float top    = 12.0f;
    float right  = 624.0f;
    float bottom = 468.0f;
};

struct LiveOverlayCoordinatorConfig {
    L10nPipelineConfig        pipeline_cfg{};
    CalloutLocale             callout_locale        = CalloutLocale::ZhCn;
    bool                      skip_stylized_art     = true; // DEC-022
    bool                      enable_font_atlas     = true;
    vj::gfx::ComicAtlasConfig font_atlas_cfg{};
    uint16_t                  dialogue_pixel_height = 24u;
    uint16_t                  callout_pixel_height  = 32u;
    CoordinatorSafeBox            safe_box_16x9         = {32.0f, 16.0f, 608.0f, 464.0f};
};

struct BakedGlyphMetric {
    uint32_t codepoint = 0u;
    float    u0        = 0.0f;
    float    v0        = 0.0f;
    float    u1        = 0.0f;
    float    v1        = 0.0f;
    uint32_t width     = 0u;
    uint32_t height    = 0u;
    int32_t  advance_x = 0;
};

struct LiveOverlayBatchItem {
    OverlayItemKind               kind                 = OverlayItemKind::Dialogue;
    OverlayScope                  scope                = OverlayScope::FunctionalMenu;
    ComicPaletteToken             palette              = ComicPaletteToken::DialogueWhite;
    uint32_t                      fill_rgba            = static_cast<uint32_t>(ComicPaletteToken::DialogueWhite);
    uint32_t                      outline_rgba         = static_cast<uint32_t>(ComicPaletteToken::OutlineBlack);
    std::string                   display_text{};
    float                         clamped_x            = 0.0f;
    float                         clamped_y            = 0.0f;
    float                         box_width            = 0.0f;
    float                         box_height           = 0.0f;
    size_t                        total_pages          = 1u;
    size_t                        active_page_index    = 0u;
    std::vector<BakedGlyphMetric> glyphs{};
};

struct LiveOverlaySubmissionResult {
    bool                 emitted              = false;
    bool                 skipped_stylized_art = false;
    LiveOverlayBatchItem item{};
};

struct LiveOverlayCoordinatorStats {
    uint64_t                   frames_begun          = 0ull;
    uint64_t                   dialogues_emitted     = 0ull;
    uint64_t                   callouts_emitted      = 0ull;
    uint64_t                   stylized_art_skipped  = 0ull;
    uint64_t                   glyphs_baked          = 0ull;
    L10nPipelineStats          pipeline{};
    vj::gfx::ComicAtlasStats   atlas{};
};

class VjLiveOverlayCoordinator {
public:
    explicit VjLiveOverlayCoordinator(
        const LiveOverlayCoordinatorConfig& cfg = LiveOverlayCoordinatorConfig{}
    );
    ~VjLiveOverlayCoordinator() = default;

    VjLiveOverlayCoordinator(const VjLiveOverlayCoordinator&) = delete;
    VjLiveOverlayCoordinator& operator=(const VjLiveOverlayCoordinator&) = delete;

    // Resets frame batch, stats, pipeline state, callout counters, and optional font atlas.
    void reset();

    // Enforces DEC-022 stylized art skip across both VjL10nPipeline and ComicCalloutLocalizer.
    void set_skip_stylized_art(bool skip) noexcept;
    void set_callout_locale(CalloutLocale locale) noexcept;
    void set_safe_box_16x9(const CoordinatorSafeBox& box) noexcept { cfg_.safe_box_16x9 = box; }

    // Begins a new frame, clearing the active overlay batch and advancing the L10n pipeline.
    void begin_frame(uint64_t frame_index, ngc::AspectRatioMode aspect_mode);

    // Submits a dialogue or menu text run through VjL10nPipeline with DEC-022 filtering,
    // <04> pagination preservation, 16:9 safe-box clamping, and optional glyph pre-baking.
    [[nodiscard]] LiveOverlaySubmissionResult submit_dialogue(const L10nTransformRequest& req);

    // Submits a combat/rank comic callout through ComicCalloutLocalizer with DEC-022 filtering,
    // exact ComicPaletteToken fill/outline colors, 16:9 safe-box clamping, and optional glyph baking.
    [[nodiscard]] LiveOverlaySubmissionResult submit_callout(
        std::string_view raw_key,
        float base_x,
        float base_y
    );

    // Maps vj::l10n::ComicPaletteToken to vj::gfx::ComicPaletteToken for atlas baking.
    [[nodiscard]] static vj::gfx::ComicPaletteToken map_to_atlas_palette(
        ComicPaletteToken token
    ) noexcept;

    [[nodiscard]] const std::vector<LiveOverlayBatchItem>& active_batch() const noexcept {
        return active_batch_;
    }
    [[nodiscard]] LiveOverlayCoordinatorStats stats() const noexcept;

    [[nodiscard]] VjL10nPipeline& pipeline() noexcept { return pipeline_; }
    [[nodiscard]] const VjL10nPipeline& pipeline() const noexcept { return pipeline_; }

    [[nodiscard]] ComicCalloutLocalizer& callout_localizer() noexcept { return callout_localizer_; }
    [[nodiscard]] const ComicCalloutLocalizer& callout_localizer() const noexcept {
        return callout_localizer_;
    }

    [[nodiscard]] vj::gfx::VjComicFontAtlas* font_atlas() noexcept { return font_atlas_.get(); }
    [[nodiscard]] const vj::gfx::VjComicFontAtlas* font_atlas() const noexcept {
        return font_atlas_.get();
    }

private:
    void clamp_to_safe_box(float& x, float& y, float width, float height) const noexcept;
    void prebake_text_glyphs(
        std::string_view utf8_text,
        uint16_t pixel_height,
        ComicPaletteToken palette,
        std::vector<BakedGlyphMetric>& out_glyphs
    );
    static std::vector<uint32_t> decode_utf8_codepoints(std::string_view utf8_text);

    LiveOverlayCoordinatorConfig              cfg_{};
    VjL10nPipeline                            pipeline_;
    ComicCalloutLocalizer                     callout_localizer_{};
    std::unique_ptr<vj::gfx::VjComicFontAtlas> font_atlas_;
    std::vector<LiveOverlayBatchItem>         active_batch_{};

    uint64_t frames_begun_         = 0ull;
    uint64_t dialogues_emitted_    = 0ull;
    uint64_t callouts_emitted_     = 0ull;
    uint64_t stylized_art_skipped_ = 0ull;
    uint64_t glyphs_baked_         = 0ull;
};

} // namespace vj::l10n

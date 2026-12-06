#include "vj_live_overlay_coordinator.hpp"

#include <algorithm>

namespace vj::l10n {

VjLiveOverlayCoordinator::VjLiveOverlayCoordinator(const LiveOverlayCoordinatorConfig& cfg)
    : cfg_(cfg),
      pipeline_(cfg.pipeline_cfg) {
    pipeline_.set_skip_stylized_art(cfg_.skip_stylized_art);
    callout_localizer_.set_locale(cfg_.callout_locale);
    callout_localizer_.set_skip_stylized_art(cfg_.skip_stylized_art);
    if (cfg_.enable_font_atlas) {
        font_atlas_ = std::make_unique<vj::gfx::VjComicFontAtlas>(cfg_.font_atlas_cfg);
    }
}

void VjLiveOverlayCoordinator::reset() {
    pipeline_.reset();
    callout_localizer_.reset_counters();
    if (font_atlas_) {
        font_atlas_->reset();
    }
    active_batch_.clear();
    frames_begun_         = 0ull;
    dialogues_emitted_    = 0ull;
    callouts_emitted_     = 0ull;
    stylized_art_skipped_ = 0ull;
    glyphs_baked_         = 0ull;
}

void VjLiveOverlayCoordinator::set_skip_stylized_art(bool skip) noexcept {
    cfg_.skip_stylized_art = skip;
    pipeline_.set_skip_stylized_art(skip);
    callout_localizer_.set_skip_stylized_art(skip);
}

void VjLiveOverlayCoordinator::set_callout_locale(CalloutLocale locale) noexcept {
    cfg_.callout_locale = locale;
    callout_localizer_.set_locale(locale);
}

void VjLiveOverlayCoordinator::begin_frame(
    uint64_t frame_index,
    ngc::AspectRatioMode aspect_mode
) {
    active_batch_.clear();
    pipeline_.begin_frame(frame_index, aspect_mode);
    ++frames_begun_;
}

LiveOverlaySubmissionResult VjLiveOverlayCoordinator::submit_dialogue(
    const L10nTransformRequest& req
) {
    LiveOverlaySubmissionResult result{};

    // DEC-022 hard guard before touching pipeline or atlas.
    if (cfg_.skip_stylized_art) {
        const OverlayScope pre_scope = req.explicit_scope.has_value()
            ? *req.explicit_scope
            : classify_default_overlay_scope(req.raw_text);
        if (pre_scope == OverlayScope::StylizedArtSkip) {
            result.emitted              = false;
            result.skipped_stylized_art = true;
            ++stylized_art_skipped_;
            return result;
        }
    }

    const L10nTransformResult tr = pipeline_.process_text_run(req);
    if (tr.skipped_stylized_art ||
        (cfg_.skip_stylized_art && tr.resolved_scope == OverlayScope::StylizedArtSkip)) {
        result.emitted              = false;
        result.skipped_stylized_art = true;
        ++stylized_art_skipped_;
        return result;
    }

    const std::string& display_text = !tr.wrapped_page_text.empty()
        ? tr.wrapped_page_text
        : (!tr.active_page_text.empty() ? tr.active_page_text : tr.sanitized_utf8);

    if (display_text.empty()) {
        return result;
    }

    const size_t effective_cols = (req.max_cols > 0u) ? req.max_cols : cfg_.pipeline_cfg.default_max_cols;
    const DialogueLayout layout = layout_dialogue_box(
        req.base_x,
        req.base_y,
        display_text,
        cfg_.pipeline_cfg.overlay_cfg,
        effective_cols
    );

    LiveOverlayBatchItem item{};
    item.kind              = OverlayItemKind::Dialogue;
    item.scope             = tr.resolved_scope;
    item.palette           = tr.palette;
    item.fill_rgba         = static_cast<uint32_t>(tr.palette);
    item.outline_rgba      = static_cast<uint32_t>(ComicPaletteToken::OutlineBlack);
    item.display_text      = display_text;
    item.clamped_x         = layout.x;
    item.clamped_y         = layout.y;
    item.box_width         = (layout.width > 0.0f) ? layout.width : 120.0f;
    item.box_height        = (layout.height > 0.0f) ? layout.height : 32.0f;
    item.total_pages       = tr.total_pages;
    item.active_page_index = tr.active_page_index;

    clamp_to_safe_box(item.clamped_x, item.clamped_y, item.box_width, item.box_height);
    prebake_text_glyphs(item.display_text, cfg_.dialogue_pixel_height, item.palette, item.glyphs);

    active_batch_.push_back(item);
    ++dialogues_emitted_;

    result.emitted = true;
    result.item    = std::move(item);
    return result;
}

LiveOverlaySubmissionResult VjLiveOverlayCoordinator::submit_callout(
    std::string_view raw_key,
    float base_x,
    float base_y
) {
    LiveOverlaySubmissionResult result{};

    // DEC-022 hard guard for stylized art callouts/titles.
    if (cfg_.skip_stylized_art &&
        classify_default_overlay_scope(std::string(raw_key)) == OverlayScope::StylizedArtSkip) {
        result.emitted              = false;
        result.skipped_stylized_art = true;
        ++stylized_art_skipped_;
        return result;
    }

    const LocalizedCallout loc = callout_localizer_.resolve(raw_key);
    if (loc.skipped_stylized_art ||
        (cfg_.skip_stylized_art && loc.scope == OverlayScope::StylizedArtSkip)) {
        result.emitted              = false;
        result.skipped_stylized_art = true;
        ++stylized_art_skipped_;
        return result;
    }

    if (!loc.found || loc.text.empty()) {
        return result;
    }

    LiveOverlayBatchItem item{};
    item.kind              = OverlayItemKind::Callout;
    item.scope             = loc.scope;
    item.palette           = loc.palette;
    item.fill_rgba         = loc.fill_rgba;
    item.outline_rgba      = loc.outline_rgba;
    item.display_text      = loc.text;
    item.clamped_x         = base_x;
    item.clamped_y         = base_y;
    item.box_width         = static_cast<float>(cfg_.callout_pixel_height) * 4.0f;
    item.box_height        = static_cast<float>(cfg_.callout_pixel_height);
    item.total_pages       = 1u;
    item.active_page_index = 0u;

    clamp_to_safe_box(item.clamped_x, item.clamped_y, item.box_width, item.box_height);
    prebake_text_glyphs(item.display_text, cfg_.callout_pixel_height, item.palette, item.glyphs);

    active_batch_.push_back(item);
    ++callouts_emitted_;

    result.emitted = true;
    result.item    = std::move(item);
    return result;
}

vj::gfx::ComicPaletteToken VjLiveOverlayCoordinator::map_to_atlas_palette(
    ComicPaletteToken token
) noexcept {
    switch (token) {
        case ComicPaletteToken::HeroRed:     return vj::gfx::ComicPaletteToken::DangerCrimson;
        case ComicPaletteToken::VfxGold:     return vj::gfx::ComicPaletteToken::MenuGold;
        case ComicPaletteToken::AlertYellow: return vj::gfx::ComicPaletteToken::HeroYellowRed;
        case ComicPaletteToken::SystemCyan:  return vj::gfx::ComicPaletteToken::VfxCyanBlue;
        case ComicPaletteToken::DialogueWhite:
        case ComicPaletteToken::OutlineBlack:
        case ComicPaletteToken::ShadowDark:
        default:                             return vj::gfx::ComicPaletteToken::SystemWhite;
    }
}

LiveOverlayCoordinatorStats VjLiveOverlayCoordinator::stats() const noexcept {
    LiveOverlayCoordinatorStats s{};
    s.frames_begun         = frames_begun_;
    s.dialogues_emitted    = dialogues_emitted_;
    s.callouts_emitted     = callouts_emitted_;
    s.stylized_art_skipped = stylized_art_skipped_;
    s.glyphs_baked         = glyphs_baked_;
    s.pipeline             = pipeline_.stats();
    if (font_atlas_) {
        s.atlas = font_atlas_->stats();
    }
    return s;
}

void VjLiveOverlayCoordinator::clamp_to_safe_box(
    float& x,
    float& y,
    float width,
    float height
) const noexcept {
    const float max_x = std::max(cfg_.safe_box_16x9.left, cfg_.safe_box_16x9.right - width);
    const float max_y = std::max(cfg_.safe_box_16x9.top, cfg_.safe_box_16x9.bottom - height);
    x = std::clamp(x, cfg_.safe_box_16x9.left, max_x);
    y = std::clamp(y, cfg_.safe_box_16x9.top, max_y);
}

void VjLiveOverlayCoordinator::prebake_text_glyphs(
    std::string_view utf8_text,
    uint16_t pixel_height,
    ComicPaletteToken palette,
    std::vector<BakedGlyphMetric>& out_glyphs
) {
    out_glyphs.clear();
    if (!font_atlas_ || utf8_text.empty()) {
        return;
    }

    const vj::gfx::ComicPaletteToken atlas_palette = map_to_atlas_palette(palette);
    const std::vector<uint32_t> codepoints = decode_utf8_codepoints(utf8_text);
    out_glyphs.reserve(codepoints.size());

    for (const uint32_t cp : codepoints) {
        if (cp == 0u || cp == '\n' || cp == '\r') {
            continue;
        }
        const vj::gfx::ComicGlyphEntry* entry = font_atlas_->get_or_bake_glyph(
            cp,
            pixel_height,
            atlas_palette,
            nullptr
        );
        if (entry != nullptr) {
            BakedGlyphMetric m{};
            m.codepoint = entry->codepoint;
            m.u0        = entry->u0;
            m.v0        = entry->v0;
            m.u1        = entry->u1;
            m.v1        = entry->v1;
            m.width     = entry->width;
            m.height    = entry->height;
            m.advance_x = entry->advance_x;
            out_glyphs.push_back(m);
            ++glyphs_baked_;
        }
    }
}

std::vector<uint32_t> VjLiveOverlayCoordinator::decode_utf8_codepoints(std::string_view utf8_text) {
    std::vector<uint32_t> cps{};
    cps.reserve(utf8_text.size());

    size_t i = 0u;
    const size_t n = utf8_text.size();
    while (i < n) {
        const uint8_t b0 = static_cast<uint8_t>(utf8_text[i]);
        if (b0 < 0x80u) {
            cps.push_back(static_cast<uint32_t>(b0));
            ++i;
        } else if ((b0 & 0xE0u) == 0xC0u && i + 1u < n) {
            const uint8_t b1 = static_cast<uint8_t>(utf8_text[i + 1u]);
            const uint32_t cp = (static_cast<uint32_t>(b0 & 0x1Fu) << 6u) |
                                static_cast<uint32_t>(b1 & 0x3Fu);
            cps.push_back(cp);
            i += 2u;
        } else if ((b0 & 0xF0u) == 0xE0u && i + 2u < n) {
            const uint8_t b1 = static_cast<uint8_t>(utf8_text[i + 1u]);
            const uint8_t b2 = static_cast<uint8_t>(utf8_text[i + 2u]);
            const uint32_t cp = (static_cast<uint32_t>(b0 & 0x0Fu) << 12u) |
                                (static_cast<uint32_t>(b1 & 0x3Fu) << 6u) |
                                static_cast<uint32_t>(b2 & 0x3Fu);
            cps.push_back(cp);
            i += 3u;
        } else if ((b0 & 0xF8u) == 0xF0u && i + 3u < n) {
            const uint8_t b1 = static_cast<uint8_t>(utf8_text[i + 1u]);
            const uint8_t b2 = static_cast<uint8_t>(utf8_text[i + 2u]);
            const uint8_t b3 = static_cast<uint8_t>(utf8_text[i + 3u]);
            const uint32_t cp = (static_cast<uint32_t>(b0 & 0x07u) << 18u) |
                                (static_cast<uint32_t>(b1 & 0x3Fu) << 12u) |
                                (static_cast<uint32_t>(b2 & 0x3Fu) << 6u) |
                                static_cast<uint32_t>(b3 & 0x3Fu);
            cps.push_back(cp);
            i += 4u;
        } else {
            ++i;
        }
    }
    return cps;
}

} // namespace vj::l10n

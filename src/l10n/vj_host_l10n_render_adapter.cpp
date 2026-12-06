#include "l10n/vj_host_l10n_render_adapter.hpp"

#include <cstdio>
#include <utility>

namespace vj::l10n {

namespace {

std::string make_hash_key(uint64_t h) {
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "HOOK_%016llX", static_cast<unsigned long long>(h));
    return std::string(buf);
}

} // namespace

VjHostL10nRenderAdapter::VjHostL10nRenderAdapter(const HostL10nAdapterConfig& cfg)
    : cfg_(cfg),
      batch_renderer_(cfg.atlas_cfg) {
    reloader_.set_primary_locale(cfg_.primary_locale);
}

void VjHostL10nRenderAdapter::configure(const HostL10nAdapterConfig& cfg) {
    cfg_ = cfg;
    batch_renderer_.set_config(cfg_.atlas_cfg);
    reloader_.set_primary_locale(cfg_.primary_locale);
}

void VjHostL10nRenderAdapter::set_primary_locale(HotReloadLocale locale) {
    cfg_.primary_locale = locale;
    reloader_.set_primary_locale(locale);
}

bool VjHostL10nRenderAdapter::register_locale_base_file(
    HotReloadLocale locale,
    const std::filesystem::path& path
) {
    return reloader_.register_base_file(locale, path);
}

bool VjHostL10nRenderAdapter::register_locale_patch_file(
    std::string label,
    HotReloadLocale locale,
    const std::filesystem::path& path,
    int32_t priority
) {
    return reloader_.register_patch_file(std::move(label), locale, path, priority);
}

uint32_t VjHostL10nRenderAdapter::poll_hot_reload() {
    const uint32_t count = reloader_.poll_and_reload_changed();
    stats_.hot_reload_events += count;
    return count;
}

TypoLocale VjHostL10nRenderAdapter::to_typo_locale(HotReloadLocale loc) noexcept {
    switch (loc) {
        case HotReloadLocale::EnUs: return TypoLocale::EnUs;
        case HotReloadLocale::JaJp: return TypoLocale::JaJp;
        case HotReloadLocale::ZhCn:
        default:                    return TypoLocale::ZhCn;
    }
}

ChoiceMenuAspect VjHostL10nRenderAdapter::to_choice_aspect(BubbleAspectMode aspect) noexcept {
    switch (aspect) {
        case BubbleAspectMode::Ratio4x3:  return ChoiceMenuAspect::Ratio4x3;
        case BubbleAspectMode::Ratio21x9: return ChoiceMenuAspect::Ratio21x9;
        case BubbleAspectMode::Ratio16x9:
        default:                          return ChoiceMenuAspect::Ratio16x9;
    }
}

TypoPaletteToken VjHostL10nRenderAdapter::map_hook_color_to_palette(GcHookColorToken tok) noexcept {
    switch (tok) {
        case GcHookColorToken::HeroRed:     return TypoPaletteToken::HeroRed;
        case GcHookColorToken::VfxGold:     return TypoPaletteToken::VfxGold;
        case GcHookColorToken::SystemCyan:  return TypoPaletteToken::SystemCyan;
        case GcHookColorToken::AlertYellow: return TypoPaletteToken::AlertYellow;
        case GcHookColorToken::DefaultWhite:
        default:                            return TypoPaletteToken::DialogueWhite;
    }
}

AtlasBatchItemInput VjHostL10nRenderAdapter::build_atlas_item_from_typo(
    float origin_x,
    float origin_y,
    const TypoLayoutResult& typo
) {
    AtlasBatchItemInput item{};
    item.origin_x = origin_x;
    item.origin_y = origin_y;
    item.fill_rgba = typo.palette_style.fill_rgba;
    item.outline_rgba = typo.palette_style.outline_rgba;
    item.shadow_rgba = typo.palette_style.shadow_rgba;

    item.glyphs.reserve(typo.base_glyphs.size() + typo.ruby_glyphs.size());
    for (const TypoPlacedGlyph& g : typo.base_glyphs) {
        AtlasBatchGlyphInput ag{};
        ag.codepoint = g.codepoint;
        ag.width = (g.advance_x > 1.0f) ? g.advance_x : g.font_px;
        ag.height = g.font_px;
        ag.advance_x = g.advance_x;
        ag.u0 = 0.0f;
        ag.v0 = 0.0f;
        ag.u1 = 1.0f;
        ag.v1 = 1.0f;
        item.glyphs.push_back(ag);
    }
    for (const TypoPlacedGlyph& rg : typo.ruby_glyphs) {
        AtlasBatchGlyphInput ag{};
        ag.codepoint = rg.codepoint;
        ag.width = (rg.advance_x > 1.0f) ? rg.advance_x : rg.font_px;
        ag.height = rg.font_px;
        ag.advance_x = rg.advance_x;
        ag.u0 = 0.0f;
        ag.v0 = 0.0f;
        ag.u1 = 1.0f;
        ag.v1 = 1.0f;
        item.glyphs.push_back(ag);
    }
    return item;
}

HostL10nDialogueOutput VjHostL10nRenderAdapter::process_raw_sjis_dialogue(const HostL10nDialogueRequest& req) {
    HostL10nDialogueOutput out{};
    ++stats_.dialogues_processed;

    // DEC-022: Preserve stylized comic art SFX / logos untouched.
    if (req.scope == HostL10nScope::StylizedArtSkip && cfg_.skip_stylized_art) {
        out.emitted = false;
        out.skipped_stylized_art = true;
        ++stats_.stylized_art_skipped;
        return out;
    }

    out.sanitized = sanitizer_.sanitize_raw_bytes(req.raw_sjis_bytes);

    std::string page_plain = out.sanitized.full_plain_text;
    GcHookColorToken page_color = GcHookColorToken::DefaultWhite;
    if (!out.sanitized.pages.empty()) {
        const std::size_t clamped_page = (req.page_index < out.sanitized.pages.size())
            ? req.page_index
            : (out.sanitized.pages.size() - 1u);
        const GcHookSanitizedPage& pg = out.sanitized.pages[clamped_page];
        page_plain = pg.plain_text;
        page_color = pg.initial_color;
        if (page_color == GcHookColorToken::DefaultWhite) {
            for (const GcHookControlEvent& ev : pg.events) {
                if (ev.kind == GcHookControlKind::Color) {
                    page_color = VjGcTextHookSanitizer::map_color_param(ev.param_byte);
                    break;
                }
            }
        }
    }

    const std::string lookup_key = !req.explicit_key.empty()
        ? req.explicit_key
        : make_hash_key(out.sanitized.stable_lookup_hash);
    out.lookup = reloader_.resolve(lookup_key, page_plain);

    BubbleFitRequest fit_req{};
    fit_req.utf8_text = out.lookup.text;
    fit_req.kind = req.bubble_kind;
    fit_req.aspect = cfg_.aspect_mode;
    fit_req.anchor_x = req.anchor_x;
    fit_req.anchor_y = req.anchor_y;
    fit_req.preferred_width_px = req.preferred_w;
    fit_req.portrait = req.portrait;
    out.bubble_fit = bubble_fitter_.fit_bubble(fit_req);

    out.resolved_palette = req.override_palette
        ? req.palette_override
        : map_hook_color_to_palette(page_color);

    TypoLayoutConfig typo_cfg{};
    typo_cfg.locale = to_typo_locale(out.lookup.resolved_locale);
    typo_cfg.palette = out.resolved_palette;
    typo_cfg.efb_scale_factor = cfg_.efb_scale_factor;
    typo_cfg.base_font_px = cfg_.base_font_px * out.bubble_fit.resolved_font_scale;
    out.typography = typography_engine_.layout_text(out.bubble_fit.wrapped_text, typo_cfg);

    out.fill_rgba = out.typography.palette_style.fill_rgba;
    out.outline_rgba = out.typography.palette_style.outline_rgba;
    out.shadow_rgba = out.typography.palette_style.shadow_rgba;

    const std::vector<AtlasBatchItemInput> batch_inputs = {
        build_atlas_item_from_typo(
            out.bubble_fit.bubble_rect.x + fit_req.pad_x_px,
            out.bubble_fit.bubble_rect.y + fit_req.pad_y_px,
            out.typography
        )
    };
    out.gpu_quads = batch_renderer_.build_batch(batch_inputs);

    out.emitted = true;
    ++stats_.dialogues_emitted;
    stats_.total_quads_emitted += static_cast<uint64_t>(
        out.gpu_quads.shadow_quad_count +
        out.gpu_quads.outline_quad_count +
        out.gpu_quads.fill_quad_count
    );
    return out;
}

HostL10nChoiceMenuOutput VjHostL10nRenderAdapter::process_choice_menu(const HostL10nChoiceMenuRequest& req) {
    HostL10nChoiceMenuOutput out{};
    if (req.items.size() < VjDialogueChoiceMenuLayout::kMinOptions) {
        return out;
    }

    ChoiceMenuLayoutRequest lreq{};
    lreq.preset = req.preset;
    lreq.aspect = to_choice_aspect(cfg_.aspect_mode);
    lreq.orientation = req.orientation;
    lreq.selected_index = req.selected_index;

    const HotReloadLookupResult title_res = reloader_.resolve(req.title_key, req.title_fallback);
    lreq.prompt_title_utf8 = title_res.text;

    lreq.options.reserve(req.items.size());
    for (const HostL10nChoiceItemSpec& spec : req.items) {
        const HotReloadLookupResult opt_res = reloader_.resolve(spec.key, spec.raw_fallback);
        ChoiceMenuOptionInput oi{};
        oi.id = spec.id;
        oi.label_utf8 = opt_res.text;
        oi.badge_utf8 = spec.badge_utf8;
        oi.enabled = spec.enabled;
        lreq.options.push_back(std::move(oi));
    }

    out.layout = choice_layout_.compute_layout(lreq);
    if (!out.layout.valid) {
        return out;
    }

    std::vector<AtlasBatchItemInput> batch_inputs;
    if (!out.layout.wrapped_title.empty()) {
        TypoLayoutConfig tcfg{};
        tcfg.locale = to_typo_locale(cfg_.primary_locale);
        tcfg.palette = req.title_palette;
        tcfg.efb_scale_factor = cfg_.efb_scale_factor;
        tcfg.base_font_px = cfg_.base_font_px * out.layout.resolved_font_scale;
        const TypoLayoutResult title_typo = typography_engine_.layout_text(out.layout.wrapped_title, tcfg);
        batch_inputs.push_back(build_atlas_item_from_typo(
            out.layout.title_rect.x,
            out.layout.title_rect.y,
            title_typo
        ));
    }

    for (const ChoiceMenuOptionBox& obox : out.layout.option_boxes) {
        TypoLayoutConfig ocfg{};
        ocfg.locale = to_typo_locale(cfg_.primary_locale);
        ocfg.palette = obox.selected ? req.selected_palette : req.option_palette;
        ocfg.efb_scale_factor = cfg_.efb_scale_factor;
        ocfg.base_font_px = cfg_.base_font_px * out.layout.resolved_font_scale;
        const TypoLayoutResult opt_typo = typography_engine_.layout_text(obox.wrapped_label, ocfg);
        batch_inputs.push_back(build_atlas_item_from_typo(
            obox.text_rect.x,
            obox.text_rect.y,
            opt_typo
        ));
    }

    out.gpu_quads = batch_renderer_.build_batch(batch_inputs);
    out.resolved_option_count = out.layout.option_boxes.size();
    out.emitted = true;
    ++stats_.choice_menus_emitted;
    stats_.total_quads_emitted += static_cast<uint64_t>(
        out.gpu_quads.shadow_quad_count +
        out.gpu_quads.outline_quad_count +
        out.gpu_quads.fill_quad_count
    );
    return out;
}

} // namespace vj::l10n

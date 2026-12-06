#include "vj_l10n_pipeline.hpp"

namespace vj::l10n {

VjL10nPipeline::VjL10nPipeline(const L10nPipelineConfig& cfg) : cfg_(cfg) {
    if (cfg_.default_max_cols == 0u) {
        cfg_.default_max_cols = 40u;
    }
    tracker_.set_overlay_config(cfg_.overlay_cfg);
    tracker_.set_skip_stylized_art(cfg_.skip_stylized_art);
    tracker_.set_dictionary(&dict_);
}

bool VjL10nPipeline::load_dictionary_json_file(const std::string& json_path) {
    const bool ok = dict_.load_from_json(json_path);
    tracker_.set_dictionary(&dict_);
    return ok;
}

bool VjL10nPipeline::load_dictionary_json_string(const std::string& json_content) {
    const bool ok = dict_.load_from_json_string(json_content);
    tracker_.set_dictionary(&dict_);
    return ok;
}

void VjL10nPipeline::clear_dictionary() {
    dict_.clear();
}

void VjL10nPipeline::set_skip_stylized_art(bool skip) noexcept {
    cfg_.skip_stylized_art = skip;
    tracker_.set_skip_stylized_art(skip);
}

void VjL10nPipeline::set_overlay_config(const ngc::LocalizationOverlayConfig& cfg) noexcept {
    cfg_.overlay_cfg = cfg;
    tracker_.set_overlay_config(cfg);
}

void VjL10nPipeline::begin_frame(uint64_t frame_index, ngc::AspectRatioMode aspect_mode) {
    tracker_.begin_frame(frame_index, aspect_mode);
}

L10nTransformResult VjL10nPipeline::process_text_run(const L10nTransformRequest& req) {
    ++total_processed_;

    L10nTransformResult res{};
    res.sanitized_utf8 = sanitize_mixed_encoding_to_utf8(req.raw_text);

    const std::string stripped = strip_ruby_and_style_tags(res.sanitized_utf8, cfg_.ruby_opts);
    res.stripped_key = normalize_for_dict_lookup(stripped);

    DictionaryEntry entry{};
    bool hit = false;
    if (req.msg_id != 0u && dict_.has_id(req.msg_id)) {
        entry = dict_.lookup_entry_by_id(req.msg_id);
        hit = !entry.text.empty();
    }
    if (!hit && !res.stripped_key.empty() && dict_.has_text(res.stripped_key)) {
        entry = dict_.lookup_entry_text(res.stripped_key);
        hit = !entry.text.empty();
    }
    if (!hit && !stripped.empty() && stripped != res.stripped_key && dict_.has_text(stripped)) {
        entry = dict_.lookup_entry_text(stripped);
        hit = !entry.text.empty();
    }

    res.dictionary_hit = hit;
    if (hit) {
        ++dictionary_hits_;
        res.translated_full = entry.text;
        res.palette = entry.palette;
    } else {
        ++dictionary_misses_;
        res.translated_full = stripped.empty() ? res.sanitized_utf8 : stripped;
        res.palette = ComicPaletteToken::DialogueWhite;
    }

    const OverlayScope default_scope = classify_default_overlay_scope(
        res.stripped_key.empty() ? res.sanitized_utf8 : res.stripped_key
    );
    if (req.explicit_scope.has_value()) {
        res.resolved_scope = *req.explicit_scope;
    } else if (default_scope == OverlayScope::StylizedArtSkip) {
        res.resolved_scope = OverlayScope::StylizedArtSkip;
    } else if (hit) {
        res.resolved_scope = entry.scope;
    } else {
        res.resolved_scope = default_scope;
    }

    // DEC-022: skip stylized title/logo art fonts so original comic art remains untouched
    if (res.resolved_scope == OverlayScope::StylizedArtSkip && tracker_.skip_stylized_art()) {
        res.skipped_stylized_art = true;
        ++stylized_art_skips_;
        return res;
    }

    const size_t max_cols = (req.max_cols == 0u) ? cfg_.default_max_cols : req.max_cols;
    const std::string page_tag = (hit && !entry.page_tag.empty()) ? entry.page_tag : std::string("04");

    const size_t seg_count = count_page_segments(res.translated_full, page_tag);
    res.total_pages = (seg_count == 0u) ? 1u : seg_count;
    res.active_page_index = (req.page_index < res.total_pages) ? req.page_index : (res.total_pages - 1u);

    if (req.guest_text_ptr != 0u) {
        paginator_.update_active_pointer(req.guest_text_ptr, res.translated_full, max_cols);
        (void)paginator_.seek_page(res.active_page_index);
    } else {
        paginator_.load_script(res.translated_full, max_cols);
        (void)paginator_.seek_page(res.active_page_index);
    }

    const std::string raw_page = extract_page_segment(res.translated_full, res.active_page_index, page_tag);
    res.color_runs = split_comic_color_runs(raw_page);

    RubyStripOptions page_strip_opts = cfg_.ruby_opts;
    page_strip_opts.preserve_page_tags = false;
    res.active_page_text = strip_ruby_and_style_tags(raw_page, page_strip_opts);
    res.wrapped_page_text = wrap_text_kinsoku(res.active_page_text, max_cols);

    if (req.feed_overlay_tracker) {
        const std::string& tracker_key =
            res.stripped_key.empty() ? res.active_page_text : res.stripped_key;
        const size_t before_count = tracker_.batches().size();
        tracker_.observe_font_draw(
            tracker_key,
            req.base_x,
            req.base_y,
            res.active_page_index,
            req.msg_id,
            res.resolved_scope
        );
        res.emitted_to_tracker = (tracker_.batches().size() > before_count);
        if (res.emitted_to_tracker) {
            ++tracker_emissions_;
        }
    }

    return res;
}

std::vector<std::vector<uint8_t>> VjL10nPipeline::slice_raw_shift_jis_pages(
    std::span<const uint8_t> raw_bytes,
    uint8_t page_break_byte
) {
    return split_shift_jis_pages(raw_bytes, page_break_byte);
}

bool VjL10nPipeline::confirm_dialogue_page() noexcept {
    return paginator_.confirm_input();
}

void VjL10nPipeline::reset() {
    paginator_.reset();
    tracker_.begin_frame(0ull, ngc::AspectRatioMode::Original_4_3);
    total_processed_ = 0ull;
    dictionary_hits_ = 0ull;
    dictionary_misses_ = 0ull;
    stylized_art_skips_ = 0ull;
    tracker_emissions_ = 0ull;
}

L10nPipelineStats VjL10nPipeline::stats() const noexcept {
    L10nPipelineStats st{};
    st.total_processed = total_processed_;
    st.dictionary_hits = dictionary_hits_;
    st.dictionary_misses = dictionary_misses_;
    st.stylized_art_skips = stylized_art_skips_;
    st.tracker_emissions = tracker_emissions_;
    st.dict_id_entries = dict_.id_entry_count();
    st.dict_text_entries = dict_.text_entry_count();
    st.tracker_skipped_art = tracker_.skipped_stylized_art_count();
    st.tracker_dedup_count = tracker_.deduplicated_batch_count();
    return st;
}

} // namespace vj::l10n

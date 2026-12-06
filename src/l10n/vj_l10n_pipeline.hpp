#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Unified Localization Pipeline
// Orchestrates Shift-JIS/UTF-8 Sanitization, Furigana/Style Tag Stripping,
// DictionaryStore Lookup, <04> Page Slicing + CJK Kinsoku Wrapping, and
// OverlayTextTracker Emission while Preserving DEC-022 Stylized Art Skip.
// Standalone C++20, zero <windows.h> dependency.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "vj_dialogue_parser.hpp"
#include "vj_l10n.hpp"
#include "vj_overlay_tracker.hpp"
#include "vj_ruby_furigana_stripper.hpp"

namespace vj::l10n {

struct L10nPipelineConfig {
    ngc::LocalizationOverlayConfig overlay_cfg{};
    size_t                         default_max_cols  = 40u;
    RubyStripOptions               ruby_opts{};
    bool                           skip_stylized_art = true; // DEC-022 default
};

struct L10nTransformRequest {
    std::string                 raw_text{};
    uint32_t                    msg_id               = 0u;
    uint32_t                    guest_text_ptr       = 0u;
    float                       base_x               = 0.0f;
    float                       base_y               = 0.0f;
    size_t                      page_index           = 0u;
    size_t                      max_cols             = 0u; // 0 = use config default_max_cols
    std::optional<OverlayScope> explicit_scope{};
    bool                        feed_overlay_tracker = true;
};

struct L10nTransformResult {
    bool                       skipped_stylized_art = false;
    bool                       dictionary_hit       = false;
    OverlayScope               resolved_scope       = OverlayScope::FunctionalMenu;
    ComicPaletteToken          palette              = ComicPaletteToken::DialogueWhite;
    std::string                sanitized_utf8{};
    std::string                stripped_key{};
    std::string                translated_full{};
    size_t                     total_pages          = 1u;
    size_t                     active_page_index    = 0u;
    std::string                active_page_text{};
    std::string                wrapped_page_text{};
    std::vector<ComicColorRun> color_runs{};
    bool                       emitted_to_tracker   = false;
};

struct L10nPipelineStats {
    uint64_t total_processed     = 0ull;
    uint64_t dictionary_hits     = 0ull;
    uint64_t dictionary_misses   = 0ull;
    uint64_t stylized_art_skips  = 0ull;
    uint64_t tracker_emissions   = 0ull;
    size_t   dict_id_entries     = 0u;
    size_t   dict_text_entries   = 0u;
    uint64_t tracker_skipped_art = 0ull;
    uint64_t tracker_dedup_count = 0ull;
};

class VjL10nPipeline {
public:
    explicit VjL10nPipeline(const L10nPipelineConfig& cfg = L10nPipelineConfig{});
    ~VjL10nPipeline() = default;

    VjL10nPipeline(const VjL10nPipeline&) = delete;
    VjL10nPipeline& operator=(const VjL10nPipeline&) = delete;

    // External UTF-8 JSON dictionary management (zero hardcoded game strings).
    bool load_dictionary_json_file(const std::string& json_path);
    bool load_dictionary_json_string(const std::string& json_content);
    void clear_dictionary();

    // DEC-022 and overlay layout controls.
    void set_skip_stylized_art(bool skip) noexcept;
    void set_overlay_config(const ngc::LocalizationOverlayConfig& cfg) noexcept;
    void set_ruby_options(const RubyStripOptions& opts) noexcept { cfg_.ruby_opts = opts; }
    void set_default_max_cols(size_t max_cols) noexcept {
        cfg_.default_max_cols = (max_cols == 0u) ? 40u : max_cols;
    }

    // Begins a new frame for OverlayTextTracker deduplication and aspect-safe layout.
    void begin_frame(uint64_t frame_index, ngc::AspectRatioMode aspect_mode);

    // End-to-end transformation:
    // raw Shift-JIS/UTF-8 -> furigana/style strip -> DictionaryStore lookup ->
    // DEC-022 stylized art filter -> <04> page slicing + CJK kinsoku wrapping ->
    // OverlayTextTracker emission.
    [[nodiscard]] L10nTransformResult process_text_run(const L10nTransformRequest& req);

    // Double-byte safe Shift-JIS page-break (0x04) slicer.
    [[nodiscard]] static std::vector<std::vector<uint8_t>> slice_raw_shift_jis_pages(
        std::span<const uint8_t> raw_bytes,
        uint8_t page_break_byte = 0x04u
    );

    // Steps the stateful DialoguePaginator on player confirm input.
    bool confirm_dialogue_page() noexcept;

    // Resets paginator, tracker frame state, and pipeline statistics (retains loaded dictionary).
    void reset();

    [[nodiscard]] L10nPipelineStats stats() const noexcept;

    [[nodiscard]] const DictionaryStore& dictionary() const noexcept { return dict_; }
    [[nodiscard]] DictionaryStore& dictionary() noexcept { return dict_; }

    [[nodiscard]] const DialoguePaginator& paginator() const noexcept { return paginator_; }
    [[nodiscard]] DialoguePaginator& paginator() noexcept { return paginator_; }

    [[nodiscard]] const OverlayTextTracker& tracker() const noexcept { return tracker_; }
    [[nodiscard]] OverlayTextTracker& tracker() noexcept { return tracker_; }

private:
    L10nPipelineConfig cfg_{};
    DictionaryStore    dict_{};
    DialoguePaginator  paginator_{};
    OverlayTextTracker tracker_{};

    uint64_t total_processed_    = 0ull;
    uint64_t dictionary_hits_    = 0ull;
    uint64_t dictionary_misses_  = 0ull;
    uint64_t stylized_art_skips_ = 0ull;
    uint64_t tracker_emissions_  = 0ull;
};

} // namespace vj::l10n

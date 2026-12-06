#pragma once

// ============================================================================
// Viewtiful Joe WinPort -- Host L10n Render Adapter
// Unifies:
//   - Raw Shift-JIS guest text hook decoding (VjGcTextHookSanitizer)
//   - DEC-022 StylizedArtSkip exclusion
//   - Trilingual fallback & hot-reload (VjLocaleHotReloader)
//   - Comic speech-bubble & multi-choice menu fitting
//   - Ruby furigana & CJK/Latin typography (VjComicTypographyEngine)
//   - GPU 3-layer quad batch emission (VjL10nAtlasBatchRenderer)
// Standalone C++20, zero <windows.h> / GPU SDK dependency.
// ============================================================================

#include "l10n/vj_comic_bubble_fitter.hpp"
#include "l10n/vj_comic_typography_engine.hpp"
#include "l10n/vj_dialogue_choice_menu_layout.hpp"
#include "l10n/vj_gc_text_hook_sanitizer.hpp"
#include "l10n/vj_l10n_atlas_batch_renderer.hpp"
#include "l10n/vj_locale_hot_reloader.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vj::l10n {

enum class HostL10nScope : uint8_t {
    FunctionalMenu  = 0u,
    DialogueBubble  = 1u,
    ComicCallout    = 2u,
    StylizedArtSkip = 3u // DEC-022: Preserve original comic art SFX / logo textures untouched
};

struct HostL10nAdapterConfig {
    HotReloadLocale  primary_locale     = HotReloadLocale::ZhCn;
    BubbleAspectMode aspect_mode        = BubbleAspectMode::Ratio16x9;
    uint32_t         efb_scale_factor   = 3u;
    float            base_font_px       = 24.0f;
    bool             skip_stylized_art  = true; // DEC-022
    AtlasBatchConfig atlas_cfg{};
};

struct HostL10nDialogueRequest {
    std::span<const uint8_t> raw_sjis_bytes{};
    std::string              explicit_key{};
    HostL10nScope            scope         = HostL10nScope::DialogueBubble;
    BubbleKind               bubble_kind   = BubbleKind::SpeechBubble;
    std::size_t              page_index    = 0u;
    float                    anchor_x      = 320.0f;
    float                    anchor_y      = 340.0f;
    float                    preferred_w   = 420.0f;
    BubblePortraitExclusion  portrait{};
    bool                     override_palette = false;
    TypoPaletteToken         palette_override = TypoPaletteToken::DialogueWhite;
};

struct HostL10nDialogueOutput {
    bool                 emitted              = false;
    bool                 skipped_stylized_art = false;
    GcHookSanitizeResult sanitized{};
    HotReloadLookupResult lookup{};
    BubbleFitResult      bubble_fit{};
    TypoLayoutResult     typography{};
    TypoPaletteToken     resolved_palette     = TypoPaletteToken::DialogueWhite;
    uint32_t             fill_rgba            = 0xFFFDF8FFu;
    uint32_t             outline_rgba         = 0x101014FFu;
    uint32_t             shadow_rgba          = 0x000000D9u;
    AtlasBatchDrawData   gpu_quads{};
};

struct HostL10nChoiceItemSpec {
    std::string id{};
    std::string key{};
    std::string raw_fallback{};
    std::string badge_utf8{};
    bool        enabled = true;
};

struct HostL10nChoiceMenuRequest {
    ChoiceMenuPreset                    preset          = ChoiceMenuPreset::YesNo;
    ChoiceMenuOrientation               orientation     = ChoiceMenuOrientation::VerticalStack;
    std::string                         title_key{};
    std::string                         title_fallback{};
    std::vector<HostL10nChoiceItemSpec> items{};
    std::size_t                         selected_index  = 0u;
    TypoPaletteToken                    title_palette   = TypoPaletteToken::VfxGold;
    TypoPaletteToken                    option_palette  = TypoPaletteToken::DialogueWhite;
    TypoPaletteToken                    selected_palette = TypoPaletteToken::HeroRed;
};

struct HostL10nChoiceMenuOutput {
    bool                   emitted = false;
    ChoiceMenuLayoutResult layout{};
    AtlasBatchDrawData     gpu_quads{};
    std::size_t            resolved_option_count = 0u;
};

struct HostL10nAdapterStats {
    uint64_t dialogues_processed  = 0ull;
    uint64_t dialogues_emitted    = 0ull;
    uint64_t stylized_art_skipped = 0ull;
    uint64_t choice_menus_emitted = 0ull;
    uint64_t total_quads_emitted  = 0ull;
    uint64_t hot_reload_events    = 0ull;
};

class VjHostL10nRenderAdapter {
public:
    explicit VjHostL10nRenderAdapter(const HostL10nAdapterConfig& cfg = HostL10nAdapterConfig{});

    void configure(const HostL10nAdapterConfig& cfg);
    void set_primary_locale(HotReloadLocale locale);
    void set_skip_stylized_art(bool skip) noexcept { cfg_.skip_stylized_art = skip; }

    bool register_locale_base_file(HotReloadLocale locale, const std::filesystem::path& path);
    bool register_locale_patch_file(
        std::string label,
        HotReloadLocale locale,
        const std::filesystem::path& path,
        int32_t priority = 100
    );
    uint32_t poll_hot_reload();

    // End-to-end: Raw Shift-JIS guest bytes -> sanitize -> lookup -> bubble fit -> typography -> 3-layer GPU quads.
    [[nodiscard]] HostL10nDialogueOutput process_raw_sjis_dialogue(const HostL10nDialogueRequest& req);

    // End-to-end: Multi-choice comic prompt menu -> lookup -> choice layout -> typography -> 3-layer GPU quads.
    [[nodiscard]] HostL10nChoiceMenuOutput process_choice_menu(const HostL10nChoiceMenuRequest& req);

    [[nodiscard]] static TypoLocale to_typo_locale(HotReloadLocale loc) noexcept;
    [[nodiscard]] static ChoiceMenuAspect to_choice_aspect(BubbleAspectMode aspect) noexcept;
    [[nodiscard]] static TypoPaletteToken map_hook_color_to_palette(GcHookColorToken tok) noexcept;

    [[nodiscard]] HostL10nAdapterStats stats() const noexcept { return stats_; }
    [[nodiscard]] const VjLocaleHotReloader& reloader() const noexcept { return reloader_; }
    [[nodiscard]] VjLocaleHotReloader& reloader() noexcept { return reloader_; }

private:
    static AtlasBatchItemInput build_atlas_item_from_typo(
        float origin_x,
        float origin_y,
        const TypoLayoutResult& typo
    );

    HostL10nAdapterConfig      cfg_{};
    VjGcTextHookSanitizer      sanitizer_{};
    VjComicBubbleFitter        bubble_fitter_{};
    VjComicTypographyEngine    typography_engine_{};
    VjL10nAtlasBatchRenderer   batch_renderer_{};
    VjLocaleHotReloader        reloader_{};
    VjDialogueChoiceMenuLayout choice_layout_{};
    HostL10nAdapterStats       stats_{};
};

} // namespace vj::l10n

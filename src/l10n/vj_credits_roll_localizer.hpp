#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Ending Credits Roll Bilingual Localizer
// Localizes role titles, section headers, and Capcom/Clover acknowledgements
// across zh_CN / en_US / ja_JP while strictly locking personal staff names
// and trademark/copyright notices against any translation alteration.
// Standalone C++20, zero <windows.h> dependency, zero symbol collisions.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace vj::l10n {

enum class CreditsLocale : uint8_t {
    ZhCn = 0u,
    EnUs = 1u,
    JaJp = 2u
};

enum class CreditsEntryKind : uint8_t {
    SectionHeader   = 0u,
    RoleTitle       = 1u,
    StaffName       = 2u,
    Acknowledgement = 3u,
    TrademarkNotice = 4u,
    BlankSpacer     = 5u
};

struct CreditsRawLine {
    CreditsEntryKind kind                = CreditsEntryKind::RoleTitle;
    std::string      canonical_key{};
    std::string      original_text{};
    bool             force_lock_verbatim = false;
};

struct CreditsRollConfig {
    CreditsLocale locale                  = CreditsLocale::ZhCn;
    bool          bilingual_role_headers  = true;
    float         scroll_speed_px_per_sec = 48.0f;
    float         viewport_height_px      = 480.0f;
    float         section_height_px       = 42.0f;
    float         role_height_px          = 30.0f;
    float         staff_height_px         = 24.0f;
    float         ack_height_px           = 28.0f;
    float         trademark_height_px     = 24.0f;
    float         spacer_height_px        = 20.0f;
    float         line_gap_px             = 6.0f;
};

struct CreditsLocalizedLine {
    CreditsEntryKind kind               = CreditsEntryKind::RoleTitle;
    std::string      original_text{};
    std::string      localized_text{};
    std::string      secondary_subtitle{};
    bool             locked_immutable   = false;
    bool             localized_changed  = false;
    float            y_offset_px        = 0.0f;
    float            line_height_px     = 0.0f;
    std::size_t      display_cols       = 0u;
};

struct CreditsRollMetrics {
    std::size_t total_lines            = 0u;
    std::size_t localized_lines        = 0u;
    std::size_t locked_staff_lines     = 0u;
    std::size_t locked_trademark_lines = 0u;
    float       total_scroll_height_px = 0.0f;
    float       estimated_duration_sec = 0.0f;
    std::size_t max_display_cols       = 0u;
};

struct CreditsRollOutput {
    CreditsLocale                     locale = CreditsLocale::ZhCn;
    std::vector<CreditsLocalizedLine> lines{};
    CreditsRollMetrics                metrics{};
};

class VjCreditsRollLocalizer {
public:
    VjCreditsRollLocalizer();

    // Parses locale tags such as "zh_CN", "zh-CN", "en_US", "ja_JP".
    [[nodiscard]] static CreditsLocale parse_locale(std::string_view tag) noexcept;

    // Detects copyright/trademark strings that must always remain verbatim.
    [[nodiscard]] static bool is_trademark_protected(std::string_view text) noexcept;

    // UTF-8 CJK/Latin display column width (ASCII=1, CJK/fullwidth=2).
    [[nodiscard]] static std::size_t measure_display_cols(std::string_view utf8_text) noexcept;

    // Registers a custom role/section/acknowledgement translation for a locale.
    // Note: StaffName and TrademarkNotice entries ignore all translation tables.
    void register_translation(std::string_view canonical_key,
                              CreditsLocale locale,
                              std::string localized_utf8);

    // Localizes a single credits line while enforcing strict immutability
    // for StaffName, TrademarkNotice, force_lock_verbatim, and trademark text.
    [[nodiscard]] CreditsLocalizedLine localize_line(const CreditsRawLine& raw,
                                                     const CreditsRollConfig& cfg) const;

    // Builds the full localized credits roll and scroll timing metrics.
    [[nodiscard]] CreditsRollOutput build_roll(const std::vector<CreditsRawLine>& raw_lines,
                                               const CreditsRollConfig& cfg) const;

    // Returns indices of lines visible in [0, viewport_height_px] at elapsed_sec.
    [[nodiscard]] static std::vector<std::size_t> sample_visible_lines(
        const CreditsRollOutput& roll,
        float elapsed_sec,
        float scroll_speed_px_per_sec,
        float viewport_height_px = 480.0f);

private:
    struct LocaleTriple {
        std::string zh_cn;
        std::string en_us;
        std::string ja_jp;
    };

    static std::string normalize_key(std::string_view raw);
    static float height_for_kind(CreditsEntryKind kind, const CreditsRollConfig& cfg) noexcept;
    [[nodiscard]] const std::string* lookup_translation(const std::string& norm_key,
                                                          CreditsLocale locale) const noexcept;
    void seed_defaults();

    std::unordered_map<std::string, LocaleTriple> table_{};
};

} // namespace vj::l10n

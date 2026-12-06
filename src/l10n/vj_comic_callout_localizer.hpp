#pragma once

#include "vj_l10n.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>

namespace vj::l10n {

enum class CalloutLocale : uint8_t {
    ZhCn = 0u,
    EnUs = 1u,
    JaJp = 2u
};

struct CalloutDefinition {
    std::string key;
    std::string zh_cn;
    std::string en_us;
    std::string ja_jp;
    ComicPaletteToken palette = ComicPaletteToken::VfxGold;
    OverlayScope scope = OverlayScope::FunctionalMenu;
};

struct LocalizedCallout {
    std::string key;
    std::string text;
    ComicPaletteToken palette = ComicPaletteToken::DialogueWhite;
    uint32_t fill_rgba = static_cast<uint32_t>(ComicPaletteToken::DialogueWhite);
    uint32_t outline_rgba = static_cast<uint32_t>(ComicPaletteToken::OutlineBlack);
    OverlayScope scope = OverlayScope::FunctionalMenu;
    bool found = false;
    bool skipped_stylized_art = false;
};

[[nodiscard]] std::string_view callout_locale_code(CalloutLocale locale) noexcept;
[[nodiscard]] CalloutLocale parse_callout_locale(std::string_view code) noexcept;
[[nodiscard]] std::string normalize_callout_key(std::string_view raw_key);

// Clean-room trilingual comic callout helper translating combat & rank callouts
// while respecting DEC-022 OverlayScope::StylizedArtSkip and ComicPaletteToken colors.
class ComicCalloutLocalizer {
public:
    ComicCalloutLocalizer();

    void set_locale(CalloutLocale locale) noexcept { locale_ = locale; }
    [[nodiscard]] CalloutLocale locale() const noexcept { return locale_; }

    void set_skip_stylized_art(bool skip) noexcept { skip_stylized_art_ = skip; }
    [[nodiscard]] bool skip_stylized_art() const noexcept { return skip_stylized_art_; }

    void register_callout(const CalloutDefinition& def);
    [[nodiscard]] bool has_callout(std::string_view raw_key) const;
    [[nodiscard]] size_t entry_count() const noexcept { return entries_.size(); }

    [[nodiscard]] LocalizedCallout resolve(std::string_view raw_key) noexcept;
    [[nodiscard]] LocalizedCallout resolve_for(std::string_view raw_key, CalloutLocale locale) noexcept;

    [[nodiscard]] uint64_t resolved_count() const noexcept { return resolved_count_; }
    [[nodiscard]] uint64_t skipped_stylized_count() const noexcept { return skipped_stylized_count_; }
    [[nodiscard]] uint64_t miss_count() const noexcept { return miss_count_; }
    void reset_counters() noexcept;

private:
    void populate_defaults();

    CalloutLocale locale_ = CalloutLocale::ZhCn;
    bool skip_stylized_art_ = true; // DEC-022 default: keep original stylized title/logo art untouched
    std::unordered_map<std::string, CalloutDefinition> entries_{};
    uint64_t resolved_count_ = 0u;
    uint64_t skipped_stylized_count_ = 0u;
    uint64_t miss_count_ = 0u;
};

} // namespace vj::l10n

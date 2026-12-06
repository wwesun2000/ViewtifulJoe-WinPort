#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vj::l10n {

enum class ComicRunColor : uint8_t {
    DialogueWhite = 0u,
    HeroRed       = 1u,
    VfxGold       = 2u,
    AlertYellow   = 3u,
    SystemCyan    = 4u
};

struct RubyStripOptions {
    bool preserve_page_tags  = false; // Keeps <04> page markers if true
    bool strip_aozora_ruby   = true;  // Strips ｜漢字《かんじ》 and {漢字|かんじ}
    bool strip_xml_ruby_tags = true;  // Strips <RUBY=base|rt> and <COLOR=...>/<VFX>
};

struct ComicColorRun {
    std::string   text{};
    ComicRunColor color           = ComicRunColor::DialogueWhite;
    bool          is_vfx_gradient = false;
};

// Strips Japanese furigana/ruby tags (<RUBY=base|rt>, {base|rt}, ｜base《rt》) and inline style tags
// (<COLOR=...>, </COLOR>, [VFX], [/VFX], <04>) while preserving clean base text.
[[nodiscard]] std::string strip_ruby_and_style_tags(
    std::string_view input,
    RubyStripOptions opts = {}
);

// Normalizes stripped text for dictionary lookup: collapses ASCII & U+3000 whitespace,
// folds fullwidth ASCII alphanumerics/punctuation to canonical forms, and trims edges.
[[nodiscard]] std::string normalize_for_dict_lookup(std::string_view input);

// Splits inline <COLOR=RED/GOLD/CYAN/YELLOW/WHITE>...</COLOR> and [VFX]...[/VFX] spans
// into flat styled runs with nested-tag stack support and malformed-tag fallback safety.
[[nodiscard]] std::vector<ComicColorRun> split_comic_color_runs(
    std::string_view input,
    ComicRunColor default_color = ComicRunColor::DialogueWhite
);

// Validates UTF-8 sequences and safely replaces stray Shift-JIS / invalid lead bytes
// with U+FFFD or preserved ASCII so mixed-encoding input never crashes downstream parsers.
[[nodiscard]] bool is_valid_utf8(std::string_view bytes) noexcept;
[[nodiscard]] std::string sanitize_mixed_encoding_to_utf8(std::string_view raw_bytes);

} // namespace vj::l10n

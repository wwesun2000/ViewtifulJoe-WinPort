#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Shift-JIS Raw Guest Text Hook Sanitizer &
// Inline Control Code Parser (<01>..<0F>, <04> Pagination, Lookup Hash)
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct GcHook* identifiers to coexist cleanly with vj_l10n.hpp,
// vj_dialogue_parser.hpp, and vj_l10n_pipeline.hpp.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vj::l10n {

enum class GcHookControlKind : uint8_t {
    None      = 0x00u,
    Wait      = 0x01u, // <01> pause/wait for input or ticks
    Color     = 0x02u, // <02> inline color palette switch (1-byte arg)
    Shake     = 0x03u, // <03> comic speech shake emphasis
    PageSplit = 0x04u, // <04> dialogue page boundary
    Icon      = 0x07u, // <07> GameCube button / VFX icon id (1-byte arg)
    LineBreak = 0x0Au, // '\n'
    OtherCtrl = 0x0Fu  // Other <05>..<0F> inline control bytes
};

enum class GcHookColorToken : uint8_t {
    DefaultWhite = 0u,
    HeroRed      = 1u,
    VfxGold      = 2u,
    SystemCyan   = 3u,
    AlertYellow  = 4u
};

struct GcHookControlEvent {
    GcHookControlKind kind         = GcHookControlKind::None;
    uint8_t           raw_opcode   = 0u;
    uint8_t           param_byte   = 0u;
    std::size_t       page_index   = 0u;
    std::size_t       token_offset = 0u; // byte offset in page normalized_text
};

struct GcHookSanitizedPage {
    std::size_t                     page_index = 0u;
    std::vector<uint8_t>            raw_bytes{};
    std::string                     normalized_markup{}; // preserves <01>, <02:N>, <03>, <07:N>
    std::string                     plain_text{};        // control codes stripped for lookup
    GcHookColorToken                initial_color = GcHookColorToken::DefaultWhite;
    std::vector<GcHookControlEvent> events{};
    bool                            has_wait  = false;
    bool                            has_shake = false;
    uint64_t                        page_hash = 0ull;
};

struct GcHookSanitizeResult {
    std::string                      full_normalized_markup{};
    std::string                      full_plain_text{};
    std::vector<GcHookSanitizedPage> pages{};
    uint64_t                         stable_lookup_hash          = 0ull;
    std::size_t                      double_byte_sjis_count      = 0u;
    std::size_t                      halfwidth_kana_count        = 0u;
    std::size_t                      truncated_lead_byte_count   = 0u;
    std::size_t                      control_event_count         = 0u;
    bool                             terminated_by_null          = false;
};

class VjGcTextHookSanitizer {
public:
    VjGcTextHookSanitizer() = default;

    // Shift-JIS double-byte classification helpers (0x81..0x9F, 0xE0..0xEF lead; 0x40..0x7E, 0x80..0xFC trail)
    [[nodiscard]] static constexpr bool is_sjis_lead(uint8_t b) noexcept {
        return (b >= 0x81u && b <= 0x9Fu) || (b >= 0xE0u && b <= 0xEFu);
    }

    [[nodiscard]] static constexpr bool is_sjis_trail(uint8_t b) noexcept {
        return (b >= 0x40u && b <= 0x7Eu) || (b >= 0x80u && b <= 0xFCu);
    }

    [[nodiscard]] static constexpr bool is_sjis_halfwidth_kana(uint8_t b) noexcept {
        return b >= 0xA1u && b <= 0xDFu;
    }

    [[nodiscard]] static GcHookColorToken map_color_param(uint8_t param) noexcept;

    // Deterministic FNV-1a 64-bit hash over whitespace-normalized plain text.
    [[nodiscard]] static uint64_t compute_stable_lookup_hash(std::string_view plain_text) noexcept;

    // Decodes a raw guest Shift-JIS byte buffer containing inline binary control codes (0x01..0x0F).
    // Stops cleanly at 0x00 or end-of-span, never reads out-of-bounds on truncated lead bytes.
    [[nodiscard]] GcHookSanitizeResult sanitize_raw_bytes(std::span<const uint8_t> raw_bytes) const;

    // Parses an already-text-encoded script containing ASCII tags like "<01>", "<02:1>", "<03>", "<04>", "<07:2>".
    [[nodiscard]] GcHookSanitizeResult sanitize_tagged_text(std::string_view tagged_text) const;

private:
    static std::string format_hex_byte(uint8_t b);
    static void append_sjis_pair_token(uint8_t lead, uint8_t trail, std::string& out_markup, std::string& out_plain);
    static void append_halfwidth_kana_utf8(uint8_t b, std::string& out_markup, std::string& out_plain);
    static void finalize_page(GcHookSanitizedPage& page);
};

} // namespace vj::l10n

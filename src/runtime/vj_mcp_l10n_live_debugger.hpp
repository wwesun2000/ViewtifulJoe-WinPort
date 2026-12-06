#pragma once

// ============================================================================
// Viewtiful Joe WinPort — MCP Live Localization, StylizedArtSkip & Safe-Box Debugger
// Standalone C++20, zero external JSON deps, zero Win32 header dependency.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vj::mcp {

enum class L10nDbgItemKind : uint8_t {
    Dialogue = 0u,
    Callout  = 1u
};

enum class L10nDbgSkipReason : uint8_t {
    None            = 0u,
    StylizedArtSkip = 1u,
    EmptyPayload    = 2u
};

struct L10nDbgSafeBox {
    float left   = 32.0f;
    float top    = 16.0f;
    float right  = 608.0f;
    float bottom = 464.0f;
};

struct L10nDbgSubmission {
    uint32_t        frame_index         = 0u;
    L10nDbgItemKind kind                = L10nDbgItemKind::Dialogue;
    std::string     raw_key;
    std::string     localized_text;
    size_t          requested_page_idx  = 0u;
    float           requested_x         = 0.0f;
    float           requested_y         = 0.0f;
    float           box_width           = 0.0f;
    float           box_height          = 0.0f;
};

struct L10nDbgEvent {
    uint64_t          seq_id             = 0ull;
    uint32_t          frame_index        = 0u;
    L10nDbgItemKind   kind               = L10nDbgItemKind::Dialogue;
    bool              emitted            = false;
    L10nDbgSkipReason skip_reason        = L10nDbgSkipReason::None;
    std::string       raw_key;
    std::string       localized_text;
    size_t            total_pages        = 1u;
    size_t            active_page_index  = 0u;
    bool              page_clamped       = false;
    float             requested_x        = 0.0f;
    float             requested_y        = 0.0f;
    float             clamped_x          = 0.0f;
    float             clamped_y          = 0.0f;
    float             delta_x            = 0.0f;
    float             delta_y            = 0.0f;
    float             box_width          = 0.0f;
    float             box_height         = 0.0f;
    bool              clamped_to_safebox = false;
    bool              overflow_alert     = false;
};

struct L10nDbgStats {
    uint64_t total_submissions    = 0ull;
    uint64_t dialogues_emitted    = 0ull;
    uint64_t callouts_emitted     = 0ull;
    uint64_t stylized_art_skipped = 0ull;
    uint64_t empty_skipped        = 0ull;
    uint64_t safebox_clamped      = 0ull;
    uint64_t overflow_alerts      = 0ull;
    size_t   active_page_cursor   = 0u;
    size_t   active_total_pages   = 1u;
    size_t   stored_events        = 0u;
};

class VjMcpL10nLiveDebugger {
public:
    static constexpr size_t kDefaultMaxEvents = 256u;

    explicit VjMcpL10nLiveDebugger(
        const L10nDbgSafeBox& safe_box = L10nDbgSafeBox{},
        size_t max_events              = kDefaultMaxEvents
    );

    void reset() noexcept;
    void set_safe_box(const L10nDbgSafeBox& box) noexcept { safe_box_ = box; }
    [[nodiscard]] const L10nDbgSafeBox& safe_box() const noexcept { return safe_box_; }

    void set_skip_stylized_art(bool enabled) noexcept { skip_stylized_art_ = enabled; }
    [[nodiscard]] bool skip_stylized_art() const noexcept { return skip_stylized_art_; }

    void add_stylized_art_token(std::string_view token);
    [[nodiscard]] bool is_stylized_art_token(std::string_view raw_key) const;

    // Counts pages delimited by "<04>" control tag (at least 1 page).
    [[nodiscard]] static size_t count_ctrl04_pages(std::string_view text) noexcept;

    // Records a live localized dialogue or callout submission and returns the evaluated event.
    [[nodiscard]] L10nDbgEvent record_submission(const L10nDbgSubmission& sub);

    // Explicit active <04> page cursor controls for the current dialogue.
    bool advance_active_page() noexcept;
    void set_active_page_cursor(size_t page_index) noexcept;
    [[nodiscard]] size_t active_page_cursor() const noexcept { return active_page_cursor_; }
    [[nodiscard]] size_t active_total_pages() const noexcept { return active_total_pages_; }

    [[nodiscard]] const std::vector<L10nDbgEvent>& events() const noexcept { return events_; }
    [[nodiscard]] L10nDbgStats stats() const noexcept;

    [[nodiscard]] static std::string kind_to_string(L10nDbgItemKind kind) noexcept;
    [[nodiscard]] static std::string skip_reason_to_string(L10nDbgSkipReason reason) noexcept;
    [[nodiscard]] std::string export_diagnostics_json(size_t max_entries = 64u) const;

private:
    static std::string normalize_token(std::string_view raw);
    static std::string json_escape(std::string_view raw);
    static std::string format_float(float val);

    L10nDbgSafeBox            safe_box_{};
    size_t                    max_events_           = kDefaultMaxEvents;
    bool                      skip_stylized_art_    = true;
    std::vector<std::string>  stylized_art_tokens_;
    std::vector<L10nDbgEvent> events_;

    uint64_t next_seq_id_          = 1ull;
    uint64_t total_submissions_    = 0ull;
    uint64_t dialogues_emitted_    = 0ull;
    uint64_t callouts_emitted_     = 0ull;
    uint64_t stylized_art_skipped_ = 0ull;
    uint64_t empty_skipped_        = 0ull;
    uint64_t safebox_clamped_      = 0ull;
    uint64_t overflow_alerts_      = 0ull;
    size_t   active_page_cursor_   = 0u;
    size_t   active_total_pages_   = 1u;
};

} // namespace vj::mcp

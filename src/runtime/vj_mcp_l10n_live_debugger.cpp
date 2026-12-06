#include "vj_mcp_l10n_live_debugger.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace vj::mcp {

VjMcpL10nLiveDebugger::VjMcpL10nLiveDebugger(
    const L10nDbgSafeBox& safe_box,
    size_t max_events
)
    : safe_box_(safe_box),
      max_events_(max_events > 0u ? max_events : 1u) {
    // Default DEC-022 stylized art tokens
    stylized_art_tokens_.push_back("NEW GAME");
    stylized_art_tokens_.push_back("PRESS START");
    stylized_art_tokens_.push_back("SWEET MODE");
}

void VjMcpL10nLiveDebugger::reset() noexcept {
    events_.clear();
    next_seq_id_          = 1ull;
    total_submissions_    = 0ull;
    dialogues_emitted_    = 0ull;
    callouts_emitted_     = 0ull;
    stylized_art_skipped_ = 0ull;
    empty_skipped_        = 0ull;
    safebox_clamped_      = 0ull;
    overflow_alerts_      = 0ull;
    active_page_cursor_   = 0u;
    active_total_pages_   = 1u;
}

void VjMcpL10nLiveDebugger::add_stylized_art_token(std::string_view token) {
    const std::string norm = normalize_token(token);
    if (norm.empty()) {
        return;
    }
    if (std::find(stylized_art_tokens_.begin(), stylized_art_tokens_.end(), norm) == stylized_art_tokens_.end()) {
        stylized_art_tokens_.push_back(norm);
    }
}

bool VjMcpL10nLiveDebugger::is_stylized_art_token(std::string_view raw_key) const {
    const std::string norm = normalize_token(raw_key);
    if (norm.empty()) {
        return false;
    }
    return std::find(stylized_art_tokens_.begin(), stylized_art_tokens_.end(), norm) != stylized_art_tokens_.end();
}

size_t VjMcpL10nLiveDebugger::count_ctrl04_pages(std::string_view text) noexcept {
    size_t pages = 1u;
    size_t pos   = 0u;
    constexpr std::string_view kPageTag = "<04>";
    while ((pos = text.find(kPageTag, pos)) != std::string_view::npos) {
        pages += 1u;
        pos += kPageTag.size();
    }
    return pages;
}

L10nDbgEvent VjMcpL10nLiveDebugger::record_submission(const L10nDbgSubmission& sub) {
    total_submissions_ += 1ull;

    L10nDbgEvent ev{};
    ev.seq_id      = next_seq_id_++;
    ev.frame_index = sub.frame_index;
    ev.kind        = sub.kind;
    ev.raw_key     = sub.raw_key;
    ev.requested_x = sub.requested_x;
    ev.requested_y = sub.requested_y;
    ev.box_width   = (sub.box_width >= 0.0f) ? sub.box_width : 0.0f;
    ev.box_height  = (sub.box_height >= 0.0f) ? sub.box_height : 0.0f;

    if (skip_stylized_art_ && is_stylized_art_token(sub.raw_key)) {
        ev.emitted     = false;
        ev.skip_reason = L10nDbgSkipReason::StylizedArtSkip;
        stylized_art_skipped_ += 1ull;
    } else if (sub.localized_text.empty()) {
        ev.emitted     = false;
        ev.skip_reason = L10nDbgSkipReason::EmptyPayload;
        empty_skipped_ += 1ull;
    } else {
        ev.emitted        = true;
        ev.skip_reason    = L10nDbgSkipReason::None;
        ev.localized_text = sub.localized_text;
        ev.total_pages    = count_ctrl04_pages(sub.localized_text);

        if (sub.requested_page_idx >= ev.total_pages) {
            ev.active_page_index = ev.total_pages - 1u;
            ev.page_clamped      = true;
        } else {
            ev.active_page_index = sub.requested_page_idx;
            ev.page_clamped      = false;
        }

        if (sub.kind == L10nDbgItemKind::Dialogue) {
            dialogues_emitted_ += 1ull;
            active_total_pages_ = ev.total_pages;
            active_page_cursor_ = ev.active_page_index;
        } else {
            callouts_emitted_ += 1ull;
        }

        const float safe_w = std::max<float>(0.0f, safe_box_.right - safe_box_.left);
        const float safe_h = std::max<float>(0.0f, safe_box_.bottom - safe_box_.top);

        const float max_x = std::max<float>(safe_box_.left, safe_box_.right - ev.box_width);
        const float max_y = std::max<float>(safe_box_.top, safe_box_.bottom - ev.box_height);

        ev.clamped_x = std::clamp<float>(ev.requested_x, safe_box_.left, max_x);
        ev.clamped_y = std::clamp<float>(ev.requested_y, safe_box_.top, max_y);
        ev.delta_x   = ev.clamped_x - ev.requested_x;
        ev.delta_y   = ev.clamped_y - ev.requested_y;

        constexpr float kEps = 1e-4f;
        ev.clamped_to_safebox = (std::fabs(ev.delta_x) > kEps) || (std::fabs(ev.delta_y) > kEps);
        const bool exceeds_safe_span = (ev.box_width > safe_w + kEps) || (ev.box_height > safe_h + kEps);
        ev.overflow_alert = exceeds_safe_span || ev.clamped_to_safebox;

        if (ev.clamped_to_safebox) {
            safebox_clamped_ += 1ull;
        }
        if (ev.overflow_alert) {
            overflow_alerts_ += 1ull;
        }
    }

    if (events_.size() >= max_events_) {
        events_.erase(events_.begin());
    }
    events_.push_back(ev);
    return ev;
}

bool VjMcpL10nLiveDebugger::advance_active_page() noexcept {
    if ((active_page_cursor_ + 1u) < active_total_pages_) {
        active_page_cursor_ += 1u;
        return true;
    }
    return false;
}

void VjMcpL10nLiveDebugger::set_active_page_cursor(size_t page_index) noexcept {
    if (active_total_pages_ == 0u) {
        active_page_cursor_ = 0u;
        return;
    }
    active_page_cursor_ = (page_index < active_total_pages_) ? page_index : (active_total_pages_ - 1u);
}

L10nDbgStats VjMcpL10nLiveDebugger::stats() const noexcept {
    L10nDbgStats s{};
    s.total_submissions    = total_submissions_;
    s.dialogues_emitted    = dialogues_emitted_;
    s.callouts_emitted     = callouts_emitted_;
    s.stylized_art_skipped = stylized_art_skipped_;
    s.empty_skipped        = empty_skipped_;
    s.safebox_clamped      = safebox_clamped_;
    s.overflow_alerts      = overflow_alerts_;
    s.active_page_cursor   = active_page_cursor_;
    s.active_total_pages   = active_total_pages_;
    s.stored_events        = events_.size();
    return s;
}

std::string VjMcpL10nLiveDebugger::kind_to_string(L10nDbgItemKind kind) noexcept {
    switch (kind) {
        case L10nDbgItemKind::Dialogue: return "dialogue";
        case L10nDbgItemKind::Callout:  return "callout";
        default:                        return "unknown";
    }
}

std::string VjMcpL10nLiveDebugger::skip_reason_to_string(L10nDbgSkipReason reason) noexcept {
    switch (reason) {
        case L10nDbgSkipReason::StylizedArtSkip: return "StylizedArtSkip";
        case L10nDbgSkipReason::EmptyPayload:    return "EmptyPayload";
        case L10nDbgSkipReason::None:
        default:                                 return "None";
    }
}

std::string VjMcpL10nLiveDebugger::export_diagnostics_json(size_t max_entries) const {
    const size_t total = events_.size();
    const size_t start = (max_entries > 0u && total > max_entries) ? (total - max_entries) : 0u;

    std::string out;
    out.reserve(512u + (total - start) * 240u);
    out += "{";
    out += "\"safe_box\":{";
    out += "\"left\":" + format_float(safe_box_.left) + ",";
    out += "\"top\":" + format_float(safe_box_.top) + ",";
    out += "\"right\":" + format_float(safe_box_.right) + ",";
    out += "\"bottom\":" + format_float(safe_box_.bottom) + "},";
    out += "\"stats\":{";
    out += "\"total_submissions\":" + std::to_string(total_submissions_) + ",";
    out += "\"dialogues_emitted\":" + std::to_string(dialogues_emitted_) + ",";
    out += "\"callouts_emitted\":" + std::to_string(callouts_emitted_) + ",";
    out += "\"stylized_art_skipped\":" + std::to_string(stylized_art_skipped_) + ",";
    out += "\"safebox_clamped\":" + std::to_string(safebox_clamped_) + ",";
    out += "\"overflow_alerts\":" + std::to_string(overflow_alerts_) + ",";
    out += "\"active_page_cursor\":" + std::to_string(active_page_cursor_) + ",";
    out += "\"active_total_pages\":" + std::to_string(active_total_pages_);
    out += "},";
    out += "\"events\":[";
    for (size_t i = start; i < total; ++i) {
        const auto& ev = events_[i];
        if (i > start) {
            out += ",";
        }
        out += "{";
        out += "\"seq_id\":" + std::to_string(ev.seq_id) + ",";
        out += "\"frame_index\":" + std::to_string(ev.frame_index) + ",";
        out += "\"kind\":\"" + kind_to_string(ev.kind) + "\",";
        out += "\"emitted\":" + std::string(ev.emitted ? "true" : "false") + ",";
        out += "\"skip_reason\":\"" + skip_reason_to_string(ev.skip_reason) + "\",";
        out += "\"raw_key\":\"" + json_escape(ev.raw_key) + "\",";
        out += "\"total_pages\":" + std::to_string(ev.total_pages) + ",";
        out += "\"active_page_index\":" + std::to_string(ev.active_page_index) + ",";
        out += "\"delta_x\":" + format_float(ev.delta_x) + ",";
        out += "\"delta_y\":" + format_float(ev.delta_y) + ",";
        out += "\"clamped_to_safebox\":" + std::string(ev.clamped_to_safebox ? "true" : "false") + ",";
        out += "\"overflow_alert\":" + std::string(ev.overflow_alert ? "true" : "false");
        out += "}";
    }
    out += "]}";
    return out;
}

std::string VjMcpL10nLiveDebugger::normalize_token(std::string_view raw) {
    std::string out;
    out.reserve(raw.size());
    bool prev_space = true;
    for (const char ch : raw) {
        const unsigned char uch = static_cast<unsigned char>(ch);
        if (std::isspace(uch) != 0) {
            if (!prev_space) {
                out.push_back(' ');
                prev_space = true;
            }
        } else {
            out.push_back(static_cast<char>(std::toupper(uch)));
            prev_space = false;
        }
    }
    if (!out.empty() && out.back() == ' ') {
        out.pop_back();
    }
    return out;
}

std::string VjMcpL10nLiveDebugger::json_escape(std::string_view raw) {
    std::string out;
    out.reserve(raw.size() + 8u);
    for (const char ch : raw) {
        switch (ch) {
            case '\"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b";  break;
            case '\f': out += "\\f";  break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default: {
                const unsigned char uch = static_cast<unsigned char>(ch);
                if (uch < 0x20u) {
                    char buf[8]{};
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(uch));
                    out += buf;
                } else {
                    out.push_back(ch);
                }
                break;
            }
        }
    }
    return out;
}

std::string VjMcpL10nLiveDebugger::format_float(float val) {
    if (!std::isfinite(val)) {
        return "0.0";
    }
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(val));
    return std::string(buf);
}

} // namespace vj::mcp

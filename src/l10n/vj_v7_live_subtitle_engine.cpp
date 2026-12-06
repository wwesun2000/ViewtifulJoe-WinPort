#include "vj_v7_live_subtitle_engine.hpp"

#include <algorithm>
#include <cmath>

namespace vj::l10n {

VjV7LiveSubtitleEngine::VjV7LiveSubtitleEngine(const VjV3BridgeConfig& cfg) noexcept : bridge_(cfg) {}

size_t VjV7LiveSubtitleEngine::utf8_codepoint_len(unsigned char lead) noexcept {
    if ((lead & 0x80u) == 0u) return 1u;
    if ((lead & 0xE0u) == 0xC0u) return 2u;
    if ((lead & 0xF0u) == 0xE0u) return 3u;
    if ((lead & 0xF8u) == 0xF0u) return 4u;
    return 1u;
}

size_t VjV7LiveSubtitleEngine::display_width_of_cp(const std::string& cp) noexcept {
    return (cp.size() >= 3u) ? 2u : 1u;
}

bool VjV7LiveSubtitleEngine::is_kinsoku_no_start(const std::string& cp) noexcept {
    return cp == "\xE3\x80\x82" || // 。
           cp == "\xE3\x80\x81" || // 、
           cp == "\xEF\xBC\x81" || // ！
           cp == "\xEF\xBC\x9F" || // ？
           cp == "\xE3\x80\x8F" || // 』
           cp == "\xE3\x80\x91" || // 】
           cp == "," || cp == "." || cp == "!" || cp == "?";
}

std::vector<std::string> VjV7LiveSubtitleEngine::split_pages(const std::string& utf8_text) {
    std::vector<std::string> pages;
    const std::string delim = "<04>";
    size_t start = 0u;
    while (true) {
        const size_t pos = utf8_text.find(delim, start);
        if (pos == std::string::npos) {
            pages.push_back(utf8_text.substr(start));
            break;
        }
        pages.push_back(utf8_text.substr(start, pos - start));
        start = pos + delim.size();
    }
    if (pages.empty()) pages.emplace_back("");
    return pages;
}

std::vector<std::string> VjV7LiveSubtitleEngine::wrap_kinsoku_lines(const std::string& utf8_page, size_t max_display_cols) {
    std::vector<std::string> cps;
    for (size_t i = 0u; i < utf8_page.size(); ) {
        const size_t len = std::min(utf8_codepoint_len(static_cast<unsigned char>(utf8_page[i])), utf8_page.size() - i);
        cps.push_back(utf8_page.substr(i, len));
        i += len;
    }

    std::vector<std::string> lines;
    std::string cur;
    size_t cur_w = 0u;
    for (size_t i = 0u; i < cps.size(); ++i) {
        const std::string& cp = cps[i];
        if (cp == "\n") {
            lines.push_back(cur);
            cur.clear();
            cur_w = 0u;
            continue;
        }
        const size_t w = display_width_of_cp(cp);
        if (cur_w > 0u && cur_w + w > max_display_cols) {
            if (is_kinsoku_no_start(cp)) {
                // Keep punctuation attached to end of current line instead of orphaning on next line
                cur += cp;
                lines.push_back(cur);
                cur.clear();
                cur_w = 0u;
                continue;
            }
            lines.push_back(cur);
            cur = cp;
            cur_w = w;
        } else {
            cur += cp;
            cur_w += w;
        }
    }
    if (!cur.empty() || lines.empty()) {
        lines.push_back(cur);
    }
    return lines;
}

VjV7SubtitleFrameOutput VjV7LiveSubtitleEngine::build_frame_commands(
    const VjV3LiveTelemetrySample& telemetry,
    const std::string& observed_utf8_text,
    uint32_t requested_page_index,
    size_t max_display_cols
) const {
    const auto emission = bridge_.observe_telemetry(telemetry);
    VjV7SubtitleFrameOutput out{};
    out.phase = emission.phase;
    out.zero_center_overlap = emission.zero_center_demo_overlap;

    const auto pages = split_pages(observed_utf8_text);
    const uint32_t total_pages = static_cast<uint32_t>(pages.size());
    const uint32_t page_idx = std::min(requested_page_index, total_pages - 1u);
    const auto wrapped = wrap_kinsoku_lines(pages[page_idx], max_display_cols);

    for (const auto& cue : emission.cues) {
        VjV7ComicPlaqueDrawCmd cmd{};
        cmd.dict_key = cue.dict_key;
        cmd.wrapped_lines = wrapped;
        cmd.current_page_index = page_idx;
        cmd.total_pages = total_pages;
        cmd.text_rgba = cue.fill_rgba;
        cmd.outline_rgba = cue.outline_rgba;
        cmd.plaque_bg_rgba = 0x101014D8u;
        cmd.safe_box = cue.safe_box;
        cmd.plaque_rect = {cue.safe_box.logical_x, cue.safe_box.logical_y, cue.safe_box.logical_w, cue.safe_box.logical_h};
        cmd.backend = telemetry.backend;
        if (VjV3LiveCombatL10nBridge::intersects_center_demo_zone(cmd.safe_box)) {
            out.zero_center_overlap = false;
        }
        out.draw_commands.push_back(std::move(cmd));
    }
    return out;
}

bool VjV7LiveSubtitleEngine::verify_dual_backend_parity(
    const VjV7SubtitleFrameOutput& vk,
    const VjV7SubtitleFrameOutput& d3d
) noexcept {
    if (vk.phase != d3d.phase || vk.zero_center_overlap != d3d.zero_center_overlap ||
        vk.draw_commands.size() != d3d.draw_commands.size()) {
        return false;
    }
    for (size_t i = 0u; i < vk.draw_commands.size(); ++i) {
        const auto& a = vk.draw_commands[i];
        const auto& b = d3d.draw_commands[i];
        if (a.dict_key != b.dict_key || a.wrapped_lines != b.wrapped_lines ||
            a.text_rgba != b.text_rgba || a.plaque_bg_rgba != b.plaque_bg_rgba ||
            std::fabs(a.plaque_rect.x - b.plaque_rect.x) > 1e-4f ||
            std::fabs(a.plaque_rect.y - b.plaque_rect.y) > 1e-4f) {
            return false;
        }
    }
    return true;
}

} // namespace vj::l10n

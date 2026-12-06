#include "vj_l10n_enhancements.hpp"
#include "vj_launcher_layout.hpp"

#include <cassert>
#include <iostream>
#include <string>
#include <vector>

using namespace vj::l10n_ext;

static std::vector<std::string> split_lines(const std::string& s) {
    std::vector<std::string> out;
    size_t pos = 0u;
    while (pos <= s.size()) {
        const size_t nl = s.find('\n', pos);
        if (nl == std::string::npos) {
            out.push_back(s.substr(pos));
            break;
        }
        out.push_back(s.substr(pos, nl - pos));
        pos = nl + 1u;
    }
    return out;
}

int main() {
    // 1. Line-start forbidden punctuation (Chinese + Japanese small kana & prolonged mark)
    {
        const std::string text = "红侠乔伊变身时刻到了。」";
        const std::string wrapped = wrap_text_kinsoku_enhanced(text, 18u);
        auto lines = split_lines(wrapped);
        for (const auto& ln : lines) {
            if (!ln.empty()) {
                size_t idx = 0u, n = 0u;
                const uint32_t first_cp = next_utf8_cp_safe(ln, idx, n);
                assert(!cp_no_line_start(first_cp));
            }
        }
        assert(cp_no_line_start(0x30FCu)); // ー
        assert(cp_no_line_start(0x3063u)); // っ
    }

    // 2. Line-end forbidden openers (「『（【 must NOT be stranded at line end)
    {
        const std::string text = "准备启动「红侠乔伊」";
        const std::string wrapped = wrap_text_kinsoku_enhanced(text, 10u);
        auto lines = split_lines(wrapped);
        assert(lines.size() >= 2u);
        // First line must NOT end with 「
        assert(lines[0].find("「") == std::string::npos);
        assert(lines[1].rfind("「", 0) == 0);
    }

    // 3. Overlong ASCII word exceeding max_cols (must not underflow or hang)
    {
        const std::string text = "GO VIEWTIFULJOEREVIVALJPN!";
        const std::string wrapped = wrap_text_kinsoku_enhanced(text, 12u);
        assert(!wrapped.empty());
        assert(wrapped.find('\n') != std::string::npos);
    }

    // 4. 4-byte UTF-8 emoji/CJK Extension B safety & CRLF stripping
    {
        const std::string s4 = "\xF0\x9F\x8E\xAC\r\n测试"; // 🎬 + CRLF + 测试
        const std::string wrapped = wrap_text_kinsoku_enhanced(s4, 16u);
        assert(wrapped.find('\r') == std::string::npos);
        assert(display_cols("\xF0\x9F\x8E\xAC") == 2u);
    }

    // 5. Multi-page <04> splitting
    {
        const auto pages = split_pages("第一页内容<04>第二页内容<04>第三页");
        assert(pages.size() == 3u && pages[0] == "第一页内容" && pages[2] == "第三页");
    }

    // 6. Aspect-aware 4:3 and 16:9 safe-box clamping (512x448 logical canvas)
    {
        const SafeBoxRect b43  = clamp_to_aspect_safe_box(450.0f, 420.0f, 200.0f, 80.0f, 4.0f / 3.0f);
        const SafeBoxRect b169 = clamp_to_aspect_safe_box(-50.0f, 0.0f, 200.0f, 80.0f, 16.0f / 9.0f);
        assert(b43.x >= 16.0f && b43.x + b43.w <= 496.0f && b43.y + b43.h <= 432.0f);
        assert(b169.x >= 16.0f && b169.y >= 16.0f);
    }

    // 7. Compile-time + runtime check of 1040x680 zero-motion static launcher layout
    {
        assert(vj::launcher::validate_static_launcher_layout());
        assert(vj::launcher::kLauncherControls.size() == 27u);
    }

    std::cout << "TEST_L10N_KINSOKU_PASS assertions=7/7\n";
    return 0;
}

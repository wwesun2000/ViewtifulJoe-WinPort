#include "vj_comic_bubble_fitter.hpp"

#include <cmath>
#include <iostream>
#include <string>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check_impl(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "FAIL line " << line << ": " << expr << "\n";
    }
}

#define VJ_EXPECT(expr) check_impl((expr), #expr, __LINE__)

void test_safe_bounds_across_aspect_ratios() {
    using namespace vj::l10n;
    const auto b43  = VjComicBubbleFitter::compute_safe_bounds(BubbleAspectMode::Ratio4x3);
    const auto b169 = VjComicBubbleFitter::compute_safe_bounds(BubbleAspectMode::Ratio16x9);
    const auto b219 = VjComicBubbleFitter::compute_safe_bounds(BubbleAspectMode::Ratio21x9);

    VJ_EXPECT(b43.canvas_w == 640.0f);
    VJ_EXPECT(b169.canvas_w == 854.0f);
    VJ_EXPECT(b219.canvas_w == 1120.0f);
    VJ_EXPECT(b169.margin_left > b43.margin_left);
    VJ_EXPECT(b219.margin_left > b169.margin_left);
    VJ_EXPECT(b43.margin_bottom >= 40.0f); // bottom film-sprocket safe margin
    VJ_EXPECT(b219.width <= 800.0f);       // stays inside central 16:9 action zone
}

void test_kinsoku_wrapping_and_column_width() {
    using namespace vj::l10n;
    // "红侠乔！" = 3 CJK chars (6 cols) + 1 fullwidth exclamation (2 cols) = 8 cols
    VJ_EXPECT(VjComicBubbleFitter::measure_display_cols("红侠乔！") == 8u);
    VJ_EXPECT(VjComicBubbleFitter::measure_display_cols("VFX Slow") == 8u);

    // Kinsoku: closing punctuation '。' must not appear at the start of line 2
    const std::string wrapped = VjComicBubbleFitter::wrap_text_kinsoku("变身开始准备好了。", 16u);
    const std::size_t nl = wrapped.find('\n');
    if (nl != std::string::npos && nl + 1u < wrapped.size()) {
        VJ_EXPECT(wrapped.substr(nl + 1u, 3u) != "。");
    } else {
        // Hung on line 1 without orphan line 2
        VJ_EXPECT(wrapped.find("。") != std::string::npos);
    }

    // Opening bracket '「' should push to next line instead of stranding at line end
    const std::string w2 = VjComicBubbleFitter::wrap_text_kinsoku("红侠乔说「冲吧」", 10u);
    VJ_EXPECT(w2.find("「\n") == std::string::npos);
}

void test_portrait_avoidance_and_safe_clamping() {
    using namespace vj::l10n;
    VjComicBubbleFitter fitter{};

    BubbleFitRequest req{};
    req.utf8_text          = "希尔维娅，快用慢动作避开导弹！";
    req.kind               = BubbleKind::SpeechBubble;
    req.aspect             = BubbleAspectMode::Ratio16x9;
    req.anchor_x           = 150.0f; // intentionally placed over left portrait
    req.anchor_y           = 360.0f;
    req.preferred_width_px = 380.0f;
    req.portrait.side      = BubblePortraitSide::Left;
    req.portrait.rect      = BubbleRect{64.0f, 260.0f, 150.0f, 176.0f};
    req.portrait.padding_px = 12.0f;

    const auto res = fitter.fit_bubble(req);
    VJ_EXPECT(res.shifted_for_portrait);
    VJ_EXPECT(!res.overlaps_portrait);
    VJ_EXPECT(res.bubble_rect.x >= req.portrait.rect.right() + req.portrait.padding_px - 0.1f);
    VJ_EXPECT(res.bubble_rect.right() <= res.safe_bounds.x + res.safe_bounds.width + 0.1f);
    VJ_EXPECT(res.bubble_rect.bottom() <= res.safe_bounds.y + res.safe_bounds.height + 0.1f);

    // Right portrait avoidance on 21:9 ultrawide
    BubbleFitRequest req_r = req;
    req_r.aspect        = BubbleAspectMode::Ratio21x9;
    req_r.anchor_x      = 920.0f;
    req_r.portrait.side = BubblePortraitSide::Right;
    req_r.portrait.rect = BubbleRect{800.0f, 260.0f, 160.0f, 176.0f};
    const auto res_r = fitter.fit_bubble(req_r);
    VJ_EXPECT(res_r.shifted_for_portrait);
    VJ_EXPECT(!res_r.overlaps_portrait);
    VJ_EXPECT(res_r.bubble_rect.right() <= req_r.portrait.rect.x - req_r.portrait.padding_px + 0.1f);
}

void test_long_text_shrink_to_fit_and_boss_banner() {
    using namespace vj::l10n;
    VjComicBubbleFitter fitter{};

    BubbleFitRequest req{};
    req.utf8_text = "电影世界的命运就掌握在你手里，红侠乔！利用慢动作、极速与特写三种VFX能力突破Six Majin的重重封锁，在胶片燃尽之前救出希尔维娅吧！";
    req.kind               = BubbleKind::NarratorBox;
    req.aspect             = BubbleAspectMode::Ratio4x3;
    req.anchor_x           = 320.0f;
    req.anchor_y           = 460.0f; // intentionally too low to trigger safe-zone clamping
    req.preferred_width_px = 360.0f;
    req.max_lines          = 3u;
    req.min_font_scale     = 0.60f;

    const auto res = fitter.fit_bubble(req);
    VJ_EXPECT(res.shrunk_to_fit);
    VJ_EXPECT(res.resolved_font_scale < 1.0f);
    VJ_EXPECT(res.resolved_font_scale >= 0.60f);
    VJ_EXPECT(res.clamped_to_safe_zone);
    VJ_EXPECT(res.bubble_rect.bottom() <= res.safe_bounds.y + res.safe_bounds.height + 0.1f);
    VJ_EXPECT(res.bubble_rect.x >= res.safe_bounds.x - 0.1f);

    // Boss intro banner
    BubbleFitRequest boss{};
    boss.utf8_text          = "火焰狮子 登场！";
    boss.kind               = BubbleKind::BossIntroBanner;
    boss.aspect             = BubbleAspectMode::Ratio16x9;
    boss.anchor_x           = 427.0f;
    boss.anchor_y           = 80.0f;
    boss.preferred_width_px = 320.0f;
    const auto bres = fitter.fit_bubble(boss);
    VJ_EXPECT(!bres.shrunk_to_fit);
    VJ_EXPECT(bres.line_count == 1u);
    VJ_EXPECT(bres.bubble_rect.y >= bres.safe_bounds.y - 0.1f);
}

} // namespace

int main() {
    test_safe_bounds_across_aspect_ratios();
    test_kinsoku_wrapping_and_column_width();
    test_portrait_avoidance_and_safe_clamping();
    test_long_text_shrink_to_fit_and_boss_banner();

    std::cout << "test_comic_bubble_fitter: " << g_assertions
              << " assertions, " << g_failures << " failures.\n";
    return g_failures == 0 ? 0 : 1;
}

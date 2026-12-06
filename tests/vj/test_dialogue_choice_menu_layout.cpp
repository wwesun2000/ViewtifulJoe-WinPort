#include "vj_dialogue_choice_menu_layout.hpp"
#include "vj_comic_bubble_fitter.hpp"

#include <cmath>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "FAIL line " << line << ": " << expr << '\n';
    }
}

#define CHECK(x) check((x), #x, __LINE__)

bool approx_eq(float a, float b, float eps = 0.05f) {
    return std::fabs(a - b) <= eps;
}

} // namespace

int main() {
    using namespace vj::l10n;
    VjDialogueChoiceMenuLayout layout;

    // 1. Safe-box computation across 4:3, 16:9, 21:9
    const auto sb43 = VjDialogueChoiceMenuLayout::compute_safe_box(ChoiceMenuAspect::Ratio4x3);
    const auto sb169 = VjDialogueChoiceMenuLayout::compute_safe_box(ChoiceMenuAspect::Ratio16x9);
    const auto sb219 = VjDialogueChoiceMenuLayout::compute_safe_box(ChoiceMenuAspect::Ratio21x9);

    CHECK(approx_eq(sb43.canvas_w, 640.0f));
    CHECK(approx_eq(sb169.canvas_w, 854.0f));
    CHECK(approx_eq(sb219.canvas_w, 1120.0f));
    CHECK(sb219.margin_left > sb169.margin_left);
    CHECK(sb169.margin_left > sb43.margin_left);
    CHECK(sb43.width > 500.0f && sb43.height > 380.0f);

    // 2. CJK/Latin display column measurement
    CHECK(VjDialogueChoiceMenuLayout::measure_display_cols("YES") == 3u);
    CHECK(VjDialogueChoiceMenuLayout::measure_display_cols("是") == 2u);
    CHECK(VjDialogueChoiceMenuLayout::measure_display_cols("购买VFX强化") == 11u);
    CHECK(VjDialogueChoiceMenuLayout::measure_display_cols("Save Slot 1 覆盖存档") == 20u);

    // 3. Long CJK string wrap balancing & kinsoku punctuation protection
    const std::string long_cjk =
        "是否消耗一万五千点V点数来立即解锁高速连击与慢动作强化的终极组合技能？";
    const std::string wrapped = VjDialogueChoiceMenuLayout::wrap_balanced_cjk(long_cjk, 26u, 4u);
    CHECK(wrapped.find('\n') != std::string::npos);

    // Split wrapped lines and verify balance (no tiny orphan trailing line) & kinsoku
    std::vector<std::string> wlines;
    std::size_t pos = 0u;
    while (pos <= wrapped.size()) {
        const std::size_t nl = wrapped.find('\n', pos);
        if (nl == std::string::npos) {
            wlines.push_back(wrapped.substr(pos));
            break;
        }
        wlines.push_back(wrapped.substr(pos, nl - pos));
        pos = nl + 1u;
    }
    CHECK(wlines.size() >= 2u && wlines.size() <= 4u);
    std::size_t min_cols = 999u;
    std::size_t max_cols = 0u;
    for (const auto& wl : wlines) {
        const std::size_t c = VjDialogueChoiceMenuLayout::measure_display_cols(wl);
        if (c < min_cols) min_cols = c;
        if (c > max_cols) max_cols = c;
    }
    CHECK((max_cols - min_cols) <= 8u); // Balanced CJK line widths
    // Closing question mark '？' must not start a line
    for (const auto& wl : wlines) {
        CHECK(wl.rfind("？", 0u) != 0u);
    }

    // 4. Option count validation (<2 or >6 rejected)
    ChoiceMenuLayoutRequest invalid_low{};
    invalid_low.options = {{"only_one", "仅此一项", "", true}};
    CHECK(!layout.compute_layout(invalid_low).valid);

    ChoiceMenuLayoutRequest invalid_high{};
    for (int i = 0; i < 7; ++i) {
        invalid_high.options.push_back({"opt_" + std::to_string(i), "选项", "", true});
    }
    CHECK(!layout.compute_layout(invalid_high).valid);

    // 5. Horizontal Yes/No prompt (2 options) — symmetric cursor placement
    ChoiceMenuLayoutRequest yes_no{};
    yes_no.preset = ChoiceMenuPreset::YesNo;
    yes_no.aspect = ChoiceMenuAspect::Ratio16x9;
    yes_no.orientation = ChoiceMenuOrientation::HorizontalRow;
    yes_no.prompt_title_utf8 = "是否覆盖已有的记忆卡存档数据？";
    yes_no.options = {
        {"yes", "是 / 确认覆盖", "", true},
        {"no",  "否 / 返回上级", "", true}
    };
    yes_no.selected_index = 1u;

    const auto r_yn = layout.compute_layout(yes_no);
    CHECK(r_yn.valid);
    CHECK(r_yn.resolved_orientation == ChoiceMenuOrientation::HorizontalRow);
    CHECK(r_yn.option_boxes.size() == 2u);
    CHECK(r_yn.all_within_safe_box);
    CHECK(r_yn.option_boxes[1u].selected);
    CHECK(!r_yn.option_boxes[0u].selected);
    // Horizontal side-by-side: option 1 is strictly to the right of option 0, same Y
    CHECK(r_yn.option_boxes[1u].slot_rect.x > r_yn.option_boxes[0u].slot_rect.right());
    CHECK(approx_eq(r_yn.option_boxes[0u].slot_rect.y, r_yn.option_boxes[1u].slot_rect.y));

    // Symmetric cursor badge distance from text edges and vertical centering
    for (const auto& ob : r_yn.option_boxes) {
        const float left_dist = ob.text_rect.x - ob.left_cursor_rect.right();
        const float right_dist = ob.right_cursor_rect.x - ob.text_rect.right();
        CHECK(approx_eq(left_dist, right_dist, 0.25f));
        CHECK(approx_eq(ob.left_cursor_rect.center_y(), ob.right_cursor_rect.center_y(), 0.25f));
        CHECK(approx_eq(ob.left_cursor_rect.center_y(), ob.slot_rect.center_y(), 0.25f));
    }

    // 6. Shop Buy vertical menu (4 options) on 4:3 safe box
    ChoiceMenuLayoutRequest shop{};
    shop.preset = ChoiceMenuPreset::ShopBuy;
    shop.aspect = ChoiceMenuAspect::Ratio4x3;
    shop.orientation = ChoiceMenuOrientation::VerticalStack;
    shop.prompt_title_utf8 = "电源商店：选择要购买的强化招式";
    shop.options = {
        {"slide",   "滑铲攻击 Sliding Kick",    "2000 V", true},
        {"redhot",  "赤热飞踢 Red Hot Kick",    "3500 V", true},
        {"voomer",  "回旋镖 Voomerang 强化版",  "5000 V", true},
        {"cancel",  "暂不购买并返回",           "",       true}
    };
    shop.selected_index = 2u;

    const auto r_shop = layout.compute_layout(shop);
    CHECK(r_shop.valid);
    CHECK(r_shop.option_boxes.size() == 4u);
    CHECK(r_shop.all_within_safe_box);
    CHECK(approx_eq(r_shop.panel_rect.center_x(), r_shop.safe_box.x + r_shop.safe_box.width * 0.5f, 0.5f));
    // Vertical ordering strictly monotonic without overlap
    for (std::size_t i = 1u; i < r_shop.option_boxes.size(); ++i) {
        CHECK(r_shop.option_boxes[i].slot_rect.y >= r_shop.option_boxes[i - 1u].slot_rect.bottom() - 0.01f);
    }
    // Active cursor matches selected option
    CHECK(approx_eq(r_shop.active_left_cursor.y, r_shop.option_boxes[2u].left_cursor_rect.y));
    CHECK(approx_eq(r_shop.active_right_cursor.x, r_shop.option_boxes[2u].right_cursor_rect.x));

    // 7. Maximum 6 options with long CJK labels on 21:9 ultrawide — shrink-to-fit & safe containment
    ChoiceMenuLayoutRequest save6{};
    save6.preset = ChoiceMenuPreset::SaveOverwrite;
    save6.aspect = ChoiceMenuAspect::Ratio21x9;
    save6.orientation = ChoiceMenuOrientation::VerticalStack;
    save6.preferred_width_px = 1400.0f; // Intentionally oversized to trigger safe-box clamping
    save6.prompt_title_utf8 = "请选择要覆盖保存的电影胶片存档槽位（覆盖后原进度将无法恢复）";
    for (int i = 1; i <= 6; ++i) {
        save6.options.push_back({
            "slot_" + std::to_string(i),
            "存档槽位 " + std::to_string(i) + "：第" + std::to_string(i) +
                "幕 剧场激战 英雄难度 剩余生命五格 与全收集进度保存确认",
            "SLOT " + std::to_string(i),
            true
        });
    }
    save6.selected_index = 99u; // Out of range should safely clamp to 0

    const auto r_save6 = layout.compute_layout(save6);
    CHECK(r_save6.valid);
    CHECK(r_save6.option_boxes.size() == 6u);
    CHECK(r_save6.selected_index == 0u);
    CHECK(r_save6.clamped_to_safe_box);
    CHECK(r_save6.all_within_safe_box);
    CHECK(VjDialogueChoiceMenuLayout::rect_inside_safe_box(r_save6.panel_rect, r_save6.safe_box));

    // Verify coexistence with BubbleAspectMode from vj_comic_bubble_fitter.hpp (zero symbol collision)
    const BubbleAspectMode bubble_check = BubbleAspectMode::Ratio16x9;
    CHECK(bubble_check == BubbleAspectMode::Ratio16x9);

    std::cout << "VjDialogueChoiceMenuLayout tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0 && g_passed >= 24) ? 0 : 1;
}

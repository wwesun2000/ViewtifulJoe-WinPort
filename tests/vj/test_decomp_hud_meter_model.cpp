#include "../../src/decompiled/vj_decomp_hud_meter_model.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check((expr), #expr)

} // namespace

int main() {
    using namespace vj::decompiled;

    VjDecompHudMeterModel hud;

    // 1. Player hearts, armor & Take-2 revival
    hud.set_player_vitals(3u, 5u, 2u, 1u, 1200u);
    VJ_CHECK(!hud.apply_player_hit(2u)); // Armor absorbs 2
    VJ_CHECK(hud.player_state().armor_hearts == 0u);
    VJ_CHECK(hud.player_state().current_hearts == 3u);
    VJ_CHECK(hud.apply_player_hit(3u));  // Triggers Take-2 revival
    VJ_CHECK(hud.player_state().take2_icons == 0u);
    VJ_CHECK(hud.player_state().current_hearts == 5u);

    // 2. Boss multi-bar cascade transitions (Blue -> Green -> Yellow -> Orange -> Red -> None)
    hud.set_boss_meter(true, 450.0f, 500.0f, 100.0f);
    VJ_CHECK(hud.boss_bar_state().bars_remaining == 5u);
    VJ_CHECK(hud.boss_bar_state().active_bar_color == HudMeterBossBarColor::Blue);
    VJ_CHECK(hud.boss_bar_state().underlay_bar_color == HudMeterBossBarColor::Green);
    VJ_CHECK(std::fabs(hud.boss_bar_state().active_bar_fill_ratio - 0.50f) < 1e-4f);

    hud.set_boss_meter(true, 350.0f, 500.0f, 100.0f);
    VJ_CHECK(hud.boss_bar_state().active_bar_color == HudMeterBossBarColor::Green);
    VJ_CHECK(hud.boss_bar_state().underlay_bar_color == HudMeterBossBarColor::Yellow);

    hud.set_boss_meter(true, 225.0f, 500.0f, 100.0f);
    VJ_CHECK(hud.boss_bar_state().active_bar_color == HudMeterBossBarColor::Yellow);
    VJ_CHECK(hud.boss_bar_state().underlay_bar_color == HudMeterBossBarColor::Orange);

    hud.set_boss_meter(true, 175.0f, 500.0f, 100.0f);
    VJ_CHECK(hud.boss_bar_state().active_bar_color == HudMeterBossBarColor::Orange);
    VJ_CHECK(hud.boss_bar_state().underlay_bar_color == HudMeterBossBarColor::Red);

    hud.set_boss_meter(true, 60.0f, 500.0f, 100.0f);
    VJ_CHECK(hud.boss_bar_state().bars_remaining == 1u);
    VJ_CHECK(hud.boss_bar_state().active_bar_color == HudMeterBossBarColor::Red);
    VJ_CHECK(hud.boss_bar_state().underlay_bar_color == HudMeterBossBarColor::None);

    hud.set_boss_meter(true, 0.0f, 500.0f, 100.0f);
    VJ_CHECK(hud.boss_bar_state().bars_remaining == 0u);
    VJ_CHECK(hud.boss_bar_state().active_bar_color == HudMeterBossBarColor::None);

    // 3. Burnout flicker state cadence
    hud.set_vfx_gauge(0.0f, true);
    hud.step_frame(false); // frame 1 -> (1/4)%2 == 0 -> flash ON
    VJ_CHECK(hud.vfx_strip_state().burnout_flash_on);
    for (int i = 0; i < 3; ++i) hud.step_frame(false); // frame 4 -> (4/4)%2 == 1 -> flash OFF
    VJ_CHECK(!hud.vfx_strip_state().burnout_flash_on);
    hud.set_vfx_gauge(50.0f, false);
    hud.step_frame(true);
    VJ_CHECK(!hud.vfx_strip_state().burnout_flash_on);
    VJ_CHECK(hud.vfx_strip_state().reel_scroll_phase > 0.0f);

    // 4. Symmetric left/right anchoring across 4:3, 16:9, 21:9
    const auto l43  = hud.compute_layout(HudMeterAspect::Aspect4x3,  640.0f,  480.0f);
    const auto l169 = hud.compute_layout(HudMeterAspect::Aspect16x9, 1280.0f, 720.0f);
    const auto l219 = hud.compute_layout(HudMeterAspect::Aspect21x9, 2560.0f, 1080.0f);

    auto check_symmetry = [](const HudMeterLayoutSnapshot& lay) {
        const float left_edge  = lay.hearts_rect.x;
        const float right_edge = lay.target_w - (lay.boss_bar_rect.x + lay.boss_bar_rect.width);
        return std::fabs(left_edge - right_edge) < 1e-3f &&
               std::fabs(lay.hearts_rect.y - lay.boss_bar_rect.y) < 1e-3f;
    };
    VJ_CHECK(check_symmetry(l43));
    VJ_CHECK(check_symmetry(l169));
    VJ_CHECK(check_symmetry(l219));
    VJ_CHECK(l219.safe_margin_x > l169.safe_margin_x);
    VJ_CHECK(VjDecompHudMeterModel::boss_color_to_string(HudMeterBossBarColor::Blue) == "Blue");

    std::cout << "VjDecompHudMeterModel tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}

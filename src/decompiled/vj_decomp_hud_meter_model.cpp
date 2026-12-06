#include "vj_decomp_hud_meter_model.hpp"

#include <algorithm>
#include <cmath>

namespace vj::decompiled {

void VjDecompHudMeterModel::reset() noexcept {
    frame_index_ = 0ull;
    player_      = {};
    vfx_strip_   = {};
    boss_bar_    = {};
}

void VjDecompHudMeterModel::set_player_vitals(
    uint32_t current_hearts,
    uint32_t max_hearts,
    uint32_t armor_hearts,
    uint32_t take2_icons,
    uint32_t v_points
) noexcept {
    player_.max_hearts     = std::max<uint32_t>(1u, max_hearts);
    player_.current_hearts = std::min<uint32_t>(current_hearts, player_.max_hearts);
    player_.armor_hearts   = armor_hearts;
    player_.take2_icons    = take2_icons;
    player_.v_points       = v_points;
}

bool VjDecompHudMeterModel::apply_player_hit(uint32_t heart_damage) noexcept {
    uint32_t remaining = heart_damage;
    if (player_.armor_hearts > 0u) {
        const uint32_t absorbed = std::min<uint32_t>(player_.armor_hearts, remaining);
        player_.armor_hearts -= absorbed;
        remaining -= absorbed;
    }
    if (remaining > 0u) {
        if (player_.current_hearts > remaining) {
            player_.current_hearts -= remaining;
        } else {
            player_.current_hearts = 0u;
            if (player_.take2_icons > 0u) {
                player_.take2_icons -= 1u;
                player_.current_hearts = player_.max_hearts;
                return true; // Take-2 revival triggered
            }
        }
    }
    return false;
}

void VjDecompHudMeterModel::set_vfx_gauge(float gauge_percent, bool burned_out) noexcept {
    vfx_strip_.gauge_percent = std::clamp<float>(gauge_percent, 0.0f, 100.0f);
    vfx_strip_.burned_out    = burned_out;
    if (!burned_out) {
        vfx_strip_.burnout_flash_on = false;
    }
}

void VjDecompHudMeterModel::set_boss_meter(
    bool visible,
    float current_hp,
    float max_hp,
    float hp_per_bar
) noexcept {
    boss_bar_.visible    = visible;
    boss_bar_.max_hp     = std::max<float>(1.0f, max_hp);
    boss_bar_.hp_per_bar = std::max<float>(1.0f, hp_per_bar);
    boss_bar_.current_hp = std::clamp<float>(current_hp, 0.0f, boss_bar_.max_hp);
    recompute_boss_cascade();
}

void VjDecompHudMeterModel::step_frame(bool vfx_active) noexcept {
    frame_index_ += 1ull;
    if (vfx_strip_.burned_out) {
        vfx_strip_.burnout_flash_on = ((frame_index_ / 4ull) % 2ull) == 0ull;
    } else {
        vfx_strip_.burnout_flash_on = false;
    }
    const float scroll_step = vfx_active ? 0.125f : 0.025f;
    vfx_strip_.reel_scroll_phase = std::fmod(vfx_strip_.reel_scroll_phase + scroll_step, 1.0f);
}

HudMeterLayoutSnapshot VjDecompHudMeterModel::compute_layout(
    HudMeterAspect aspect,
    float target_w,
    float target_h
) const noexcept {
    const float w = std::max<float>(320.0f, target_w);
    const float h = std::max<float>(240.0f, target_h);

    float margin_ratio_x = 0.04f;
    if (aspect == HudMeterAspect::Aspect16x9) {
        margin_ratio_x = 0.05f;
    } else if (aspect == HudMeterAspect::Aspect21x9) {
        margin_ratio_x = 0.08f;
    }
    const float margin_x = w * margin_ratio_x;
    const float margin_y = h * 0.04f;

    const float bar_w   = w * 0.28f;
    const float bar_h   = h * 0.045f;
    const float strip_h = h * 0.035f;

    HudMeterLayoutSnapshot out{};
    out.aspect        = aspect;
    out.target_w      = w;
    out.target_h      = h;
    out.safe_margin_x = margin_x;
    out.safe_margin_y = margin_y;

    // Left-anchored player cluster
    out.hearts_rect    = {margin_x, margin_y, bar_w, bar_h};
    out.vfx_strip_rect = {margin_x, margin_y + bar_h + 6.0f, bar_w, strip_h};
    out.take2_rect     = {margin_x, margin_y + bar_h + strip_h + 12.0f, w * 0.12f, strip_h};

    // Symmetrically right-anchored boss & V-Points cluster
    out.boss_bar_rect  = {w - margin_x - bar_w, margin_y, bar_w, bar_h};
    out.vpoints_rect   = {w - margin_x - (w * 0.16f), h - margin_y - bar_h, w * 0.16f, bar_h};

    out.player    = player_;
    out.vfx_strip = vfx_strip_;
    out.boss_bar  = boss_bar_;
    return out;
}

HudMeterBossBarColor VjDecompHudMeterModel::color_for_bar_index(uint32_t bar_index) noexcept {
    switch (bar_index) {
        case 0u: return HudMeterBossBarColor::Red;
        case 1u: return HudMeterBossBarColor::Orange;
        case 2u: return HudMeterBossBarColor::Yellow;
        case 3u: return HudMeterBossBarColor::Green;
        default: return HudMeterBossBarColor::Blue;
    }
}

std::string_view VjDecompHudMeterModel::boss_color_to_string(HudMeterBossBarColor color) noexcept {
    switch (color) {
        case HudMeterBossBarColor::None:   return "None";
        case HudMeterBossBarColor::Red:    return "Red";
        case HudMeterBossBarColor::Orange: return "Orange";
        case HudMeterBossBarColor::Yellow: return "Yellow";
        case HudMeterBossBarColor::Green:  return "Green";
        case HudMeterBossBarColor::Blue:   return "Blue";
        default:                           return "None";
    }
}

void VjDecompHudMeterModel::recompute_boss_cascade() noexcept {
    if (!boss_bar_.visible || boss_bar_.current_hp <= 0.0f) {
        boss_bar_.bars_remaining        = 0u;
        boss_bar_.active_bar_fill_ratio = 0.0f;
        boss_bar_.active_bar_color      = HudMeterBossBarColor::None;
        boss_bar_.underlay_bar_color    = HudMeterBossBarColor::None;
        return;
    }

    const float raw_bars = boss_bar_.current_hp / boss_bar_.hp_per_bar;
    const uint32_t bars_rem = static_cast<uint32_t>(std::ceil(raw_bars));
    const uint32_t top_idx  = (bars_rem > 0u) ? (bars_rem - 1u) : 0u;
    const float rem_in_top  = boss_bar_.current_hp - static_cast<float>(top_idx) * boss_bar_.hp_per_bar;

    boss_bar_.bars_remaining        = bars_rem;
    boss_bar_.active_bar_fill_ratio = std::clamp<float>(rem_in_top / boss_bar_.hp_per_bar, 0.0f, 1.0f);
    boss_bar_.active_bar_color      = color_for_bar_index(top_idx);
    boss_bar_.underlay_bar_color    = (top_idx > 0u) ? color_for_bar_index(top_idx - 1u)
                                                     : HudMeterBossBarColor::None;
}

} // namespace vj::decompiled

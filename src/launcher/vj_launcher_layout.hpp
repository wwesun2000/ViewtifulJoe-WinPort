#pragma once

// ============================================================================
// Viewtiful Joe Revival (GVFJ08) — Zero-Motion Static Comic Launcher Layout
// Strictly enforces DEC-004: NO animation timers, NO easing, NO transitions.
// Crisp 4-state static palette/border swap only (Normal/Hover/Focused/Pressed).
// ============================================================================

#include <array>
#include <cstdint>

namespace vj::launcher {

inline constexpr int32_t kCanvasWidth      = 1040;
inline constexpr int32_t kCanvasHeight     = 680;
inline constexpr int32_t kComicBorderPx    = 3;
inline constexpr int32_t kHardShadowOffset = 4;
inline constexpr int32_t kCornerRadiusPx   = 4;

// Static comic palette (RGBA8888)
namespace palette {
inline constexpr uint32_t kComicInkBlack   = 0x101014FFu;
inline constexpr uint32_t kHeroCrimson     = 0xE62117FFu;
inline constexpr uint32_t kVfxGold         = 0xFFD21EFFu;
inline constexpr uint32_t kComicPaperCream = 0xFFFDF8FFu;
inline constexpr uint32_t kDeepCelNavy     = 0x1B2036FFu;
inline constexpr uint32_t kCelCyan         = 0x38C6F4FFu;
} // namespace palette

enum class ControlState : uint8_t {
    Normal = 0,
    Hover,
    Focused,
    Pressed
};

struct StateColors {
    uint32_t bg_rgba     = palette::kComicPaperCream;
    uint32_t border_rgba = palette::kComicInkBlack;
    uint32_t text_rgba   = palette::kComicInkBlack;
};

[[nodiscard]] constexpr StateColors colors_for_state(ControlState st) noexcept {
    switch (st) {
        case ControlState::Normal:  return {palette::kComicPaperCream, palette::kComicInkBlack, palette::kComicInkBlack};
        case ControlState::Hover:   return {palette::kVfxGold,         palette::kComicInkBlack, palette::kComicInkBlack};
        case ControlState::Focused: return {palette::kCelCyan,         palette::kHeroCrimson,   palette::kComicInkBlack};
        case ControlState::Pressed: return {palette::kComicInkBlack,   palette::kVfxGold,       palette::kComicPaperCream};
    }
    return {};
}

struct LayoutRect {
    int32_t x = 0;
    int32_t y = 0;
    int32_t w = 0;
    int32_t h = 0;

    [[nodiscard]] constexpr bool contains(int32_t px, int32_t py) const noexcept {
        return px >= x && py >= y && px < (x + w) && py < (y + h);
    }

    [[nodiscard]] constexpr bool in_canvas() const noexcept {
        return x >= 0 && y >= 0 && w > 0 && h > 0 && (x + w) <= kCanvasWidth && (y + h) <= kCanvasHeight;
    }

    [[nodiscard]] constexpr bool overlaps(const LayoutRect& o) const noexcept {
        return x < (o.x + o.w) && (x + w) > o.x && y < (o.y + o.h) && (y + h) > o.y;
    }
};

enum class ControlId : uint8_t {
    BackendVulkan = 0,
    BackendD3D11,
    Resolution,
    EfbScale,
    AspectRatio,
    WindowMode,
    AntiAliasing,
    FrameLock60,
    VSync,
    IsoPathBox,
    BrowseIso,
    Language,
    ComicFontOverlay,
    MasterVolume,
    AudioMute,
    EnableXInput,
    Vibration,
    ControllerPreset,
    IsoStatusBadge,
    SweetModeBadge,
    GodMode,
    InfiniteVfx,
    InfiniteCredits,
    UnlockAll,
    SaveSettings,
    ResetDefaults,
    LaunchGame,
    Count
};

struct ControlDesc {
    ControlId   id;
    const char* name;
    LayoutRect  rect;
};

inline constexpr std::array<ControlDesc, static_cast<size_t>(ControlId::Count)> kLauncherControls = {{
    {ControlId::BackendVulkan,    "btn_backend_vulkan",     {172, 186, 154, 34}},
    {ControlId::BackendD3D11,     "btn_backend_d3d11",      {336, 186, 154, 34}},
    {ControlId::Resolution,       "sel_resolution",         {172, 234, 318, 34}},
    {ControlId::EfbScale,         "sel_efb_scale",          {172, 282, 318, 34}},
    {ControlId::AspectRatio,      "sel_aspect_ratio",       {172, 330, 318, 34}},
    {ControlId::WindowMode,       "sel_window_mode",        {172, 378, 318, 34}},
    {ControlId::AntiAliasing,     "sel_anti_aliasing",      {172, 426, 318, 34}},
    {ControlId::FrameLock60,      "chk_frame_lock_60",      {42, 484, 218, 40}},
    {ControlId::VSync,            "chk_vsync",              {272, 484, 218, 40}},
    {ControlId::IsoPathBox,       "txt_iso_path",           {550, 186, 330, 34}},
    {ControlId::BrowseIso,        "btn_browse_iso",         {890, 186, 108, 34}},
    {ControlId::Language,         "sel_language",           {650, 232, 166, 34}},
    {ControlId::ComicFontOverlay, "chk_comic_font_overlay", {826, 232, 172, 34}},
    {ControlId::MasterVolume,     "sld_master_volume",      {650, 278, 230, 34}},
    {ControlId::AudioMute,        "chk_audio_mute",         {890, 278, 108, 34}},
    {ControlId::EnableXInput,     "chk_enable_xinput",      {550, 328, 142, 38}},
    {ControlId::Vibration,        "chk_vibration",          {702, 328, 142, 38}},
    {ControlId::ControllerPreset, "sel_controller_preset",  {854, 328, 144, 38}},
    {ControlId::IsoStatusBadge,   "badge_iso_status",       {724, 34, 280, 42}},
    {ControlId::SweetModeBadge,   "badge_sweet_mode",       {724, 77, 280, 20}},
    {ControlId::GodMode, "cheat_god_mode", {550, 460, 218, 46}},
    {ControlId::InfiniteVfx, "cheat_infinite_energy", {780, 460, 218, 46}},
    {ControlId::InfiniteCredits, "cheat_infinite_credits", {550, 516, 218, 46}},
    {ControlId::UnlockAll, "cheat_unlock_all", {780, 516, 218, 46}},
    {ControlId::SaveSettings,     "btn_save_settings",      {24, 594, 168, 52}},
    {ControlId::ResetDefaults,    "btn_reset_defaults",     {204, 594, 156, 52}},
    {ControlId::LaunchGame,       "btn_launch_game",        {728, 594, 284, 52}}
}};

[[nodiscard]] constexpr bool validate_static_launcher_layout() noexcept {
    for (size_t i = 0u; i < kLauncherControls.size(); ++i) {
        if (!kLauncherControls[i].rect.in_canvas()) {
            return false;
        }
        for (size_t j = i + 1u; j < kLauncherControls.size(); ++j) {
            if (kLauncherControls[i].rect.overlaps(kLauncherControls[j].rect)) {
                return false;
            }
        }
    }
    return true;
}

static_assert(validate_static_launcher_layout(), "Launcher layout must fit 1040x680 with zero overlaps");

} // namespace vj::launcher

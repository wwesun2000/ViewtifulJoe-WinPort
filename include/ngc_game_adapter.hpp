#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

namespace ngc {

enum class AspectRatioMode : int {
    Original_4_3    = 0,
    Widescreen_16_9 = 1,
    Ultrawide_21_9  = 2
};

enum class AudioDriverKind : int {
    Dolphin_AX = 0,
    MusyX      = 1,
    CustomStream = 2
};

struct OrthoBounds {
    float left   = 0.0f;
    float right  = 640.0f;
    float top    = 0.0f;
    float bottom = 480.0f;
    float aspect = 4.0f / 3.0f;
};

constexpr float resolve_target_aspect_ratio(AspectRatioMode mode) noexcept {
    switch (mode) {
        case AspectRatioMode::Widescreen_16_9: return 16.0f / 9.0f;
        case AspectRatioMode::Ultrawide_21_9:  return 21.0f / 9.0f;
        default:                               return 4.0f / 3.0f;
    }
}

// Keep 2D virtual coordinate height at 480 and symmetrically expand width around [0..640] center (320).
// Preserves unstretched 4:3 HUD elements in widescreen while keeping 3D geometry widened.
constexpr OrthoBounds compute_symmetric_ortho_bounds(AspectRatioMode mode) noexcept {
    OrthoBounds out{};
    out.aspect = resolve_target_aspect_ratio(mode);
    const float expanded_w = 480.0f * out.aspect;
    const float pad_x = (expanded_w - 640.0f) * 0.5f;
    out.left   = -pad_x;
    out.right  = 640.0f + pad_x;
    out.top    = 0.0f;
    out.bottom = 480.0f;
    return out;
}

// Card 1: Per-game 3D perspective & 2D ortho hook targets
struct WidescreenPatchConfig {
    std::vector<uint32_t> perspective_aspect_const_addrs; // 4/3 floats patched to target aspect
    uint32_t sda_ortho_left_addr  = 0;
    uint32_t sda_ortho_right_addr = 0;
    uint32_t cinesco_draw_fn_addr = 0; // optional letterbox draw entry to bypass
};

// Card 2: Per-game external localization overlay & safe-box layout
struct LocalizationOverlayConfig {
    uint32_t mes_trans_entry_addr = 0;
    uint32_t font_draw_entry_addr = 0;
    uint32_t set_lang_entry_addr  = 0;
    uint16_t page_break_code      = 0x0004;
    float    dialogue_scale       = 0.74f;
    float    right_limit_43       = 572.0f;
    float    top_band_end_y       = 132.0f;
    float    bottom_band_min_y    = 342.0f;
    float    bottom_band_max_y    = 436.0f;
    float    host_right_margin    = 28.0f;
};

// Card 3: Per-game audio HLE driver & offset map
struct AudioDriverConfig {
    AudioDriverKind driver_kind       = AudioDriverKind::Dolphin_AX;
    uint32_t axvpb_cursor_offset      = 434; // verify per Dolphin SDK version!
    uint32_t axpbadpcmloop_offset     = 492;
    uint32_t dsp_subframe_samples     = 160; // 5ms @ 32kHz
    bool     immediate_end_wrap       = true;
    uint32_t fadeout_fn_addr          = 0;
};

// Card 4: Per-game ISO/FST, controller & optional REL bindings
struct GameIsoBindingConfig {
    std::string_view game_id          = "XXXX00";
    std::string_view game_title       = "NGC Game Template";
    uint32_t text_section_start       = 0x800034C0u;
    uint32_t text_section_end         = 0x80180000u;
    uint32_t pad_data_addr            = 0;
    uint32_t vib_level_addr           = 0;
    uint32_t lzs_decode_entry_addr    = 0;
};

struct NgcGameAdapter {
    GameIsoBindingConfig      iso_and_input;
    WidescreenPatchConfig     widescreen;
    LocalizationOverlayConfig localization;
    AudioDriverConfig         audio;
};

} // namespace ngc

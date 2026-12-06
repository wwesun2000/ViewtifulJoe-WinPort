#pragma once

#include "ngc_game_adapter.hpp"

#include <cstdint>
#include <string_view>

namespace vj {

inline constexpr uint32_t kGvfj08PerspAspectMainVa = 0x801F6880u;
inline constexpr uint32_t kGvfj08PerspAspectLightVa = 0x8020DD18u;

// Viewtiful Joe (GVFx08) verified .text entry-point anchors derived from re_data/vj_sdk_matches.json
// and Batch 01 static analysis (re_data/re_anchors_batch01.json). Every 0x80xxxxxx entry in SdkAnchorMap
// is checked against re_data/vj_text_symbols.json by tests/vj/test_vj_audit_and_symbols.py.
struct SdkAnchorMap {
    uint32_t dol_entry            = 0x80003100u;
    uint32_t os_init              = 0x801BD6B8u;
    uint32_t os_report            = 0x801BF944u;
    uint32_t os_panic             = 0x801BF9C4u;
    uint32_t os_load_font         = 0x801C03E4u;
    uint32_t os_get_font_texel    = 0x801C0718u;
    uint32_t dvd_init             = 0x801C9650u;
    uint32_t dvd_open             = 0x801C9240u;
    uint32_t dvd_fast_open        = 0x801C91CCu;
    uint32_t dvd_read_async_prio  = 0x801C9550u;
    uint32_t vi_init              = 0x801CD83Cu;
    uint32_t vi_wait_retrace      = 0x801CDCECu;
    uint32_t vi_get_retrace_count = 0x801CEBF4u; // verified lwz r3,-0x722C(r13); blr in vi.o
    uint32_t vi_configure         = 0x801CE1B4u;
    uint32_t vi_set_next_fb       = 0x801CEB0Cu;
    uint32_t gx_init              = 0x801E69DCu;
    uint32_t gx_set_draw_sync_cb  = 0x801EA180u;
    uint32_t gx_set_draw_done_cb  = 0x801EA24Cu;
    uint32_t gx_draw_done         = 0x801E9F9Cu;
    uint32_t gx_set_tex_copy_src  = 0x801EA7D4u;
    uint32_t gx_set_tex_copy_dst  = 0x801EA8A0u;
    uint32_t gx_copy_tex          = 0x801EAF54u;
    uint32_t ax_init              = 0x801D3288u;
    uint32_t ai_init_dma          = 0x801D0BC0u;
    uint32_t ar_init              = 0x801D157Cu;
    uint32_t pad_init             = 0x801CFAF0u;
    uint32_t pad_reset            = 0x801CF8ECu;
    uint32_t pad_clamp            = 0x801CEF78u;
    uint32_t pad_read             = 0x801CFD08u;
    uint32_t pad_poll_game        = 0x800F944Cu;
    uint32_t c_mtx_perspective    = 0x801C87D8u;
    uint32_t c_mtx_light_persp    = 0x801C8664u;
    uint32_t c_mtx_ortho          = 0x801C88A8u;
    uint32_t camera_persp_builder = 0x80003E6Cu;
    uint32_t vfx_overlay_setup    = 0x801AACE8u;
    uint32_t font_2d_ortho_setup  = 0x8000BD8Cu;
    uint32_t font_tex_vtx_setup   = 0x8000C1C8u;
    uint32_t dat_loader           = 0x8000AAD4u;
    uint32_t progressive_scan_fsm = 0x801A5390u;
};

struct Gvfj08DataAnchors {
    uint32_t raw_pad_status_va;
    uint32_t game_pad_array_va;
    uint32_t port0_held_va;
    uint32_t port0_trig_va;
    uint32_t persp_aspect_main_va;
    uint32_t persp_aspect_light_va;
    uint32_t g_sys_ptr_va;
    uint32_t g_title_ctx_va;
};

inline constexpr Gvfj08DataAnchors make_gvfj08_data_anchors() noexcept {
    Gvfj08DataAnchors d{};
    d.raw_pad_status_va     = 0x802C6EF4u;
    d.game_pad_array_va     = 0x8026F7A0u; // stride 0xB8 per port
    d.port0_held_va         = 0x8026F7B4u; // lis 0x8027 - 0x84C
    d.port0_trig_va         = 0x8026F7B8u; // lis 0x8027 - 0x848
    d.persp_aspect_main_va  = 0x801F6880u; // 1.3333334f (4:3)
    d.persp_aspect_light_va = 0x8020DD18u; // 1.3333334f (projected light)
    d.g_sys_ptr_va          = 0x80338F90u; // -0x74B0(r13)
    d.g_title_ctx_va        = 0x8030C9A0u;
    return d;
}

inline ngc::NgcGameAdapter make_gvfj08_adapter() {
    ngc::NgcGameAdapter cfg{};
    // Card 1: 3D perspective & VFX overlay anchors
    cfg.widescreen.perspective_aspect_const_addrs = { kGvfj08PerspAspectMainVa, kGvfj08PerspAspectLightVa };
    cfg.widescreen.cinesco_draw_fn_addr           = 0x801AACE8u;

    // Card 2: External localization overlay & built-in font draw anchor
    cfg.localization.font_draw_entry_addr         = 0x8000C1C8u;

    // Card 4: ISO/FST & memory bounds (verified against GVFJ08 rev 0 main.dol)
    cfg.iso_and_input.game_id            = "GVFJ08";
    cfg.iso_and_input.game_title         = "Viewtiful Joe Revival";
    cfg.iso_and_input.text_section_start = 0x80003100u;
    cfg.iso_and_input.text_section_end   = 0x801F6760u;
    cfg.iso_and_input.pad_data_addr      = 0x8026F7A0u;

    // Card 3: Audio driver kind confirmed as Dolphin AX + AI/AR + synctrl/mix
    cfg.audio.driver_kind                = ngc::AudioDriverKind::Dolphin_AX;
    cfg.audio.dsp_subframe_samples       = 160u;
    cfg.audio.immediate_end_wrap         = true;
    return cfg;
}

inline SdkAnchorMap make_gvfj08_sdk_anchors() noexcept {
    return SdkAnchorMap{};
}

} // namespace vj

#include "vj_runtime_host.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>
#include <vector>
#include <string>

namespace {

int g_pass = 0;
int g_fail = 0;

void check(bool cond, const char* name) {
    if (cond) {
        ++g_pass;
    } else {
        ++g_fail;
        std::fprintf(stderr, "[FAIL] %s\n", name);
    }
}

void test_cheat_field_guards() {
    using namespace vj::runtime;
    Memory mem;
    GvfjStageCheats cheats;
    vj::RuntimeConfig cfg;
    constexpr uint32_t sys = 0x8026FB80, joe = 0x802C7100;
    mem.write_u32(kW7AnchorGSysPtrAddr, sys);
    mem.write_u32(sys + 0x1DF0, joe);
    mem.write_u32(sys + 0xCB4, 0x80C4A880);
    mem.write_u32(joe + 0x84, 0x8080C3B8);
    mem.write_u32(sys + 0xA8C, 0x00100000);
    mem.write_u32(sys + 0xDC, 40);
    mem.write_u32(sys + 0xE8, 0x000101F4);
    mem.write_u32(sys + 0xEC, 0x0003000A);
    mem.write_u32(sys + 0xD4, 0x00800000);

    const auto* ram = std::as_const(mem).raw_ram();
    std::vector<uint8_t> expected(ram,ram+kGcRamSize);
    cheats.on_field(mem,cfg,true);
    mem.write_u32(sys + 0xDC,41);
    expected[sys-kGcRamBase+0xDF] = 41;
    cheats.on_field(mem,cfg,true);
    check(std::memcmp(ram,expected.data(),expected.size()) == 0, "Disabled cheats preserve all MEM1 bytes");

    cfg.cheat_god_mode = cfg.cheat_infinite_energy = true;
    cfg.cheat_infinite_credits = cfg.cheat_unlock_all = true;
    cheats.on_field(mem,cfg,false);
    check(std::memcmp(ram,expected.data(),expected.size()) == 0, "Unsupported disc preserves MEM1");
    cheats.on_field(mem,cfg,true);
    cheats.on_field(mem,cfg,true);
    check(std::memcmp(ram,expected.data(),expected.size()) == 0, "Paused stage clock preserves MEM1");
    mem.write_u32(sys + 0xDC,42);
    mem.write_u32(kW7AnchorGSysPtrAddr,0x817FFFFCu);
    cheats.on_field(mem,cfg,true);
    check(mem.read_u32(sys+0x100) == 0, "Invalid system pointer suppresses writes");
    mem.write_u32(kW7AnchorGSysPtrAddr,sys);
    cheats.on_field(mem,cfg,true);
    mem.write_u32(sys + 0xDC,43);
    cheats.on_field(mem,cfg,true);
    check(mem.read_u32(sys+0xE8) == 0x01F401F4 && mem.read_u32(sys+0xEC) == 0x000A000A,
          "Current VFX and hearts fill to the corresponding guest capacities");
    check(mem.read_u32(sys+0x100) == 999999 && mem.read_u16(sys+0xFA) == 99, "Points and lives fill");
    check(mem.read_u32(sys+0xD4) == 0x008FF707, "Clear rewards preserve unrelated flags");

    const auto isolated_field = [&](uint32_t tick) {
        mem.write_u32(sys + 0xEC, 0x0003000A);
        mem.write_u32(sys + 0xE8, 0x004D01F4);
        mem.write_u32(sys + 0x100, 1234);
        mem.write_u16(sys + 0xFA, 4);
        mem.write_u32(sys + 0xD4, 0x00800000);
        mem.write_u32(sys + 0xDC, tick);
        cheats.on_field(mem,cfg,true);
        check(mem.read_u16(sys+0xEC) == (cfg.cheat_god_mode ? 10 : 3), "HP follows only God Mode");
        check(mem.read_u16(sys+0xE8) == (cfg.cheat_infinite_energy ? 500 : 77), "VFX follows only Infinite VFX");
        check(mem.read_u16(sys+0xFA) == (cfg.cheat_infinite_credits ? 99 : 4), "Lives follow only Infinite Credits");
        check(mem.read_u32(sys+0x100) == (cfg.cheat_infinite_credits ? 999999u : 1234u), "Points follow only Infinite Credits");
        check(mem.read_u32(sys+0xD4) == (cfg.cheat_unlock_all ? 0x008FF707u : 0x00800000u), "Mode flags follow only Unlock All");
    };
    uint32_t tick = 43;
    for (auto flag : {&vj::RuntimeConfig::cheat_god_mode, &vj::RuntimeConfig::cheat_infinite_energy,
                      &vj::RuntimeConfig::cheat_infinite_credits, &vj::RuntimeConfig::cheat_unlock_all}) {
        cfg = {};
        cfg.*flag = true;
        isolated_field(++tick);
    }
}

void test_multiregion_degradation_and_card1_guard() {
    using namespace vj::runtime;

    VjRuntimeHost host;
    host.set_headless(true);

    // 1) Verified GVFJ08 Rev 0 -> enables static verified anchors + Sweet Mode
    DiscFingerprint jp{};
    jp.game_id    = "GVFJ08";
    jp.revision   = 0u;
    jp.bi2_region = 0u;
    jp.text_size  = kGvfj08Rev0ExpectedTextSpan;
    const RegionCompatProfile rp_jp = host.apply_region_fingerprint(jp);
    check(rp_jp.region_id == VjRegionId::JapanRevival_GVFJ08 && rp_jp.supports_sweet_mode,
          "GVFJ08 Rev 0 enables JapanRevival_GVFJ08 + Sweet Mode");
    check(rp_jp.allow_static_text_hooks && !host.adapter().widescreen.perspective_aspect_const_addrs.empty(),
          "GVFJ08 Rev 0 retains verified Card 1 widescreen anchors");

    // 2) US GVFE08 -> safe degradation disables static hooks & blocks Card 1 hard memory patch
    DiscFingerprint us{};
    us.game_id    = "GVFE08";
    us.revision   = 0u;
    us.bi2_region = 1u;
    const RegionCompatProfile rp_us = host.apply_region_fingerprint(us);
    check(rp_us.region_id == VjRegionId::Usa_GVFE08 && !rp_us.allow_static_text_hooks,
          "GVFE08 degrades safely with allow_static_text_hooks=false");
    check(host.adapter().widescreen.perspective_aspect_const_addrs.empty(),
          "GVFE08 strips GVFJ08 static widescreen addresses from adapter");
    host.set_aspect_mode(ngc::AspectRatioMode::Widescreen_16_9);
    check(host.apply_card1_widescreen_patch() == 0u,
          "apply_card1_widescreen_patch refuses to patch memory on non-GVFJ08 region");

    // 3) PAL GVFP08 -> PAL60/PAL50 capability + safe degradation
    DiscFingerprint pal{};
    pal.game_id      = "GVFP08";
    pal.bi2_region   = 2u;
    pal.prefer_pal60 = false;
    const RegionCompatProfile rp_pal = host.apply_region_fingerprint(pal);
    check(rp_pal.region_id == VjRegionId::Europe_GVFP08 &&
          rp_pal.supports_pal50 && rp_pal.supports_pal60 &&
          !rp_pal.allow_static_text_hooks,
          "GVFP08 identifies PAL50/PAL60 and stays in safe fallback mode");
}

void test_input_config_and_override_merge() {
    using namespace vj::runtime;

    VjRuntimeHost host;
    host.set_headless(true);

    vj::RuntimeConfig cfg{};
    cfg.control_scheme_preset = 1; // BumperVfx
    cfg.bind_gc_l             = static_cast<int>(vj::XboxInputSource::BtnLB);
    cfg.left_stick_deadzone   = 0.20f;
    cfg.vibration_strength    = 0.75f;
    cfg.aspect_ratio          = ngc::AspectRatioMode::Widescreen_16_9;
    host.set_gfx_config(cfg);

    check(host.aspect_mode() == ngc::AspectRatioMode::Widescreen_16_9,
          "set_gfx_config propagates aspect_ratio to runtime host");
    check(host.input_mapper().settings().preset == ControlSchemePreset::BumperVfx,
          "set_gfx_config configures VjInputMapper control preset");

    XInputSample live{};
    live.connected = true;
    live.buttons   = xinput_button::kLeftShoulder; // BumperVfx LB -> GC L (Slow)
    KeyboardSample kb{};
    host.set_desktop_input_sample(0u, live, kb);

    vj::mcp::PadInjectState mcp_pad{};
    mcp_pad.port    = 0u;
    mcp_pad.buttons = gc_button::kStart;
    std::string msg;
    check(host.mcp_inject_pad(mcp_pad, msg), "mcp_inject_pad accepts port 0 override");

    // Trigger PADRead hook at a test address to confirm live + MCP merge through VjRuntimeHost
    const uint32_t pad_read_va = kGcRamBase + 0x00010500u;
    const uint32_t out_buf_va  = kGcRamBase + 0x00020500u;
    check(host.hle_mut().register_sdk_hook(host.interpreter(), "PADRead", pad_read_va),
          "PADRead registers on host interpreter");
    host.cpu().pc   = pad_read_va;
    host.cpu().lr   = kGcRamBase + 0x00004000u;
    host.cpu().r[3] = out_buf_va;
    (void)host.interpreter().run_budget(host.cpu(), host.memory(), 1u);

    std::array<uint8_t, 12u> raw{};
    host.memory().read_bytes(out_buf_va, raw.data(), raw.size());
    const GcPadStatus st = VjInputMapper::deserialize_pad_status_be(raw);
    check((st.button & gc_button::kL) != 0u && (st.button & gc_button::kStart) != 0u,
          "Runtime host PADRead merges BumperVfx live LB (Slow) + MCP Start");
}

void test_h4m_43_masked_presentation_and_l10n_scopes() {
    using namespace vj::runtime;

    VjRuntimeHost host;
    host.set_headless(true);

    // Trigger HVQM4 bridge hooks through host to verify 4:3 masked frame propagation
    const uint32_t va_init = kGcRamBase + 0x00010600u;
    const uint32_t va_ipic = kGcRamBase + 0x00010620u;
    check(host.hle_mut().register_sdk_hook(host.interpreter(), "HVQM4InitSeqObj", va_init),
          "HVQM4InitSeqObj registers on host");
    check(host.hle_mut().register_sdk_hook(host.interpreter(), "HVQM4DecodeIpic", va_ipic),
          "HVQM4DecodeIpic registers on host");

    host.cpu().pc = va_init;
    host.cpu().lr = kGcRamBase + 0x00004000u;
    host.cpu().r[3] = 0u;
    host.cpu().r[4] = 0u;
    (void)host.interpreter().run_budget(host.cpu(), host.memory(), 1u);

    host.cpu().pc = va_ipic;
    host.cpu().lr = kGcRamBase + 0x00004000u;
    (void)host.interpreter().run_budget(host.cpu(), host.memory(), 1u);

    check(host.last_frame_was_h4m_43(),
          "HVQM4 decode callback flags runtime host framebuffer as 4:3 masked FMV");
    const auto fb = host.mcp_framebuffer_info();
    check(fb.width == 640u && fb.height == 480u,
          "HVQM4 4:3 frame updates host framebuffer dimensions cleanly");

#ifdef VJ_HAS_L10N
    // DEC-022: StylizedArtSkip disabled by default; StoryDialogue enabled
    check(!host.is_overlay_scope_enabled(vj::l10n::OverlayScope::StylizedArtSkip),
          "DEC-022 StylizedArtSkip scope is disabled by default");
    check(host.is_overlay_scope_enabled(vj::l10n::OverlayScope::StoryDialogue),
          "StoryDialogue scope is enabled by default");

    host.set_active_dialogue_script(0x00100000u, "[SPEAKER=Joe]Henshin a Go-Go![PAGE][SPEAKER=Silvia]Watch out!");
    check(host.dialogue_paginator().page_count() == 2u &&
          host.dialogue_paginator().active_page_index() == 0u,
          "DialoguePaginator tracks multi-page script with single active page");
    check(host.advance_active_dialogue_page() &&
          host.dialogue_paginator().active_page_index() == 1u,
          "advance_active_dialogue_page steps cleanly to page 2");
#endif
}

} // namespace

int main() {
    test_cheat_field_guards();
    test_multiregion_degradation_and_card1_guard();
    test_input_config_and_override_merge();
    test_h4m_43_masked_presentation_and_l10n_scopes();

    std::printf("[test_runtime_phase3_integration] passed=%d failed=%d\n", g_pass, g_fail);
    return (g_fail == 0) ? EXIT_SUCCESS : EXIT_FAILURE;
}

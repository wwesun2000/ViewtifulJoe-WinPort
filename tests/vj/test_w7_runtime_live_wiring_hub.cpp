#include "runtime/vj_w7_runtime_live_wiring_hub.hpp"

#include <cstdint>
#include <iostream>
#include <string>

namespace {

int g_assertions_passed = 0;
int g_assertions_failed = 0;

void check_impl(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_assertions_passed;
    } else {
        ++g_assertions_failed;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check_impl((expr), #expr, __LINE__)

} // namespace

int main() {
    using namespace vj::runtime;

    VjW7RuntimeLiveWiringHub hub;

    // 1. Pre-boot guards
    VJ_CHECK(!hub.is_booted());
    VJ_CHECK(!hub.is_shutdown());
    VJ_CHECK(!hub.inject_virtual_pad(0u, kW7PadBitA, 0, 0));
    VJ_CHECK(!hub.shutdown_cleanly());
    {
        const auto pre_out = hub.step_unified_frame(0ull, 16.6667);
        VJ_CHECK(!pre_out.ok);
    }

    // 2. Invalid config rejection
    {
        W7RuntimeWiringConfig bad_cfg{};
        bad_cfg.game_id.clear();
        std::string err;
        VJ_CHECK(!hub.attach_and_boot(bad_cfg, err));
        VJ_CHECK(!err.empty());
    }
    {
        W7RuntimeWiringConfig bad_mem{};
        bad_mem.mem1_size = 1024u;
        std::string err;
        VJ_CHECK(!hub.attach_and_boot(bad_mem, err));
        VJ_CHECK(!err.empty());
    }

    // 3. Valid synthetic MEM1 boot with GVFJ08 layout and Phase 4 verified anchors
    W7RuntimeWiringConfig cfg{};
    cfg.game_id = "GVFJ08";
    cfg.active_locale = "zh_CN";
    cfg.allow_synthetic_mem1_fallback = true;
    cfg.register_phase4_anchors = true;

    std::string boot_err;
    VJ_CHECK(hub.attach_and_boot(cfg, boot_err));
    VJ_CHECK(boot_err.empty());
    VJ_CHECK(hub.is_booted());
    VJ_CHECK(!hub.is_shutdown());
    VJ_CHECK(hub.metrics().using_synthetic_mem1);
    VJ_CHECK(hub.registered_anchors().size() == 16u);

    // Verify exact Phase 4 gameplay anchor addresses
    const auto* g_sys_anchor = hub.find_anchor("g_sys_ptr_addr");
    VJ_CHECK(g_sys_anchor != nullptr && g_sys_anchor->guest_vaddr == 0x80338F90u);
    const auto* title_anchor = hub.find_anchor("g_title_ctx_bss_addr");
    VJ_CHECK(title_anchor != nullptr && title_anchor->guest_vaddr == 0x8030C9A0u && title_anchor->size_bytes == 664u);
    const auto* pad0_anchor = hub.find_anchor("port0_held_addr");
    VJ_CHECK(pad0_anchor != nullptr && pad0_anchor->guest_vaddr == 0x8026F7B4u);
    VJ_CHECK(hub.find_anchor("nonexistent_anchor") == nullptr);

    // 4. MEM1 big-endian read/write roundtrip (cached & uncached mirror + alignment bounds)
    uint32_t g_sys_val = 0u;
    VJ_CHECK(hub.read_mem1_u32_be(kW7AnchorGSysPtrAddr, g_sys_val));
    VJ_CHECK(g_sys_val == cfg.synthetic_g_sys_addr);

    constexpr uint32_t kTestAddrCached   = 0x80350000u;
    constexpr uint32_t kTestAddrUncached = 0xC0350000u;
    constexpr uint32_t kTestPattern      = 0xDEADBEEFu;
    VJ_CHECK(hub.write_mem1_u32_be(kTestAddrCached, kTestPattern));
    uint32_t read_back_cached = 0u;
    uint32_t read_back_uncached = 0u;
    VJ_CHECK(hub.read_mem1_u32_be(kTestAddrCached, read_back_cached));
    VJ_CHECK(hub.read_mem1_u32_be(kTestAddrUncached, read_back_uncached));
    VJ_CHECK(read_back_cached == kTestPattern);
    VJ_CHECK(read_back_uncached == kTestPattern);

    // Unaligned & out-of-range MEM1 checks
    uint32_t dummy = 0u;
    VJ_CHECK(!hub.read_mem1_u32_be(0x80350002u, dummy));
    VJ_CHECK(!hub.write_mem1_u32_be(0x80350001u, 1u));
    VJ_CHECK(!hub.read_mem1_u32_be(0x90000000u, dummy));
    VJ_CHECK(!hub.write_mem1_u32_be(0x81800000u, 1u));

    // 5. 120-frame unified stepping with Slow / Mach / Zoom VFX bitmask changes
    // Frames 0..29:   Neutral (no VFX)
    // Frames 30..59:  Slow (L = 0x0040)
    // Frames 60..89:  Mach Speed (R = 0x0020)
    // Frames 90..109: Zoom (Z = 0x0010)
    // Frames 110..119: Slow + Zoom combo (L | Z)
    for (uint64_t f = 0ull; f < 120ull; ++f) {
        if (f == 0ull) {
            VJ_CHECK(hub.inject_virtual_pad(0u, 0u, 0, 0));
        } else if (f == 30ull) {
            VJ_CHECK(hub.inject_virtual_pad(0u, kW7PadBitSlow, 64, 0));
        } else if (f == 60ull) {
            VJ_CHECK(hub.inject_virtual_pad(0u, kW7PadBitMach, 127, 16));
        } else if (f == 90ull) {
            VJ_CHECK(hub.inject_virtual_pad(0u, kW7PadBitZoom, -32, 32));
        } else if (f == 110ull) {
            VJ_CHECK(hub.inject_virtual_pad(0u, static_cast<uint16_t>(kW7PadBitSlow | kW7PadBitZoom), 0, -64));
        }

        const auto out = hub.step_unified_frame(f, 16.6667);
        if (!out.ok) {
            VJ_CHECK(false);
        }
        if (f == 30ull) {
            VJ_CHECK(out.slow_active && !out.mach_active && !out.zoom_active);
            VJ_CHECK(out.port0_buttons_trig == kW7PadBitSlow);
        } else if (f == 60ull) {
            VJ_CHECK(!out.slow_active && out.mach_active && !out.zoom_active);
            VJ_CHECK(out.port0_buttons_release == kW7PadBitSlow);
            VJ_CHECK(out.port0_buttons_trig == kW7PadBitMach);
        } else if (f == 90ull) {
            VJ_CHECK(!out.slow_active && !out.mach_active && out.zoom_active);
        } else if (f == 110ull) {
            VJ_CHECK(out.slow_active && !out.mach_active && out.zoom_active);
            VJ_CHECK(out.active_vfx_bitmask == (kW7VfxSlow | kW7VfxZoom));
        }
    }

    // Invalid pad port & invalid dt_ms checks
    VJ_CHECK(!hub.inject_virtual_pad(4u, kW7PadBitA, 0, 0));
    {
        const auto bad_dt = hub.step_unified_frame(120ull, -1.0);
        VJ_CHECK(!bad_dt.ok);
    }

    // Verify metrics after 120 frames
    const auto m = hub.metrics();
    VJ_CHECK(m.frames_stepped == 120ull);
    VJ_CHECK(m.slow_frames == 40ull); // 30..59 (30) + 110..119 (10)
    VJ_CHECK(m.mach_frames == 30ull); // 60..89
    VJ_CHECK(m.zoom_frames == 30ull); // 90..109 (20) + 110..119 (10)
    VJ_CHECK(m.total_hle_dispatches == 1200ull);
    VJ_CHECK(m.last_os_timebase_ticks == 120ull * kW7TicksPerFrame60);
    VJ_CHECK(m.total_pad_injections == 5ull);

    // Verify MEM1 mirrors frame counter & VFX bitmask
    uint32_t mem_frame_counter = 0u;
    uint32_t mem_vfx_mask = 0u;
    VJ_CHECK(hub.read_mem1_u32_be(cfg.synthetic_g_sys_addr + kW7GSysOffMainLoopFrame, mem_frame_counter));
    VJ_CHECK(hub.read_mem1_u32_be(cfg.synthetic_g_sys_addr + kW7GSysOffVfxActiveBitmask, mem_vfx_mask));
    VJ_CHECK(mem_frame_counter == 120u);
    VJ_CHECK(mem_vfx_mask == (kW7VfxSlow | kW7VfxZoom));

    // Verify soft-reset detection at verified g_sys_flags_addr (0x80338F94)
    VJ_CHECK(hub.write_mem1_u32_be(kW7AnchorGSysFlagsAddr, kW7SoftResetTarget));
    {
        const auto sr_out = hub.step_unified_frame(120ull, 16.6667);
        VJ_CHECK(sr_out.ok);
        VJ_CHECK(sr_out.soft_reset_requested);
    }

    // 6. MCP live telemetry JSON verification
    const std::string snap_json = hub.export_mcp_live_snapshot_json();
    VJ_CHECK(snap_json.find("\"schema\":\"vj.w7.runtime_live_snapshot.v1\"") != std::string::npos);
    VJ_CHECK(snap_json.find("\"game_id\":\"GVFJ08\"") != std::string::npos);
    VJ_CHECK(snap_json.find("\"frames_stepped\":121") != std::string::npos);
    VJ_CHECK(snap_json.find("\"registered_anchors\":16") != std::string::npos);
    VJ_CHECK(snap_json.find("\"booted\":true") != std::string::npos);

    // 7. Ordered shutdown & double-shutdown safety
    bool shutdown_hook_fired = false;
    W7RuntimeExternalHooks hooks{};
    hooks.on_shutdown_subsystems = [&shutdown_hook_fired]() { shutdown_hook_fired = true; };
    hub.set_external_hooks(std::move(hooks));

    VJ_CHECK(hub.shutdown_cleanly());
    VJ_CHECK(shutdown_hook_fired);
    VJ_CHECK(!hub.is_booted());
    VJ_CHECK(hub.is_shutdown());
    VJ_CHECK(hub.metrics().shutdown_count == 1u);

    // Double-shutdown must safely return false and not re-fire
    VJ_CHECK(!hub.shutdown_cleanly());
    VJ_CHECK(hub.metrics().shutdown_count == 1u);

    // Stepping after shutdown must fail cleanly
    {
        const auto post_out = hub.step_unified_frame(121ull, 16.6667);
        VJ_CHECK(!post_out.ok);
    }

    std::cout << "[test_w7_runtime_live_wiring_hub] passed=" << g_assertions_passed
              << " failed=" << g_assertions_failed << "\n";
    return (g_assertions_failed == 0 && g_assertions_passed >= 40) ? 0 : 1;
}

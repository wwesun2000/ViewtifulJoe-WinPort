#include "vj_mcp_struct_inspector.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace vj::mcp {

VjMcpStructInspector::VjMcpStructInspector(StructInspReadFn reader)
    : reader_(std::move(reader)) {}

bool VjMcpStructInspector::is_valid_mem1_range(uint32_t vaddr, uint32_t span_bytes) noexcept {
    if (vaddr == 0u || span_bytes == 0u) {
        return false;
    }
    const uint32_t base_hi = vaddr & 0xFC000000u;
    if (base_hi != struct_insp_anchors::kMem1CachedBase &&
        base_hi != struct_insp_anchors::kMem1UncachedBase) {
        return false;
    }
    const uint32_t offset = vaddr & 0x03FFFFFFu;
    if (offset < struct_insp_anchors::kMem1SafeLowFloor) {
        return false;
    }
    if (offset > struct_insp_anchors::kMem1SizeBytes ||
        span_bytes > (struct_insp_anchors::kMem1SizeBytes - offset)) {
        return false;
    }
    return true;
}

StructInspReadFn VjMcpStructInspector::make_flat_mem1_reader(std::span<const uint8_t> mem1_bytes) {
    return [mem1_bytes](uint32_t vaddr, uint32_t length, std::vector<uint8_t>& out_bytes) -> bool {
        if (!is_valid_mem1_range(vaddr, length)) {
            return false;
        }
        const uint32_t offset = vaddr & 0x03FFFFFFu;
        if (static_cast<std::size_t>(offset) + static_cast<std::size_t>(length) > mem1_bytes.size()) {
            return false;
        }
        out_bytes.assign(mem1_bytes.begin() + static_cast<std::ptrdiff_t>(offset),
                         mem1_bytes.begin() + static_cast<std::ptrdiff_t>(offset + length));
        return true;
    };
}

bool VjMcpStructInspector::read_be_u32(uint32_t vaddr, uint32_t& out_val) const {
    if (!reader_ || !is_valid_mem1_range(vaddr, 4u)) {
        return false;
    }
    std::vector<uint8_t> buf;
    if (!reader_(vaddr, 4u, buf) || buf.size() != 4u) {
        return false;
    }
    out_val = (static_cast<uint32_t>(buf[0]) << 24u) |
              (static_cast<uint32_t>(buf[1]) << 16u) |
              (static_cast<uint32_t>(buf[2]) << 8u) |
              static_cast<uint32_t>(buf[3]);
    return true;
}

bool VjMcpStructInspector::read_be_f32(uint32_t vaddr, float& out_val) const {
    uint32_t bits = 0u;
    if (!read_be_u32(vaddr, bits)) {
        return false;
    }
    float f = 0.0f;
    std::memcpy(&f, &bits, sizeof(float));
    out_val = std::isfinite(f) ? f : 0.0f;
    return true;
}

bool VjMcpStructInspector::read_u8(uint32_t vaddr, uint8_t& out_val) const {
    if (!reader_ || !is_valid_mem1_range(vaddr, 1u)) {
        return false;
    }
    std::vector<uint8_t> buf;
    if (!reader_(vaddr, 1u, buf) || buf.size() != 1u) {
        return false;
    }
    out_val = buf[0];
    return true;
}

std::string VjMcpStructInspector::format_hex32(uint32_t v) {
    char buf[16]{};
    std::snprintf(buf, sizeof(buf), "0x%08X", static_cast<unsigned>(v));
    return std::string(buf);
}

StructInspGSysSnapshot VjMcpStructInspector::inspect_g_sys() const {
    using namespace struct_insp_anchors;
    StructInspGSysSnapshot s{};
    uint32_t ptr = 0u;
    if (!read_be_u32(kGSysPtrAddr, ptr)) {
        s.error = "Failed to read g_sys global pointer";
        return s;
    }
    if (ptr == 0u) {
        s.error = "g_sys pointer is null";
        return s;
    }
    if (!is_valid_mem1_range(ptr, kGSysMinRequiredSpan)) {
        s.base_vaddr = ptr;
        s.error      = "g_sys pointer outside valid MEM1 bounds";
        return s;
    }

    s.base_vaddr = ptr;
    bool ok = true;
    ok = ok && read_be_f32(ptr + kGSysOffViewportX, s.viewport_x);
    ok = ok && read_be_f32(ptr + kGSysOffViewportY, s.viewport_y);
    ok = ok && read_be_f32(ptr + kGSysOffViewportW, s.viewport_w);
    ok = ok && read_be_f32(ptr + kGSysOffViewportH, s.viewport_h);
    ok = ok && read_be_u32(ptr + kGSysOffMainLoopFrameCount, s.main_loop_frame_counter);
    ok = ok && read_be_u32(ptr + kGSysOffXfbFrontPtr, s.xfb_front_ptr);
    ok = ok && read_be_u32(ptr + kGSysOffXfbBackPtr, s.xfb_back_ptr);
    ok = ok && read_be_u32(ptr + kGSysOffXfbActiveDrawPtr, s.xfb_active_draw_ptr);
    ok = ok && read_be_u32(ptr + kGSysOffLastViRetraceCount, s.last_vi_retrace_count);
    ok = ok && read_be_u32(ptr + kGSysOffDifficultyUnlocks, s.difficulty_unlock_flags);
    ok = ok && read_be_u32(ptr + kGSysOffVfxActiveBitmask, s.vfx_active_bitmask);
    ok = ok && read_be_u32(ptr + kGSysOffDisplayFadeState, s.display_fade_state);
    ok = ok && read_be_f32(ptr + kGSysOffCameraFovyDeg, s.camera_fovy_deg);

    if (!ok) {
        s.error = "Partial read failure inside g_sys struct";
        return s;
    }

    s.unlocked_v_rated       = (s.difficulty_unlock_flags & kUnlockBitVRated) != 0u;
    s.unlocked_ultra_v_rated = (s.difficulty_unlock_flags & kUnlockBitUltraVRated) != 0u;
    s.vfx_slow_active        = (s.vfx_active_bitmask & kVfxBitSlow) != 0u;
    s.vfx_mach_active        = (s.vfx_active_bitmask & kVfxBitMach) != 0u;
    s.vfx_zoom_active        = (s.vfx_active_bitmask & kVfxBitZoom) != 0u;
    s.valid                  = true;
    return s;
}

StructInspTitleCtxSnapshot VjMcpStructInspector::inspect_g_title_ctx() const {
    using namespace struct_insp_anchors;
    StructInspTitleCtxSnapshot t{};
    uint32_t ptr = 0u;
    if (!read_be_u32(kGTitleCtxPtrAddr, ptr)) {
        t.error = "Failed to read g_title_ctx global pointer";
        return t;
    }
    if (ptr == 0u) {
        t.error = "g_title_ctx pointer is null";
        return t;
    }
    if (!is_valid_mem1_range(ptr, kGTitleCtxSize)) {
        t.base_vaddr = ptr;
        t.error      = "g_title_ctx pointer outside valid MEM1 bounds";
        return t;
    }

    t.base_vaddr = ptr;
    bool ok = true;
    ok = ok && read_u8(ptr + kTitleOffMajorState, t.title_major_state);
    ok = ok && read_u8(ptr + kTitleOffSubState, t.title_sub_state);
    ok = ok && read_u8(ptr + kTitleOffProgScanState, t.prog_scan_state);
    ok = ok && read_u8(ptr + kTitleOffProgScanCursor, t.prog_scan_cursor);
    ok = ok && read_u8(ptr + kTitleOffDifficultyReady, t.difficulty_ready);
    ok = ok && read_be_u32(ptr + kTitleOffProgScanTimer, t.prog_scan_timer);
    ok = ok && read_be_u32(ptr + kTitleOffIntroFrameCounter, t.intro_frame_counter);
    ok = ok && read_be_u32(ptr + kTitleOffTitleMenuPhase, t.title_menu_phase);
    if (!ok) {
        t.error = "Partial read failure inside g_title_ctx struct";
        return t;
    }
    t.valid = true;
    return t;
}

StructInspPort0PadSnapshot VjMcpStructInspector::inspect_port0_pad() const {
    using namespace struct_insp_anchors;
    StructInspPort0PadSnapshot p{};
    bool ok = true;
    ok = ok && read_be_u32(kPort0HeldAddr, p.held_mask);
    ok = ok && read_be_u32(kPort0TrigAddr, p.trig_mask);
    ok = ok && read_be_u32(kPort0ReleaseAddr, p.release_mask);
    ok = ok && read_be_u32(kPort0RepeatAddr, p.repeat_mask);
    if (!ok) {
        p.error = "Failed to read Port 0 PAD global masks";
        return p;
    }
    p.valid = true;
    return p;
}

StructInspFullReport VjMcpStructInspector::inspect_all() const {
    StructInspFullReport rep{};
    rep.g_sys       = inspect_g_sys();
    rep.g_title_ctx = inspect_g_title_ctx();
    rep.port0_pad   = inspect_port0_pad();
    return rep;
}

std::string VjMcpStructInspector::format_full_report_json(const StructInspFullReport& r) const {
    char buf[1536]{};
    std::snprintf(
        buf,
        sizeof(buf),
        "{\"g_sys\":{\"valid\":%s,\"base\":\"%s\",\"viewport\":[%.1f,%.1f,%.1f,%.1f],"
        "\"main_loop_frame_counter\":%u,\"last_vi_retrace_count\":%u,"
        "\"difficulty_unlock_flags\":\"%s\",\"unlocked_v_rated\":%s,\"unlocked_ultra_v_rated\":%s,"
        "\"vfx_active_bitmask\":\"%s\",\"vfx_slow\":%s,\"vfx_mach\":%s,\"vfx_zoom\":%s,"
        "\"camera_fovy_deg\":%.2f},"
        "\"g_title_ctx\":{\"valid\":%s,\"base\":\"%s\",\"title_major_state\":%u,\"sub_state\":%u,"
        "\"prog_scan_state\":%u,\"prog_scan_cursor\":%u,\"difficulty_ready\":%u,"
        "\"intro_frame_counter\":%u,\"title_menu_phase\":%u},"
        "\"port0_pad\":{\"valid\":%s,\"held\":\"%s\",\"trig\":\"%s\",\"release\":\"%s\",\"repeat\":\"%s\"}}",
        r.g_sys.valid ? "true" : "false",
        format_hex32(r.g_sys.base_vaddr).c_str(),
        static_cast<double>(r.g_sys.viewport_x),
        static_cast<double>(r.g_sys.viewport_y),
        static_cast<double>(r.g_sys.viewport_w),
        static_cast<double>(r.g_sys.viewport_h),
        static_cast<unsigned>(r.g_sys.main_loop_frame_counter),
        static_cast<unsigned>(r.g_sys.last_vi_retrace_count),
        format_hex32(r.g_sys.difficulty_unlock_flags).c_str(),
        r.g_sys.unlocked_v_rated ? "true" : "false",
        r.g_sys.unlocked_ultra_v_rated ? "true" : "false",
        format_hex32(r.g_sys.vfx_active_bitmask).c_str(),
        r.g_sys.vfx_slow_active ? "true" : "false",
        r.g_sys.vfx_mach_active ? "true" : "false",
        r.g_sys.vfx_zoom_active ? "true" : "false",
        static_cast<double>(r.g_sys.camera_fovy_deg),
        r.g_title_ctx.valid ? "true" : "false",
        format_hex32(r.g_title_ctx.base_vaddr).c_str(),
        static_cast<unsigned>(r.g_title_ctx.title_major_state),
        static_cast<unsigned>(r.g_title_ctx.title_sub_state),
        static_cast<unsigned>(r.g_title_ctx.prog_scan_state),
        static_cast<unsigned>(r.g_title_ctx.prog_scan_cursor),
        static_cast<unsigned>(r.g_title_ctx.difficulty_ready),
        static_cast<unsigned>(r.g_title_ctx.intro_frame_counter),
        static_cast<unsigned>(r.g_title_ctx.title_menu_phase),
        r.port0_pad.valid ? "true" : "false",
        format_hex32(r.port0_pad.held_mask).c_str(),
        format_hex32(r.port0_pad.trig_mask).c_str(),
        format_hex32(r.port0_pad.release_mask).c_str(),
        format_hex32(r.port0_pad.repeat_mask).c_str());
    return std::string(buf);
}

std::string VjMcpStructInspector::inspect_all_json() const {
    return format_full_report_json(inspect_all());
}

} // namespace vj::mcp

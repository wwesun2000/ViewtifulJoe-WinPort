#include "decompiled/vj_lift_sdk_vi_video_out.hpp"

#include <algorithm>

namespace vj::decompiled {

VjLiftSdkViVideoOut::VjLiftSdkViVideoOut() noexcept {
    reset();
}

void VjLiftSdkViVideoOut::reset() noexcept {
    state_ = ViVideoOutState{};
    state_.active_mode = vj::runtime::ViMode::Ntsc60Interlaced;
    state_.timing = vj::runtime::ViController::timing_for_mode(state_.active_mode);
    state_.pending_mode = state_.active_mode;
}

vj::runtime::ViMode VjLiftSdkViVideoOut::decode_mode_arg(uint32_t raw_mode) noexcept {
    switch (raw_mode) {
        case 1u: return vj::runtime::ViMode::Ntsc60Progressive;
        case 2u: return vj::runtime::ViMode::Pal50Interlaced;
        case 3u: return vj::runtime::ViMode::Pal60Interlaced;
        case 4u: return vj::runtime::ViMode::Pal60Progressive;
        default: return vj::runtime::ViMode::Ntsc60Interlaced;
    }
}

vj::runtime::ViMode VjLiftSdkViVideoOut::clamp_mode_for_dtv(
    vj::runtime::ViMode mode,
    bool dtv_connected
) noexcept {
    if (dtv_connected) {
        return mode;
    }
    if (mode == vj::runtime::ViMode::Ntsc60Progressive) {
        return vj::runtime::ViMode::Ntsc60Interlaced;
    }
    if (mode == vj::runtime::ViMode::Pal60Progressive) {
        return vj::runtime::ViMode::Pal60Interlaced;
    }
    return mode;
}

void VjLiftSdkViVideoOut::vi_init(vj::runtime::ViMode initial_mode) noexcept {
    const auto clamped = clamp_mode_for_dtv(initial_mode, state_.dtv_cable_connected);
    state_.initialized          = true;
    state_.active_mode          = clamped;
    state_.pending_mode         = clamped;
    state_.timing               = vj::runtime::ViController::timing_for_mode(clamped);
    state_.fb_width             = 640u;
    state_.fb_height            = static_cast<uint16_t>(state_.timing.active_lines);
    state_.pending_fb_width     = state_.fb_width;
    state_.pending_fb_height    = state_.fb_height;
    state_.black_screen         = true;
    state_.pending_black_screen = true;
    state_.current_line         = 0u;
    state_.current_field        = 0u;
    state_.has_pending_config   = false;
}

void VjLiftSdkViVideoOut::vi_configure(
    vj::runtime::ViMode mode,
    uint16_t fb_width,
    uint16_t fb_height
) noexcept {
    const auto clamped = clamp_mode_for_dtv(mode, state_.dtv_cable_connected);
    const auto spec = vj::runtime::ViController::timing_for_mode(clamped);
    state_.pending_mode       = clamped;
    state_.pending_fb_width   = (fb_width == 0u) ? 640u : (std::clamp<uint16_t>)(fb_width, 320u, 720u);
    state_.pending_fb_height  = (fb_height == 0u)
        ? static_cast<uint16_t>(spec.active_lines)
        : (std::clamp<uint16_t>)(fb_height, 240u, 576u);
    state_.has_pending_config = true;
}

void VjLiftSdkViVideoOut::vi_set_next_framebuffer(uint32_t xfb_addr) noexcept {
    // Align XFB address to 32-byte GC cache-line boundary
    state_.pending_xfb_addr = xfb_addr & ~0x1Fu;
}

void VjLiftSdkViVideoOut::vi_set_black(bool black) noexcept {
    state_.pending_black_screen = black;
}

void VjLiftSdkViVideoOut::vi_set_dtv_connected(bool connected) noexcept {
    state_.dtv_cable_connected = connected;
    if (!connected && state_.timing.progressive) {
        const auto downgraded = clamp_mode_for_dtv(state_.active_mode, false);
        state_.active_mode = downgraded;
        state_.timing = vj::runtime::ViController::timing_for_mode(downgraded);
    }
}

void VjLiftSdkViVideoOut::latch_pending() noexcept {
    if (state_.has_pending_config) {
        state_.active_mode        = clamp_mode_for_dtv(state_.pending_mode, state_.dtv_cable_connected);
        state_.timing             = vj::runtime::ViController::timing_for_mode(state_.active_mode);
        state_.fb_width           = state_.pending_fb_width;
        state_.fb_height          = state_.pending_fb_height;
        state_.has_pending_config = false;
    }
    state_.black_screen = state_.pending_black_screen;
    if (state_.pending_xfb_addr != 0u) {
        state_.active_xfb_addr = state_.pending_xfb_addr;
        state_.fbb_reg_top = state_.active_xfb_addr;
        state_.fbb_reg_bottom = state_.active_xfb_addr + static_cast<uint32_t>(state_.fb_width) * 2u;
    }
    state_.vertical_timing_reg =
        (static_cast<uint32_t>(state_.timing.active_lines) << 16u) |
        static_cast<uint32_t>(state_.timing.total_lines);
}

void VjLiftSdkViVideoOut::vi_flush() noexcept {
    latch_pending();
    ++state_.flushes_applied;
}

uint32_t VjLiftSdkViVideoOut::vi_retrace_handler(uint32_t lines_advanced) noexcept {
    const uint32_t total = (state_.timing.total_lines == 0u) ? 525u : state_.timing.total_lines;
    const uint32_t step = (lines_advanced == 0u) ? total : lines_advanced;
    const uint32_t sum = state_.current_line + step;
    const uint32_t wraps = sum / total;
    state_.current_line = sum % total;
    if (wraps > 0u) {
        state_.retrace_count += wraps;
        if (state_.timing.progressive) {
            state_.current_field = 0u;
        } else {
            state_.current_field = (state_.current_field + wraps) & 1u;
        }
        latch_pending();
    }
    return wraps;
}

uint32_t VjLiftSdkViVideoOut::vi_wait_for_retrace() noexcept {
    ++state_.waits_for_retrace;
    const uint32_t total = (state_.timing.total_lines == 0u) ? 525u : state_.timing.total_lines;
    const uint32_t remaining = (state_.current_line < total) ? (total - state_.current_line) : total;
    (void)vi_retrace_handler(remaining);
    return state_.retrace_count;
}

void VjLiftSdkViVideoOut::set_fbb_regs(uint32_t top_addr, uint32_t bottom_addr) noexcept {
    state_.fbb_reg_top = top_addr & ~0x1Fu;
    state_.fbb_reg_bottom = bottom_addr & ~0x1Fu;
}

void VjLiftSdkViVideoOut::set_vertical_regs(uint16_t active_lines, uint16_t total_lines) noexcept {
    state_.vertical_timing_reg = (static_cast<uint32_t>(active_lines) << 16u) | total_lines;
}

uint32_t VjLiftSdkViVideoOut::get_current_field_even_odd() const noexcept {
    return state_.timing.progressive ? 0u : (state_.current_field & 1u);
}

uint32_t VjLiftSdkViVideoOut::get_next_field() const noexcept {
    return state_.timing.progressive ? 0u : ((state_.current_field ^ 1u) & 1u);
}

void VjLiftSdkViVideoOut::os_init_system_call() noexcept {
    state_.syscall_initialized = true;
}

void VjLiftSdkViVideoOut::os_module_init() noexcept {
    state_.os_module_init_done = true;
}

void VjLiftSdkViVideoOut::os_reboot(uint32_t reset_code) noexcept {
    state_.reboot_requested = true;
    state_.reboot_reset_code = reset_code;
    state_.black_screen = true;
    state_.pending_black_screen = true;
}

VjLiftSdkViVideoOut* VjLiftSdkViVideoOut::as_self(void* user_ctx) noexcept {
    return static_cast<VjLiftSdkViVideoOut*>(user_ctx);
}

int32_t VjLiftSdkViVideoOut::thunk_vi_retrace_handler(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    return self ? static_cast<int32_t>(self->vi_retrace_handler(a0)) : -1;
}

int32_t VjLiftSdkViVideoOut::thunk_vi_init_internal(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->vi_init(decode_mode_arg(a0));
    return 0;
}

int32_t VjLiftSdkViVideoOut::thunk_vi_init(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->vi_init(decode_mode_arg(a0));
    return 0;
}

int32_t VjLiftSdkViVideoOut::thunk_vi_wait_for_retrace(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    return self ? static_cast<int32_t>(self->vi_wait_for_retrace()) : -1;
}

int32_t VjLiftSdkViVideoOut::thunk_set_fbb_regs(void* ctx, uint32_t a0, uint32_t a1) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->set_fbb_regs(a0, a1);
    return 0;
}

int32_t VjLiftSdkViVideoOut::thunk_set_vertical_regs(void* ctx, uint32_t a0, uint32_t a1) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->set_vertical_regs(static_cast<uint16_t>(a0 & 0xFFFFu), static_cast<uint16_t>(a1 & 0xFFFFu));
    return 0;
}

int32_t VjLiftSdkViVideoOut::thunk_vi_configure(void* ctx, uint32_t a0, uint32_t a1) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    const uint16_t w = static_cast<uint16_t>((a1 >> 16u) & 0xFFFFu);
    const uint16_t h = static_cast<uint16_t>(a1 & 0xFFFFu);
    self->vi_configure(decode_mode_arg(a0), w, h);
    return 0;
}

int32_t VjLiftSdkViVideoOut::thunk_vi_flush(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->vi_flush();
    return 0;
}

int32_t VjLiftSdkViVideoOut::thunk_vi_set_next_fb(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->vi_set_next_framebuffer(a0);
    return 0;
}

int32_t VjLiftSdkViVideoOut::thunk_vi_set_black(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->vi_set_black(a0 != 0u);
    return 0;
}

int32_t VjLiftSdkViVideoOut::thunk_get_current_field(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    return self ? static_cast<int32_t>(self->get_current_field_even_odd()) : -1;
}

int32_t VjLiftSdkViVideoOut::thunk_get_next_field(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    return self ? static_cast<int32_t>(self->get_next_field()) : -1;
}

int32_t VjLiftSdkViVideoOut::thunk_get_current_line(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    return self ? static_cast<int32_t>(self->get_current_line()) : -1;
}

int32_t VjLiftSdkViVideoOut::thunk_get_dtv_status(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    return self ? static_cast<int32_t>(self->get_dtv_status()) : -1;
}

int32_t VjLiftSdkViVideoOut::thunk_os_init_syscall(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->os_init_system_call();
    return 0;
}

int32_t VjLiftSdkViVideoOut::thunk_os_module_init(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->os_module_init();
    return 0;
}

int32_t VjLiftSdkViVideoOut::thunk_os_reboot(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->os_reboot(a0);
    return 0;
}

const std::array<ViVideoSdkEntryDescriptor, VjLiftSdkViVideoOut::kVerifiedEntryCount>&
VjLiftSdkViVideoOut::descriptors() noexcept {
    static constexpr std::array<ViVideoSdkEntryDescriptor, kVerifiedEntryCount> kTable{{
        // vi.o (14)
        {kVaVIRetraceHandler,       560u,  "vi.o",       "__VIRetraceHandler",     &thunk_vi_retrace_handler},
        {kVaVIInitInternal,         512u,  "vi.o",       "__VIInit",               &thunk_vi_init_internal},
        {kVaVIInit,                 1200u, "vi.o",       "VIInit",                 &thunk_vi_init},
        {kVaVIWaitForRetrace,       84u,   "vi.o",       "VIWaitForRetrace",       &thunk_vi_wait_for_retrace},
        {kVaSetFbbRegs,             724u,  "vi.o",       "setFbbRegs",             &thunk_set_fbb_regs},
        {kVaSetVerticalRegs,        416u,  "vi.o",       "setVerticalRegs",        &thunk_set_vertical_regs},
        {kVaVIConfigure,            2088u, "vi.o",       "VIConfigure",            &thunk_vi_configure},
        {kVaVIFlush,                304u,  "vi.o",       "VIFlush",                &thunk_vi_flush},
        {kVaVISetNextFrameBuffer,   108u,  "vi.o",       "VISetNextFrameBuffer",   &thunk_vi_set_next_fb},
        {kVaVISetBlack,             124u,  "vi.o",       "VISetBlack",             &thunk_vi_set_black},
        {kVaGetCurrentFieldEvenOdd, 104u,  "vi.o",       "getCurrentFieldEvenOdd", &thunk_get_current_field},
        {kVaVIGetNextField,         168u,  "vi.o",       "VIGetNextField",         &thunk_get_next_field},
        {kVaVIGetCurrentLine,       152u,  "vi.o",       "VIGetCurrentLine",       &thunk_get_current_line},
        {kVaVIGetDTVStatus,         60u,   "vi.o",       "VIGetDTVStatus",         &thunk_get_dtv_status},
        // OSSync.o (1)
        {kVaOSInitSystemCall,       100u,  "OSSync.o",   "__OSInitSystemCall",     &thunk_os_init_syscall},
        // OSLink.o (1)
        {kVaOSModuleInit,           24u,   "OSLink.o",   "__OSModuleInit",         &thunk_os_module_init},
        // OSReboot.o (1)
        {kVaOSReboot,               832u,  "OSReboot.o", "__OSReboot",             &thunk_os_reboot}
    }};
    return kTable;
}

size_t VjLiftSdkViVideoOut::register_known_entries(DecompDispatchRegistry& registry) {
    size_t count = 0u;
    for (const auto& d : descriptors()) {
        if (registry.register_known_entry_point(d.ppc_va, d.symbol_name)) {
            ++count;
        }
    }
    return count;
}

size_t VjLiftSdkViVideoOut::register_all_handlers(
    DecompDispatchRegistry& registry,
    bool allow_override
) {
    size_t registered = 0u;
    for (const auto& d : descriptors()) {
        if (registry.register_handler(d.ppc_va, d.symbol_name, d.handler, allow_override) ==
            DispatchRegisterStatus::Ok) {
            ++registered;
        }
    }
    return registered;
}

} // namespace vj::decompiled

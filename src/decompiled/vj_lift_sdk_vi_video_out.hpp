#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Lifted Dolphin SDK Units:
//   vi.o (14), OSSync.o (1), OSLink.o (1), OSReboot.o (1)
// Every 0x80xxxxxx entry address is verbatim from re_data/vj_sdk_matches.json
// and verified present in re_data/vj_text_symbols.json (.text 0x80003100..0x801F6760).
// Standalone C++20 (/std:c++20 /W4 /utf-8 clean), zero <windows.h> dependency.
// ============================================================================

#include "decompiled/vj_decomp_dispatch_registry.hpp"
#include "runtime/vj_dolphin_vi_exi_si.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vj::decompiled {

struct ViVideoSdkEntryDescriptor {
    uint32_t         ppc_va = 0u;
    uint32_t         byte_size = 0u;
    const char*      unit_name = "";
    const char*      symbol_name = "";
    LiftedDispatchFn handler = nullptr;
};

struct ViVideoOutState {
    bool                       initialized          = false;
    vj::runtime::ViMode        active_mode          = vj::runtime::ViMode::Ntsc60Interlaced;
    vj::runtime::ViTimingSpec  timing{};
    uint16_t                   fb_width             = 640u;
    uint16_t                   fb_height            = 480u;
    uint16_t                   pending_fb_width     = 640u;
    uint16_t                   pending_fb_height    = 480u;
    vj::runtime::ViMode        pending_mode         = vj::runtime::ViMode::Ntsc60Interlaced;
    bool                       has_pending_config   = false;
    bool                       black_screen         = true;
    bool                       pending_black_screen = true;
    bool                       dtv_cable_connected  = true;
    uint32_t                   active_xfb_addr      = 0u;
    uint32_t                   pending_xfb_addr     = 0u;
    uint32_t                   retrace_count        = 0u;
    uint32_t                   current_line         = 0u;
    uint32_t                   current_field        = 0u; // 0 = even/top, 1 = odd/bottom
    uint32_t                   fbb_reg_top          = 0u;
    uint32_t                   fbb_reg_bottom       = 0u;
    uint32_t                   vertical_timing_reg  = 0u;
    bool                       syscall_initialized  = false;
    bool                       os_module_init_done  = false;
    bool                       reboot_requested     = false;
    uint32_t                   reboot_reset_code    = 0u;
    uint64_t                   flushes_applied      = 0ull;
    uint64_t                   waits_for_retrace    = 0ull;
};

class VjLiftSdkViVideoOut {
public:
    static constexpr uint32_t kTextStart = 0x80003100u;
    static constexpr uint32_t kTextEnd   = 0x801F6760u;

    // vi.o (14 verified entry points)
    static constexpr uint32_t kVaVIRetraceHandler       = 0x801CD36Cu;
    static constexpr uint32_t kVaVIInitInternal         = 0x801CD63Cu;
    static constexpr uint32_t kVaVIInit                 = 0x801CD83Cu;
    static constexpr uint32_t kVaVIWaitForRetrace       = 0x801CDCECu;
    static constexpr uint32_t kVaSetFbbRegs             = 0x801CDD40u;
    static constexpr uint32_t kVaSetVerticalRegs        = 0x801CE014u;
    static constexpr uint32_t kVaVIConfigure            = 0x801CE1B4u;
    static constexpr uint32_t kVaVIFlush                = 0x801CE9DCu;
    static constexpr uint32_t kVaVISetNextFrameBuffer   = 0x801CEB0Cu;
    static constexpr uint32_t kVaVISetBlack             = 0x801CEB78u;
    static constexpr uint32_t kVaGetCurrentFieldEvenOdd = 0x801CEBFCu;
    static constexpr uint32_t kVaVIGetNextField         = 0x801CEC64u;
    static constexpr uint32_t kVaVIGetCurrentLine       = 0x801CED0Cu;
    static constexpr uint32_t kVaVIGetDTVStatus         = 0x801CEE0Cu;

    // OSSync.o (1 verified entry point)
    static constexpr uint32_t kVaOSInitSystemCall       = 0x801C2A6Cu;

    // OSLink.o (1 verified entry point)
    static constexpr uint32_t kVaOSModuleInit           = 0x801C1288u;

    // OSReboot.o (1 verified entry point)
    static constexpr uint32_t kVaOSReboot               = 0x801C44A4u;

    static constexpr size_t kVerifiedEntryCount = 17u;

    VjLiftSdkViVideoOut() noexcept;

    void reset() noexcept;

    // Direct C++ helpers mirroring lifted vi.o / OSSync / OSLink / OSReboot semantics
    void vi_init(vj::runtime::ViMode initial_mode = vj::runtime::ViMode::Ntsc60Interlaced) noexcept;
    void vi_configure(vj::runtime::ViMode mode, uint16_t fb_width, uint16_t fb_height) noexcept;
    void vi_set_next_framebuffer(uint32_t xfb_addr) noexcept;
    void vi_set_black(bool black) noexcept;
    void vi_set_dtv_connected(bool connected) noexcept;
    void vi_flush() noexcept;
    uint32_t vi_retrace_handler(uint32_t lines_advanced = 0u) noexcept;
    uint32_t vi_wait_for_retrace() noexcept;
    void set_fbb_regs(uint32_t top_addr, uint32_t bottom_addr) noexcept;
    void set_vertical_regs(uint16_t active_lines, uint16_t total_lines) noexcept;

    [[nodiscard]] uint32_t get_current_field_even_odd() const noexcept;
    [[nodiscard]] uint32_t get_next_field() const noexcept;
    [[nodiscard]] uint32_t get_current_line() const noexcept { return state_.current_line; }
    [[nodiscard]] uint32_t get_dtv_status() const noexcept { return state_.dtv_cable_connected ? 1u : 0u; }
    [[nodiscard]] bool is_in_vblank() const noexcept {
        return state_.current_line >= state_.timing.vblank_start_line;
    }

    void os_init_system_call() noexcept;
    void os_module_init() noexcept;
    void os_reboot(uint32_t reset_code) noexcept;

    [[nodiscard]] const ViVideoOutState& state() const noexcept { return state_; }

    [[nodiscard]] static const std::array<ViVideoSdkEntryDescriptor, kVerifiedEntryCount>& descriptors() noexcept;
    [[nodiscard]] static size_t register_known_entries(DecompDispatchRegistry& registry);
    [[nodiscard]] static size_t register_all_handlers(
        DecompDispatchRegistry& registry,
        bool allow_override = false
    );

private:
    static VjLiftSdkViVideoOut* as_self(void* user_ctx) noexcept;
    static vj::runtime::ViMode decode_mode_arg(uint32_t raw_mode) noexcept;
    static vj::runtime::ViMode clamp_mode_for_dtv(vj::runtime::ViMode mode, bool dtv_connected) noexcept;
    void latch_pending() noexcept;

    static int32_t thunk_vi_retrace_handler(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_vi_init_internal(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_vi_init(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_vi_wait_for_retrace(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_set_fbb_regs(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_set_vertical_regs(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_vi_configure(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_vi_flush(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_vi_set_next_fb(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_vi_set_black(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_get_current_field(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_get_next_field(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_get_current_line(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_get_dtv_status(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_os_init_syscall(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_os_module_init(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_os_reboot(void* ctx, uint32_t a0, uint32_t a1);

    ViVideoOutState state_{};
};

} // namespace vj::decompiled

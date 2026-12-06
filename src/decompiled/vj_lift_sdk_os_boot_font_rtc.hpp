#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Lifted Dolphin SDK:
//   OS.o / OSFont.o / OSRtc.o / OSReset.o / OSResetSW.o / OSError.o
// Every 0x80xxxxxx entry-point address is verified verbatim against
// re_data/vj_sdk_matches.json and re_data/vj_text_symbols.json (GVFJ08 Rev 0).
// Standalone C++20, zero fabricated addresses, MSVC /W4 clean.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "decompiled/vj_decomp_dispatch_registry.hpp"
#include "runtime/vj_ppc_runtime.hpp"

namespace vj::decompiled {

namespace sdk_os_boot_anchors {

// OS.o (7 verified symbols)
inline constexpr uint32_t kOSFPRInit               = 0x801BD404u;
inline constexpr uint32_t kOSGetConsoleType        = 0x801BD52Cu;
inline constexpr uint32_t kOSInit                  = 0x801BD6B8u;
inline constexpr uint32_t kOSSetExceptionHandler   = 0x801BDD38u;
inline constexpr uint32_t kOSPSInit                = 0x801BDE5Cu;
inline constexpr uint32_t kOSGetDIConfig           = 0x801BDEB0u;
inline constexpr uint32_t kOSRegisterVersion       = 0x801BDEC4u;

// OSFont.o (6 verified symbols)
inline constexpr uint32_t kGetFontCode             = 0x801BFFF0u;
inline constexpr uint32_t kDecode                  = 0x801C018Cu;
inline constexpr uint32_t kOSGetFontEncode         = 0x801C0300u;
inline constexpr uint32_t kReadROM                 = 0x801C0358u;
inline constexpr uint32_t kOSLoadFont              = 0x801C03E4u;
inline constexpr uint32_t kOSGetFontTexel          = 0x801C0718u;

// OSRtc.o (15 verified symbols)
inline constexpr uint32_t kWriteSramCallback       = 0x801C1EFCu;
inline constexpr uint32_t kWriteSram               = 0x801C1F5Cu;
inline constexpr uint32_t kOSInitSram              = 0x801C2074u;
inline constexpr uint32_t kOSLockSram              = 0x801C21A8u;
inline constexpr uint32_t kOSLockSramEx            = 0x801C2204u;
inline constexpr uint32_t kUnlockSram              = 0x801C2260u;
inline constexpr uint32_t kOSUnlockSram            = 0x801C2568u;
inline constexpr uint32_t kOSUnlockSramEx          = 0x801C258Cu;
inline constexpr uint32_t kOSSyncSram              = 0x801C25B0u;
inline constexpr uint32_t kOSReadROM               = 0x801C25C0u;
inline constexpr uint32_t kOSGetSoundMode          = 0x801C26E4u;
inline constexpr uint32_t kOSSetSoundMode          = 0x801C2764u;
inline constexpr uint32_t kOSGetProgressiveMode    = 0x801C2808u;
inline constexpr uint32_t kOSSetProgressiveMode    = 0x801C2878u;
inline constexpr uint32_t kOSGetWirelessID         = 0x801C291Cu;

// OSReset.o (5 verified symbols)
inline constexpr uint32_t kOSRegisterResetFunction = 0x801C177Cu;
inline constexpr uint32_t kReset                   = 0x801C1800u;
inline constexpr uint32_t kOSDoHotReset            = 0x801C1870u;
inline constexpr uint32_t kOSResetSystem           = 0x801C18B8u;
inline constexpr uint32_t kOSGetResetCode          = 0x801C1B40u;

// OSResetSW.o (2 verified symbols)
inline constexpr uint32_t kOSResetSWIrqHandler     = 0x801C1B70u;
inline constexpr uint32_t kOSGetResetButtonState   = 0x801C1C64u;

// OSError.o (3 verified symbols)
inline constexpr uint32_t kOSReport                = 0x801BF944u;
inline constexpr uint32_t kOSPanic                 = 0x801BF9C4u;
inline constexpr uint32_t kOSSetErrorHandler       = 0x801BFAF0u;

inline constexpr size_t kTotalVerifiedSymbols      = 38u;

} // namespace sdk_os_boot_anchors

struct OsBootFontRtcState {
    static constexpr size_t   kMaxExceptions     = 16u;
    static constexpr size_t   kMaxErrorHandlers  = 17u;
    static constexpr uint32_t kDefaultConsoleRev = 0x00000001u; // Retail GameCube
    static constexpr uint32_t kSramBufferVa      = vj::runtime::kGcRamBase + 0x017C8000u;
    static constexpr uint32_t kSramExOffset      = 20u;
    static constexpr uint32_t kSramTotalBytes    = 64u;

    // OS.o state
    bool     os_initialized         = false;
    bool     fpr_initialized        = false;
    bool     ps_initialized         = false;
    uint32_t console_type           = kDefaultConsoleRev;
    uint32_t di_config              = 0x00000001u;
    std::array<uint32_t, kMaxExceptions> exception_handlers{};
    std::vector<std::string> registered_versions{};

    // OSFont.o state
    uint16_t font_encode            = 1u; // 0 = ANSI, 1 = Shift-JIS (GVFJ08 JP)
    uint32_t loaded_font_header_va  = 0u;
    uint32_t font_texel_calls       = 0u;
    uint32_t font_rom_reads         = 0u;
    uint32_t font_decode_calls      = 0u;

    // OSRtc.o / SRAM state
    bool     sram_initialized       = false;
    bool     sram_locked            = false;
    bool     sram_synced            = true;
    uint32_t sram_writes            = 0u;
    uint32_t sound_mode             = 1u; // 0 = Mono, 1 = Stereo
    uint32_t progressive_mode       = 1u; // 0 = Interlaced, 1 = Progressive (480p)
    std::array<uint16_t, 4u> wireless_ids{ 0x1100u, 0x2200u, 0x3300u, 0x4400u };

    // OSReset.o / OSResetSW.o state
    std::vector<uint32_t> reset_info_list{};
    uint32_t reset_calls            = 0u;
    uint32_t hot_reset_code         = 0u;
    uint32_t last_reset_mode        = 0u;
    bool     reset_button_pressed   = false;
    uint32_t reset_sw_irq_count     = 0u;

    // OSError.o state
    std::array<uint32_t, kMaxErrorHandlers> error_handlers{};
    std::vector<std::string> os_report_log{};
    bool     panicked               = false;
    std::string last_panic_message{};

    void reset() noexcept;
};

struct OsBootFontRtcExecContext {
    OsBootFontRtcState*      state = nullptr;
    vj::runtime::PPCContext* ctx   = nullptr;
    vj::runtime::Memory*     mem   = nullptr;
};

[[nodiscard]] size_t register_os_boot_font_rtc_known_entries(DecompDispatchRegistry& reg);
[[nodiscard]] size_t register_os_boot_font_rtc_hooks(
    DecompDispatchRegistry& reg,
    bool allow_override = false);

// Direct C++ entry points
int32_t lift_os_init(OsBootFontRtcState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem);
int32_t lift_os_load_font(OsBootFontRtcState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem);
int32_t lift_os_get_font_texel(OsBootFontRtcState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem);
int32_t lift_os_init_sram(OsBootFontRtcState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem);
int32_t lift_os_reset_system(OsBootFontRtcState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem);

} // namespace vj::decompiled

#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Lifted Dolphin SDK:
//   EXIBios.o / EXIUart.o / SIBios.o / SISamplingRate.o / Pad.o / Padclamp.o
// Every 0x80xxxxxx entry-point address is verified verbatim against
// re_data/vj_sdk_matches.json and re_data/vj_text_symbols.json (GVFJ08 Rev 0).
// Standalone C++20, zero fabricated addresses, MSVC /W4 clean.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

#include "decompiled/vj_decomp_dispatch_registry.hpp"
#include "runtime/vj_ppc_runtime.hpp"

namespace vj::decompiled {

namespace sdk_exi_si_pad_anchors {

// EXIBios.o (23 verified symbols)
inline constexpr uint32_t kSetExiInterruptMask        = 0x801C47E4u;
inline constexpr uint32_t kEXIImm                     = 0x801C48D8u;
inline constexpr uint32_t kEXIImmEx                   = 0x801C4B34u;
inline constexpr uint32_t kEXIDma                     = 0x801C4BD4u;
inline constexpr uint32_t kEXISync                    = 0x801C4CC0u;
inline constexpr uint32_t kEXIClearInterrupts         = 0x801C4F0Cu;
inline constexpr uint32_t kEXISetExiCallback          = 0x801C4F54u;
inline constexpr uint32_t kPrivateEXIProbe            = 0x801C4FD0u;
inline constexpr uint32_t kEXIProbe                   = 0x801C5144u;
inline constexpr uint32_t kEXIProbeEx                 = 0x801C51C4u;
inline constexpr uint32_t kEXIAttach                  = 0x801C5278u;
inline constexpr uint32_t kEXIDetach                  = 0x801C5384u;
inline constexpr uint32_t kEXISelect                  = 0x801C5440u;
inline constexpr uint32_t kEXIDeselect                = 0x801C556Cu;
inline constexpr uint32_t kEXIIntrruptHandler         = 0x801C567Cu;
inline constexpr uint32_t kTCIntrruptHandler          = 0x801C5744u;
inline constexpr uint32_t kEXTIntrruptHandler         = 0x801C595Cu;
inline constexpr uint32_t kEXIInit                    = 0x801C5A2Cu;
inline constexpr uint32_t kEXILock                    = 0x801C5C00u;
inline constexpr uint32_t kEXIUnlock                  = 0x801C5CF4u;
inline constexpr uint32_t kEXIGetState                = 0x801C5DD0u;
inline constexpr uint32_t kUnlockedHandler            = 0x801C5DE8u;
inline constexpr uint32_t kEXIGetID                   = 0x801C5E10u;

// EXIUart.o (4 verified symbols)
inline constexpr uint32_t kProbeBarnacle              = 0x801C61C0u;
inline constexpr uint32_t kOSEnableBarnacle           = 0x801C634Cu;
inline constexpr uint32_t kInitializeUART             = 0x801C6508u;
inline constexpr uint32_t kWriteUARTN                 = 0x801C6578u;

// SIBios.o (19 verified symbols)
inline constexpr uint32_t kCompleteTransfer           = 0x801C67F0u;
inline constexpr uint32_t kSIInterruptHandler         = 0x801C6AECu;
inline constexpr uint32_t kSIEnablePollingInterrupt   = 0x801C6E30u;
inline constexpr uint32_t kSIRegisterPollingHandler   = 0x801C6EC8u;
inline constexpr uint32_t kSIUnregisterPollingHandler = 0x801C6F94u;
inline constexpr uint32_t kSIInit                     = 0x801C7088u;
inline constexpr uint32_t kPrivateSITransfer          = 0x801C713Cu;
inline constexpr uint32_t kSIGetStatus                = 0x801C7348u;
inline constexpr uint32_t kSISetCommand               = 0x801C73C4u;
inline constexpr uint32_t kSITransferCommands         = 0x801C73D8u;
inline constexpr uint32_t kSISetXY                    = 0x801C73E8u;
inline constexpr uint32_t kSIEnablePolling            = 0x801C7454u;
inline constexpr uint32_t kSIDisablePolling           = 0x801C74F0u;
inline constexpr uint32_t kSIGetResponseRaw           = 0x801C755Cu;
inline constexpr uint32_t kSIGetResponse              = 0x801C7630u;
inline constexpr uint32_t kSIAlarmHandler             = 0x801C76F4u;
inline constexpr uint32_t kGetTypeCallback            = 0x801C78ECu;
inline constexpr uint32_t kSIGetType                  = 0x801C7B84u;
inline constexpr uint32_t kSIGetTypeAsync             = 0x801C7D48u;

// SISamplingRate.o (2 verified symbols)
inline constexpr uint32_t kSISetSamplingRate          = 0x801C7E84u;
inline constexpr uint32_t kSIRefreshSamplingRate      = 0x801C7F68u;

// Pad.o (16 verified symbols)
inline constexpr uint32_t kUpdateOrigin               = 0x801CF08Cu;
inline constexpr uint32_t kPADOriginCallback          = 0x801CF230u;
inline constexpr uint32_t kPADOriginUpdateCallback    = 0x801CF2F4u;
inline constexpr uint32_t kPADProbeCallback           = 0x801CF3B4u;
inline constexpr uint32_t kPADTypeAndStatusCallback   = 0x801CF48Cu;
inline constexpr uint32_t kPADReceiveCheckCallback    = 0x801CF7B8u;
inline constexpr uint32_t kPADReset                   = 0x801CF8ECu;
inline constexpr uint32_t kPADRecalibrate             = 0x801CF9ECu;
inline constexpr uint32_t kPADInit                    = 0x801CFAF0u;
inline constexpr uint32_t kPADRead                    = 0x801CFD08u;
inline constexpr uint32_t kPADControlMotor            = 0x801D00D4u;
inline constexpr uint32_t kSPEC2MakeStatus            = 0x801D04C0u;
inline constexpr uint32_t kPADOnReset                 = 0x801D08B8u;
inline constexpr uint32_t kSamplingHandler            = 0x801D0A4Cu;
inline constexpr uint32_t kPADSetSamplingCallback     = 0x801D0AACu;
inline constexpr uint32_t kPADDisableRecalibration    = 0x801D0B00u;

// Padclamp.o (2 verified symbols)
inline constexpr uint32_t kClampStick                 = 0x801CEE48u;
inline constexpr uint32_t kPADClamp                   = 0x801CEF78u;

inline constexpr size_t kTotalVerifiedSymbols         = 66u;

} // namespace sdk_exi_si_pad_anchors

struct ExiChannelState {
    uint32_t state_flags       = 0u;
    bool     attached          = false;
    bool     selected          = false;
    bool     locked            = false;
    uint32_t selected_dev      = 0u;
    uint32_t selected_freq     = 0u;
    uint32_t exi_callback_va   = 0u;
    uint32_t ext_callback_va   = 0u;
    uint32_t device_id         = 0x00000004u; // Standard 59-block GC MemCard ID on chan 0
    uint32_t imm_transfers     = 0u;
    uint32_t dma_transfers     = 0u;
    uint32_t irq_mask          = 0u;
};

struct PadPortInput {
    bool     connected    = false;
    uint16_t button       = 0u;
    int8_t   stick_x      = 0;
    int8_t   stick_y      = 0;
    int8_t   substick_x   = 0;
    int8_t   substick_y   = 0;
    uint8_t  trigger_l    = 0u;
    uint8_t  trigger_r    = 0u;
    uint8_t  analog_a     = 0u;
    uint8_t  analog_b     = 0u;
    int8_t   err          = -1; // PAD_ERR_NO_CONTROLLER
    uint32_t motor_cmd    = 0u; // 0=STOP, 1=RUMBLE, 2=STOP_HARD
};

struct ExiSiPadState {
    static constexpr size_t   kExiChannels     = 3u;
    static constexpr size_t   kSiChannels      = 4u;
    static constexpr uint32_t kPadStatusBytes  = 12u; // sizeof(PADStatus) in Dolphin SDK
    static constexpr uint32_t kSiGcPadTypeId   = 0x09000000u; // SI_GC_CONTROLLER

    // EXI state
    bool exi_initialized = false;
    std::array<ExiChannelState, kExiChannels> exi{};
    bool uart_initialized = false;
    std::string uart_log{};

    // SI state
    bool si_initialized = false;
    uint32_t si_polling_mask = 0u;
    uint32_t si_sampling_rate = 0u;
    uint32_t si_xy_lines = 0u;
    uint32_t si_xy_times = 0u;
    uint32_t si_polling_handler_va = 0u;
    uint32_t si_transfer_count = 0u;
    std::array<uint32_t, kSiChannels> si_cmd{};
    std::array<uint32_t, kSiChannels> si_type{ kSiGcPadTypeId, 0u, 0u, 0u };
    std::array<uint32_t, kSiChannels> si_resp_hi{};
    std::array<uint32_t, kSiChannels> si_resp_lo{};

    // PAD state
    bool pad_initialized = false;
    bool pad_recal_disabled = false;
    uint32_t pad_sampling_cb_va = 0u;
    uint32_t pad_reset_mask = 0u;
    uint32_t pad_read_calls = 0u;
    std::array<PadPortInput, kSiChannels> pads{};

    void reset() noexcept;
};

struct ExiSiPadExecContext {
    ExiSiPadState*           state = nullptr;
    vj::runtime::PPCContext* ctx   = nullptr;
    vj::runtime::Memory*     mem   = nullptr;
};

[[nodiscard]] size_t register_exi_si_pad_known_entries(DecompDispatchRegistry& reg);
[[nodiscard]] size_t register_exi_si_pad_hooks(
    DecompDispatchRegistry& reg,
    bool allow_override = false);

// Direct C++ entry points
int32_t lift_pad_read(ExiSiPadState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem);
int32_t lift_pad_clamp(ExiSiPadState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem);
int32_t lift_pad_control_motor(ExiSiPadState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem);
int32_t lift_exi_get_id(ExiSiPadState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem);

} // namespace vj::decompiled

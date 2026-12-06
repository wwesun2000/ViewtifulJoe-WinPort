#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Lifted Dolphin SDK AX Audio & AI Subsystem
// Covers verified GVFJ08 Rev 0 units:
//   AX.o / AXAlloc.o / AXAux.o / AXCL.o / AXOut.o / AXSPB.o / AXVPB.o / ai.o
// Every 0x80xxxxxx entry-point address matches re_data/vj_text_symbols.json
// and re_data/vj_sdk_matches.json verbatim. Zero fabricated addresses.
// ============================================================================

#include "vj_decomp_dispatch_registry.hpp"
#include "runtime/vj_ppc_runtime.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace vj::decompiled {

struct AxAudioVerifiedEntry {
    uint32_t ppc_va = 0u;
    std::string_view unit_name{};
    std::string_view symbol_name{};
};

namespace ax_audio_anchors {

// AX.o (1)
inline constexpr uint32_t kAxInitVa                   = 0x801D3288u;

// AXAlloc.o (10)
inline constexpr uint32_t kAxGetStackHeadVa           = 0x801D32C4u;
inline constexpr uint32_t kAxServiceCallbackStackVa   = 0x801D32DCu;
inline constexpr uint32_t kAxAllocInitVa              = 0x801D3350u;
inline constexpr uint32_t kAxPushFreeStackVa          = 0x801D3404u;
inline constexpr uint32_t kAxPushCallbackStackVa      = 0x801D3424u;
inline constexpr uint32_t kAxPopCallbackStackVa       = 0x801D3434u;
inline constexpr uint32_t kAxRemoveFromStackVa        = 0x801D3450u;
inline constexpr uint32_t kAxFreeVoiceVa              = 0x801D34E4u;
inline constexpr uint32_t kAxAcquireVoiceVa           = 0x801D3564u;
inline constexpr uint32_t kAxSetVoicePriorityVa       = 0x801D36D8u;

// AXAux.o (12)
inline constexpr uint32_t kAxAuxInitVa                = 0x801D3780u;
inline constexpr uint32_t kAxGetAuxAInputVa           = 0x801D3864u;
inline constexpr uint32_t kAxGetAuxAInputDpl2Va       = 0x801D3898u;
inline constexpr uint32_t kAxGetAuxAOutputVa          = 0x801D38B8u;
inline constexpr uint32_t kAxGetAuxAOutputDpl2RVa     = 0x801D38D4u;
inline constexpr uint32_t kAxGetAuxAOutputDpl2LsVa    = 0x801D38F4u;
inline constexpr uint32_t kAxGetAuxAOutputDpl2RsVa    = 0x801D3914u;
inline constexpr uint32_t kAxGetAuxBInputVa           = 0x801D3934u;
inline constexpr uint32_t kAxGetAuxBOutputVa          = 0x801D3968u;
inline constexpr uint32_t kAxGetAuxBForDpl2Va         = 0x801D3984u;
inline constexpr uint32_t kAxGetAuxBOutputDpl2Va      = 0x801D39A0u;
inline constexpr uint32_t kAxProcessAuxVa             = 0x801D39BCu;

// AXCL.o (5)
inline constexpr uint32_t kAxGetCommandListCyclesVa   = 0x801D3C10u;
inline constexpr uint32_t kAxGetCommandListAddressVa  = 0x801D3C18u;
inline constexpr uint32_t kAxNextFrameVa              = 0x801D3C54u;
inline constexpr uint32_t kAxClInitVa                 = 0x801D4304u;
inline constexpr uint32_t kAxSetModeVa                = 0x801D4328u;

// AXOut.o (4)
inline constexpr uint32_t kAxOutNewFrameVa            = 0x801D433Cu;
inline constexpr uint32_t kAxDspResumeCallbackVa      = 0x801D4538u;
inline constexpr uint32_t kAxOutInitDspVa             = 0x801D45BCu;
inline constexpr uint32_t kAxOutInitVa                = 0x801D4688u;

// AXSPB.o (4)
inline constexpr uint32_t kAxGetStudioVa              = 0x801D49D0u;
inline constexpr uint32_t kAxPrintStudioVa            = 0x801D49DCu;
inline constexpr uint32_t kAxSpbInitVa                = 0x801D4DD4u;
inline constexpr uint32_t kAxDepopVoiceVa             = 0x801D4E00u;

// AXVPB.o (19)
inline constexpr uint32_t kAxGetNumVoicesVa           = 0x801D4E94u;
inline constexpr uint32_t kAxServiceVpbVa             = 0x801D4E9Cu;
inline constexpr uint32_t kAxSyncPbsVa                = 0x801D55A4u;
inline constexpr uint32_t kAxGetPbsVa                 = 0x801D580Cu;
inline constexpr uint32_t kAxSetPbDefaultVa           = 0x801D5818u;
inline constexpr uint32_t kAxVpbInitVa                = 0x801D5854u;
inline constexpr uint32_t kAxSetVoiceSrcTypeVa        = 0x801D5A50u;
inline constexpr uint32_t kAxSetVoiceStateVa          = 0x801D5B14u;
inline constexpr uint32_t kAxSetVoiceTypeVa           = 0x801D5B70u;
inline constexpr uint32_t kAxSetVoiceItdOnVa          = 0x801D5BBCu;
inline constexpr uint32_t kAxSetVoiceItdTargetVa      = 0x801D5C20u;
inline constexpr uint32_t kAxSetVoiceAddrVa           = 0x801D5C7Cu;
inline constexpr uint32_t kAxSetVoiceLoopVa           = 0x801D5D8Cu;
inline constexpr uint32_t kAxSetVoiceLoopAddrVa       = 0x801D5DD8u;
inline constexpr uint32_t kAxSetVoiceEndAddrVa        = 0x801D5E2Cu;
inline constexpr uint32_t kAxSetVoiceAdpcmVa          = 0x801D5E80u;
inline constexpr uint32_t kAxSetVoiceSrcVa            = 0x801D5F24u;
inline constexpr uint32_t kAxSetVoiceSrcRatioVa       = 0x801D5FBCu;
inline constexpr uint32_t kAxSetVoiceAdpcmLoopVa      = 0x801D6054u;

// ai.o (18)
inline constexpr uint32_t kAiRegisterDmaCallbackVa    = 0x801D0B7Cu;
inline constexpr uint32_t kAiInitDmaVa                = 0x801D0BC0u;
inline constexpr uint32_t kAiStartDmaVa               = 0x801D0C48u;
inline constexpr uint32_t kAiSetStreamPlayStateVa     = 0x801D0C60u;
inline constexpr uint32_t kAiGetStreamPlayStateVa     = 0x801D0D38u;
inline constexpr uint32_t kAiSetDspSampleRateVa       = 0x801D0D48u;
inline constexpr uint32_t kAiGetDspSampleRateVa       = 0x801D0E28u;
inline constexpr uint32_t kAiSetStreamSampleRateVa    = 0x801D0E3Cu;
inline constexpr uint32_t kAiGetStreamSampleRateVa    = 0x801D0F10u;
inline constexpr uint32_t kAiSetStreamVolLeftVa       = 0x801D0F20u;
inline constexpr uint32_t kAiGetStreamVolLeftVa       = 0x801D0F3Cu;
inline constexpr uint32_t kAiSetStreamVolRightVa      = 0x801D0F4Cu;
inline constexpr uint32_t kAiGetStreamVolRightVa      = 0x801D0F68u;
inline constexpr uint32_t kAiInitVa                   = 0x801D0F78u;
inline constexpr uint32_t kAiAisHandlerVa             = 0x801D10E4u;
inline constexpr uint32_t kAiAidHandlerVa             = 0x801D1160u;
inline constexpr uint32_t kAiCallbackStackSwitchVa    = 0x801D120Cu;
inline constexpr uint32_t kAiSrcInitVa                = 0x801D1264u;

} // namespace ax_audio_anchors

inline constexpr uint32_t kAxMaxVoices      = 64u;
inline constexpr uint32_t kAxPriorityLevels = 32u;
inline constexpr uint32_t kAxVpbStride      = 0x100u;
inline constexpr uint32_t kAxPbStride       = 0x80u;
inline constexpr uint32_t kAxAuxBufBytes    = 0x280u; // 160 samples * 4 bytes

// Guest MEM1 arena offsets (relative to vj::runtime::kGcRamBase)
inline constexpr uint32_t kAxVpbPoolOff     = 0x01600000u;
inline constexpr uint32_t kAxPbPoolOff      = 0x01604000u;
inline constexpr uint32_t kAxStudioOff      = 0x01606000u;
inline constexpr uint32_t kAxCmdListOff     = 0x01606400u;
inline constexpr uint32_t kAxAuxBaseOff     = 0x01608000u;

// Big-Endian AXVPB field offsets in guest MEM1
struct AxVpbLayout {
    static constexpr uint32_t kOffNext          = 0x00u;
    static constexpr uint32_t kOffPrev          = 0x04u;
    static constexpr uint32_t kOffNext1         = 0x08u;
    static constexpr uint32_t kOffPriority      = 0x0Cu;
    static constexpr uint32_t kOffCallback      = 0x10u;
    static constexpr uint32_t kOffUserContext   = 0x14u;
    static constexpr uint32_t kOffIndex         = 0x18u;
    static constexpr uint32_t kOffSync          = 0x1Cu;
    static constexpr uint32_t kOffDepop         = 0x20u;
    static constexpr uint32_t kOffUpdateMs      = 0x24u;
    static constexpr uint32_t kOffPbAddr        = 0x28u;
    static constexpr uint32_t kOffState         = 0x2Cu;
    static constexpr uint32_t kOffVoiceType     = 0x2Eu;
    static constexpr uint32_t kOffSrcType       = 0x30u;
    static constexpr uint32_t kOffItdFlag       = 0x34u;
    static constexpr uint32_t kOffItdTargetL    = 0x36u;
    static constexpr uint32_t kOffItdTargetR    = 0x38u;
    static constexpr uint32_t kOffLoopFlag      = 0x3Cu;
    static constexpr uint32_t kOffFormat        = 0x3Eu;
    static constexpr uint32_t kOffLoopAddr      = 0x40u;
    static constexpr uint32_t kOffEndAddr       = 0x44u;
    static constexpr uint32_t kOffCurrentAddr   = 0x48u;
    static constexpr uint32_t kOffSrcRatioHi    = 0x4Cu;
    static constexpr uint32_t kOffSrcRatioLo    = 0x4Eu;
    static constexpr uint32_t kOffAdpcm         = 0x50u; // 40 bytes
    static constexpr uint32_t kOffAdpcmLoop     = 0x78u; // 6 bytes
};

struct AxVoiceState {
    uint32_t vpb_va = 0u;
    uint32_t pb_va = 0u;
    uint32_t priority = 0u;
    uint32_t callback_va = 0u;
    uint32_t user_ctx = 0u;
    uint32_t sync_bits = 0u;
    uint32_t depop = 0u;
    uint32_t src_type = 0u;
    uint16_t state = 0u;
    uint16_t voice_type = 0u;
    uint16_t itd_on = 0u;
    uint16_t itd_target_l = 0u;
    uint16_t itd_target_r = 0u;
    uint16_t loop_flag = 0u;
    uint16_t format = 0u;
    uint32_t loop_addr = 0u;
    uint32_t end_addr = 0u;
    uint32_t current_addr = 0u;
    uint32_t src_ratio_fixed = 0x00010000u;
    bool allocated = false;
};

struct AxAudioState {
    bool ax_initialized = false;
    bool alloc_initialized = false;
    bool aux_initialized = false;
    bool cl_initialized = false;
    bool out_initialized = false;
    bool out_dsp_initialized = false;
    bool spb_initialized = false;
    bool vpb_initialized = false;

    uint32_t mode = 0u; // 0=STEREO, 1=SURROUND, 2=DPL2
    uint32_t cmd_list_index = 0u;
    uint32_t cmd_list_cycles = 0u;
    uint32_t aux_index = 0u;
    uint32_t aux_process_count = 0u;
    uint32_t out_frame_count = 0u;
    uint32_t dsp_resume_count = 0u;
    uint32_t spb_print_count = 0u;
    uint32_t spb_depop_count = 0u;
    uint32_t vpb_service_count = 0u;
    uint32_t vpb_sync_count = 0u;
    uint32_t callback_serviced_count = 0u;

    uint32_t callback_stack_head = 0u;
    std::array<uint32_t, kAxPriorityLevels> stack_heads{};
    std::array<uint32_t, kAxPriorityLevels> stack_tails{};
    std::array<AxVoiceState, kAxMaxVoices> voices{};

    // AI (Audio Interface) state
    bool ai_initialized = false;
    bool ai_src_initialized = false;
    bool ai_dma_started = false;
    uint32_t ai_dma_callback_va = 0u;
    uint32_t ai_dma_addr = 0u;
    uint32_t ai_dma_length = 0u;
    uint32_t ai_stream_play_state = 0u;
    uint32_t ai_dsp_sample_rate = 1u;    // 0=48000Hz, 1=32000Hz
    uint32_t ai_stream_sample_rate = 1u; // 0=32000Hz, 1=48000Hz
    uint8_t  ai_stream_vol_left = 0xFFu;
    uint8_t  ai_stream_vol_right = 0xFFu;
    uint32_t ai_ais_irq_count = 0u;
    uint32_t ai_aid_irq_count = 0u;
    uint32_t ai_stack_switch_count = 0u;
};

struct AxAudioLiftContext {
    vj::runtime::PPCContext* ppc = nullptr;
    vj::runtime::Memory* mem = nullptr;
    AxAudioState state{};
};

[[nodiscard]] std::span<const AxAudioVerifiedEntry> ax_audio_verified_entries() noexcept;
[[nodiscard]] size_t register_ax_audio_known_entries(DecompDispatchRegistry& reg);

// Per-unit hook registration
[[nodiscard]] size_t register_ax_hooks(DecompDispatchRegistry& reg, bool allow_override = false);
[[nodiscard]] size_t register_axalloc_hooks(DecompDispatchRegistry& reg, bool allow_override = false);
[[nodiscard]] size_t register_axaux_hooks(DecompDispatchRegistry& reg, bool allow_override = false);
[[nodiscard]] size_t register_axcl_hooks(DecompDispatchRegistry& reg, bool allow_override = false);
[[nodiscard]] size_t register_axout_hooks(DecompDispatchRegistry& reg, bool allow_override = false);
[[nodiscard]] size_t register_axspb_hooks(DecompDispatchRegistry& reg, bool allow_override = false);
[[nodiscard]] size_t register_axvpb_hooks(DecompDispatchRegistry& reg, bool allow_override = false);
[[nodiscard]] size_t register_ai_hooks(DecompDispatchRegistry& reg, bool allow_override = false);

// Full subsystem registration (all 8 units, 73 verified entry points)
[[nodiscard]] size_t register_ax_audio_hooks(DecompDispatchRegistry& reg, bool allow_override = false);

} // namespace vj::decompiled

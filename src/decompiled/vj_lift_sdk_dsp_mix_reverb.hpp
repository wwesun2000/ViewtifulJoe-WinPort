#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Lifted Dolphin SDK AR/ARQ/DSP/MIX/AXFX
// Covers verified GVFJ08 Rev 0 units:
//   ar.o / arq.o / dsp.o / dsp_task.o / mix.o /
//   chorus.o / delay.o / reverb_std.o / reverb_hi.o
// Every 0x80xxxxxx entry-point address matches re_data/vj_text_symbols.json
// and re_data/vj_sdk_matches.json verbatim. Zero fabricated addresses.
// ============================================================================

#include "vj_decomp_dispatch_registry.hpp"
#include "runtime/vj_ppc_runtime.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <span>
#include <string_view>
#include <unordered_map>

namespace vj::decompiled {

struct DspMixReverbVerifiedEntry {
    uint32_t ppc_va = 0u;
    std::string_view unit_name{};
    std::string_view symbol_name{};
};

namespace dsp_mix_reverb_anchors {

// ar.o (5)
inline constexpr uint32_t kArRegisterDmaCallbackVa     = 0x801D1448u;
inline constexpr uint32_t kArStartDmaVa                = 0x801D148Cu;
inline constexpr uint32_t kArInitVa                    = 0x801D157Cu;
inline constexpr uint32_t kArHandlerVa                 = 0x801D1648u;
inline constexpr uint32_t kArChecksizeVa               = 0x801D16C0u;

// arq.o (4)
inline constexpr uint32_t kArqIsrVa                    = 0x801D2FB8u;
inline constexpr uint32_t kArqInitVa                   = 0x801D3084u;
inline constexpr uint32_t kArqPostRequestVa            = 0x801D30F4u;
inline constexpr uint32_t kArqFlushQueueVa             = 0x801D3250u;

// dsp.o (8)
inline constexpr uint32_t kDspCheckMailToDspVa         = 0x801DF798u;
inline constexpr uint32_t kDspCheckMailFromDspVa       = 0x801DF7A8u;
inline constexpr uint32_t kDspReadMailFromDspVa        = 0x801DF7B8u;
inline constexpr uint32_t kDspSendMailToDspVa          = 0x801DF7D0u;
inline constexpr uint32_t kDspInitVa                   = 0x801DF7E4u;
inline constexpr uint32_t kDspCheckInitVa              = 0x801DF8A8u;
inline constexpr uint32_t kDspAddTaskVa                = 0x801DF8B0u;
inline constexpr uint32_t kDspAssertTaskVa             = 0x801DF920u;

// dsp_task.o (4)
inline constexpr uint32_t kDspHandlerVa                = 0x801DFA38u;
inline constexpr uint32_t kDspExecTaskVa               = 0x801DFE5Cu;
inline constexpr uint32_t kDspBootTaskVa               = 0x801DFFFCu;
inline constexpr uint32_t kDspInsertTaskVa             = 0x801E0188u;

// mix.o (12)
inline constexpr uint32_t kMixSetPanInternalVa         = 0x801D9C00u;
inline constexpr uint32_t kMixInitVa                   = 0x801D9CBCu;
inline constexpr uint32_t kMixGetSoundModeVa           = 0x801D9D8Cu;
inline constexpr uint32_t kMixInitChannelVa            = 0x801D9D94u;
inline constexpr uint32_t kMixReleaseChannelVa         = 0x801DAC10u;
inline constexpr uint32_t kMixSetInputVa               = 0x801DAC30u;
inline constexpr uint32_t kMixSetAuxAVa                = 0x801DAC58u;
inline constexpr uint32_t kMixSetAuxBVa                = 0x801DAC80u;
inline constexpr uint32_t kMixSetPanVa                 = 0x801DACB4u;
inline constexpr uint32_t kMixSetSPanVa                = 0x801DAD20u;
inline constexpr uint32_t kMixSetFaderVa               = 0x801DAD8Cu;
inline constexpr uint32_t kMixUpdateSettingsVa         = 0x801DADB4u;

// chorus.o (4)
inline constexpr uint32_t kAxfxChorusInitVa            = 0x801D815Cu;
inline constexpr uint32_t kAxfxChorusShutdownVa        = 0x801D835Cu;
inline constexpr uint32_t kAxfxChorusSettingsVa        = 0x801D83ACu;
inline constexpr uint32_t kAxfxChorusCallbackVa        = 0x801D8470u;

// delay.o (4)
inline constexpr uint32_t kAxfxDelayCallbackVa         = 0x801D87C0u;
inline constexpr uint32_t kAxfxDelaySettingsVa         = 0x801D8990u;
inline constexpr uint32_t kAxfxDelayInitVa             = 0x801D8B94u;
inline constexpr uint32_t kAxfxDelayShutdownVa         = 0x801D8BDCu;

// reverb_std.o (6)
inline constexpr uint32_t kReverbStdCreateVa           = 0x801D71DCu;
inline constexpr uint32_t kReverbStdModifyVa           = 0x801D75E8u;
inline constexpr uint32_t kReverbStdFreeVa             = 0x801D7B84u;
inline constexpr uint32_t kAxfxReverbStdInitVa         = 0x801D7C80u;
inline constexpr uint32_t kAxfxReverbStdSettingsVa     = 0x801D7D38u;
inline constexpr uint32_t kAxfxReverbStdCallbackVa     = 0x801D7DA8u;

// reverb_hi.o (6)
inline constexpr uint32_t kReverbHiCreateVa            = 0x801D6118u;
inline constexpr uint32_t kReverbHiModifyVa            = 0x801D6604u;
inline constexpr uint32_t kReverbHiFreeVa              = 0x801D6EACu;
inline constexpr uint32_t kAxfxReverbHiInitVa          = 0x801D6FA8u;
inline constexpr uint32_t kAxfxReverbHiSettingsVa      = 0x801D7064u;
inline constexpr uint32_t kAxfxReverbHiCallbackVa      = 0x801D70D8u;

} // namespace dsp_mix_reverb_anchors

struct ArqRequestRecord {
    uint32_t task_va = 0u;
    uint32_t owner = 0u;
    uint32_t type = 0u;     // 0 = MRAM->ARAM, 1 = ARAM->MRAM
    uint32_t priority = 0u; // 0 = LOW, 1 = HIGH
    uint32_t src = 0u;
    uint32_t dst = 0u;
    uint32_t length = 0u;
    uint32_t callback_va = 0u;
};

struct MixChannelState {
    uint32_t vpb_va = 0u;
    int16_t  input_db = 0;
    int16_t  aux_a_db = -904;
    int16_t  aux_b_db = -904;
    int16_t  fader_db = 0;
    uint8_t  pan = 64u;
    uint8_t  span = 127u;
    uint16_t gain_l = 0x8000u;
    uint16_t gain_r = 0x8000u;
    bool     active = false;
    bool     dirty = false;
};

struct AxfxInstanceState {
    uint32_t obj_va = 0u;
    bool     initialized = false;
    uint32_t callback_count = 0u;
    uint32_t settings_updates = 0u;
    uint32_t param0 = 0u;
    uint32_t param1 = 0u;
    uint32_t param2 = 0u;
};

struct DspMixReverbState {
    // AR / ARQ
    bool     ar_initialized = false;
    uint32_t ar_dma_callback_va = 0u;
    uint32_t ar_stack_base = 0x00004000u;
    uint32_t ar_size_bytes = vj::runtime::kGcAramSize;
    uint64_t ar_dma_bytes_transferred = 0ull;
    uint32_t ar_irq_count = 0u;

    bool     arq_initialized = false;
    uint32_t arq_completed_count = 0u;
    std::deque<ArqRequestRecord> arq_queue{};

    // DSP / DSP Task
    bool     dsp_initialized = false;
    uint32_t dsp_active_task_va = 0u;
    uint32_t dsp_irq_count = 0u;
    uint32_t dsp_exec_count = 0u;
    uint32_t dsp_boot_count = 0u;
    std::deque<uint32_t> dsp_mail_to{};
    std::deque<uint32_t> dsp_mail_from{};
    std::deque<uint32_t> dsp_task_queue{};

    // MIX
    bool     mix_initialized = false;
    uint32_t mix_sound_mode = 0u; // 0=STEREO, 1=MONO
    uint32_t mix_update_count = 0u;
    std::unordered_map<uint32_t, MixChannelState> mix_channels{};

    // AXFX (Chorus, Delay, ReverbSTD, ReverbHI)
    std::unordered_map<uint32_t, AxfxInstanceState> chorus_instances{};
    std::unordered_map<uint32_t, AxfxInstanceState> delay_instances{};
    std::unordered_map<uint32_t, AxfxInstanceState> reverb_std_instances{};
    std::unordered_map<uint32_t, AxfxInstanceState> reverb_hi_instances{};
};

struct DspMixReverbLiftContext {
    vj::runtime::PPCContext* ppc = nullptr;
    vj::runtime::Memory* mem = nullptr;
    DspMixReverbState state{};
};

[[nodiscard]] std::span<const DspMixReverbVerifiedEntry> dsp_mix_reverb_verified_entries() noexcept;
[[nodiscard]] size_t register_dsp_mix_reverb_known_entries(DecompDispatchRegistry& reg);

// Per-unit hook registration
[[nodiscard]] size_t register_ar_hooks(DecompDispatchRegistry& reg, bool allow_override = false);
[[nodiscard]] size_t register_arq_hooks(DecompDispatchRegistry& reg, bool allow_override = false);
[[nodiscard]] size_t register_dsp_hooks(DecompDispatchRegistry& reg, bool allow_override = false);
[[nodiscard]] size_t register_dsp_task_hooks(DecompDispatchRegistry& reg, bool allow_override = false);
[[nodiscard]] size_t register_mix_hooks(DecompDispatchRegistry& reg, bool allow_override = false);
[[nodiscard]] size_t register_chorus_hooks(DecompDispatchRegistry& reg, bool allow_override = false);
[[nodiscard]] size_t register_delay_hooks(DecompDispatchRegistry& reg, bool allow_override = false);
[[nodiscard]] size_t register_reverb_std_hooks(DecompDispatchRegistry& reg, bool allow_override = false);
[[nodiscard]] size_t register_reverb_hi_hooks(DecompDispatchRegistry& reg, bool allow_override = false);

// Full subsystem registration (all 9 units, 53 verified entry points)
[[nodiscard]] size_t register_dsp_mix_reverb_hooks(DecompDispatchRegistry& reg, bool allow_override = false);

} // namespace vj::decompiled

#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Lifted Dolphin SDK SEQ/SYN/AXART Subsystem
// Covers verified GVFJ08 Rev 0 units:
//   seq.o / syn.o / synctrl.o / synenv.o / synmix.o / axart.o / axart3d.o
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

struct SynSeqAxartVerifiedEntry {
    uint32_t ppc_va = 0u;
    std::string_view unit_name{};
    std::string_view symbol_name{};
};

namespace syn_seq_axart_anchors {

// seq.o (4)
inline constexpr uint32_t kSeqHandleSynthEventVa      = 0x801DF138u;
inline constexpr uint32_t kSeqRunEventVa              = 0x801DF22Cu;
inline constexpr uint32_t kSeqRunAudioFrameVa         = 0x801DF4E8u;
inline constexpr uint32_t kSeqSetStateVa              = 0x801DF658u;

// syn.o (5)
inline constexpr uint32_t kSynRemoveSynthFromListVa   = 0x801DC838u;
inline constexpr uint32_t kSynRunAudioFrameVa         = 0x801DC9D0u;
inline constexpr uint32_t kSynInitSynthVa             = 0x801DCA28u;
inline constexpr uint32_t kSynQuitSynthVa             = 0x801DCCF4u;
inline constexpr uint32_t kSynMidiInputVa             = 0x801DCD80u;

// synctrl.o (7)
inline constexpr uint32_t kSynSetDataVa               = 0x801DCDECu;
inline constexpr uint32_t kSynSetControllerVa         = 0x801DCE4Cu;
inline constexpr uint32_t kSynResetController0Va      = 0x801DD0F4u;
inline constexpr uint32_t kSynResetControllerVa       = 0x801DD2D4u;
inline constexpr uint32_t kSynResetAllControllersVa   = 0x801DD49Cu;
inline constexpr uint32_t kSynNoteOnVa                = 0x801DD694u;
inline constexpr uint32_t kSynRunInputBufferEventsVa  = 0x801DDAD8u;

// synenv.o (4)
inline constexpr uint32_t kSynSetupVolumeEnvelopeVa   = 0x801DDB40u;
inline constexpr uint32_t kSynSetupPitchEnvelopeVa    = 0x801DDE24u;
inline constexpr uint32_t kSynRunVolumeEnvelopeVa     = 0x801DE118u;
inline constexpr uint32_t kSynRunPitchEnvelopeVa      = 0x801DE23Cu;

// synmix.o (5)
inline constexpr uint32_t kSynSetupVolumeVa           = 0x801DE52Cu;
inline constexpr uint32_t kSynSetupPanVa              = 0x801DE558u;
inline constexpr uint32_t kSynGetVoiceInputVa         = 0x801DE58Cu;
inline constexpr uint32_t kSynGetVoiceFaderVa         = 0x801DE5A8u;
inline constexpr uint32_t kSynUpdateMixVa             = 0x801DE5D4u;

// axart.o (2)
inline constexpr uint32_t kAxartInitVa                = 0x801DBE30u;
inline constexpr uint32_t kAxartServiceSoundsVa       = 0x801DBE64u;

// axart3d.o (3)
inline constexpr uint32_t kAxartSet3dDopplerScaleVa   = 0x801DC6A4u;
inline constexpr uint32_t kAxartSet3dDistanceScaleVa  = 0x801DC6ACu;
inline constexpr uint32_t kAxart3dSoundVa             = 0x801DC6B4u;

} // namespace syn_seq_axart_anchors

struct SynMidiPacket {
    uint8_t status = 0u;
    uint8_t data1 = 0u;
    uint8_t data2 = 0u;
};

struct SynChannelState {
    std::array<uint8_t, 128u> cc{};
    uint8_t program = 0u;
    uint8_t last_note = 0u;
    uint8_t last_velocity = 0u;
    int16_t pitch_bend = 0;
    uint32_t note_on_count = 0u;
};

struct SynVoiceEnvelope {
    int32_t volume_level = 0;
    int32_t volume_delta = 1024;
    int32_t volume_stage = 0; // 0=ATTACK, 1=DECAY, 2=SUSTAIN, 3=RELEASE
    int32_t pitch_cents = 0;
    int32_t pitch_delta = 16;
    int32_t pitch_stage = 0;
    int32_t voice_input_db = 0;
    int32_t voice_fader_db = 0;
    uint8_t pan = 64u;
    uint32_t mix_updates = 0u;
};

struct SynInstanceState {
    uint32_t synth_va = 0u;
    uint32_t wt_va = 0u;
    uint32_t sample_base = 0u;
    uint32_t priority = 16u;
    bool active = false;
    std::array<SynChannelState, 16u> channels{};
    std::deque<SynMidiPacket> midi_queue{};
};

struct SeqTrackState {
    uint32_t seq_va = 0u;
    uint32_t state = 0u; // 0=STOP, 1=PLAY, 2=PLAY_LOOP, 3=PAUSE
    uint32_t events_run = 0u;
    uint32_t synth_events_handled = 0u;
    uint32_t frames_run = 0u;
};

struct SynSeqAxartState {
    std::unordered_map<uint32_t, SeqTrackState> sequences{};
    std::unordered_map<uint32_t, SynInstanceState> synths{};
    std::unordered_map<uint32_t, SynVoiceEnvelope> voices{};
    uint32_t syn_frames_run = 0u;

    // AXART / AXART3D
    bool     axart_initialized = false;
    uint32_t axart_service_count = 0u;
    float    doppler_scale = 1.0f;
    float    distance_scale = 1.0f;
    uint32_t axart3d_eval_count = 0u;
};

struct SynSeqAxartLiftContext {
    vj::runtime::PPCContext* ppc = nullptr;
    vj::runtime::Memory* mem = nullptr;
    SynSeqAxartState state{};
};

[[nodiscard]] std::span<const SynSeqAxartVerifiedEntry> syn_seq_axart_verified_entries() noexcept;
[[nodiscard]] size_t register_syn_seq_axart_known_entries(DecompDispatchRegistry& reg);

// Per-unit hook registration
[[nodiscard]] size_t register_seq_hooks(DecompDispatchRegistry& reg, bool allow_override = false);
[[nodiscard]] size_t register_syn_hooks(DecompDispatchRegistry& reg, bool allow_override = false);
[[nodiscard]] size_t register_synctrl_hooks(DecompDispatchRegistry& reg, bool allow_override = false);
[[nodiscard]] size_t register_synenv_hooks(DecompDispatchRegistry& reg, bool allow_override = false);
[[nodiscard]] size_t register_synmix_hooks(DecompDispatchRegistry& reg, bool allow_override = false);
[[nodiscard]] size_t register_axart_hooks(DecompDispatchRegistry& reg, bool allow_override = false);
[[nodiscard]] size_t register_axart3d_hooks(DecompDispatchRegistry& reg, bool allow_override = false);

// Full subsystem registration (all 7 units, 30 verified entry points)
[[nodiscard]] size_t register_syn_seq_axart_hooks(DecompDispatchRegistry& reg, bool allow_override = false);

} // namespace vj::decompiled

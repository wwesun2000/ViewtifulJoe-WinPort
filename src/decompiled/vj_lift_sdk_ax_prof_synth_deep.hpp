#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Lifted Dolphin Audio SDK Units:
// AXProf.o, axartcents.o, axartlfo.o, dsp_debug.o, reverb_hi_4ch.o,
// synlfo.o, synpitch.o, synsample.o, synvoice.o & synwt.o
// Standalone C++20 (/std:c++20 /W4 /utf-8), zero <windows.h> dependency.
// Every 0x80xxxxxx address is verified verbatim from re_data/vj_sdk_matches.json
// and re_data/vj_text_symbols.json (GVFJ08 rev 0).
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "decompiled/vj_decomp_dispatch_registry.hpp"
#include "runtime/vj_synctrl_midi_synth.hpp"

namespace vj::decompiled {

inline constexpr uint32_t kAxSynthTextStart = 0x80003100u;
inline constexpr uint32_t kAxSynthTextEnd   = 0x801F6760u;

// Verified SDK entry-point addresses from re_data/vj_sdk_matches.json
inline constexpr uint32_t kAddrAxGetCurrentProfile      = 0x801D60D0u; // AXProf.o: __AXGetCurrentProfile
inline constexpr uint32_t kAddrReverbHiCreateDpl2       = 0x801D8CC8u; // reverb_hi_4ch.o: ReverbHICreateDpl2
inline constexpr uint32_t kAddrReverbHiModifyDpl2       = 0x801D919Cu; // reverb_hi_4ch.o: ReverbHIModifyDpl2
inline constexpr uint32_t kAddrAxFxReverbHiInitDpl2     = 0x801D9890u; // reverb_hi_4ch.o: AXFXReverbHiInitDpl2
inline constexpr uint32_t kAddrAxFxReverbHiShutdownDpl2 = 0x801D98FCu; // reverb_hi_4ch.o: AXFXReverbHiShutdownDpl2
inline constexpr uint32_t kAddrAxFxReverbHiSettingsDpl2 = 0x801D9B10u; // reverb_hi_4ch.o: AXFXReverbHiSettingsDpl2
inline constexpr uint32_t kAddrAxFxReverbHiCallbackDpl2 = 0x801D9B80u; // reverb_hi_4ch.o: AXFXReverbHiCallbackDpl2
inline constexpr uint32_t kAddrAxArtCents               = 0x801DC43Cu; // axartcents.o: AXARTCents
inline constexpr uint32_t kAddrAxArtLfo                 = 0x801DC5F0u; // axartlfo.o: AXARTLfo
inline constexpr uint32_t kAddrSynSetupLfo              = 0x801DE3A8u; // synlfo.o: __SYNSetupLfo
inline constexpr uint32_t kAddrSynRunLfo                = 0x801DE404u; // synlfo.o: __SYNRunLfo
inline constexpr uint32_t kAddrSynGetRelativePitch      = 0x801DE6B0u; // synpitch.o: __SYNGetRelativePitch
inline constexpr uint32_t kAddrSynSetupPitch            = 0x801DE7E0u; // synpitch.o: __SYNSetupPitch
inline constexpr uint32_t kAddrSynSetupSrc              = 0x801DE850u; // synpitch.o: __SYNSetupSrc
inline constexpr uint32_t kAddrSynUpdateSrc             = 0x801DE8FCu; // synpitch.o: __SYNUpdateSrc
inline constexpr uint32_t kAddrSynSetupAdpcm            = 0x801DE964u; // synsample.o: __SYNSetupAdpcm
inline constexpr uint32_t kAddrSynSetupPcm16            = 0x801DEBD8u; // synsample.o: __SYNSetupPcm16
inline constexpr uint32_t kAddrSynSetupPcm8             = 0x801DECFCu; // synsample.o: __SYNSetupPcm8
inline constexpr uint32_t kAddrSynSetupSample           = 0x801DEE20u; // synsample.o: __SYNSetupSample
inline constexpr uint32_t kAddrSynClearVoiceRefs        = 0x801DEE7Cu; // synvoice.o: __SYNClearVoiceReferences
inline constexpr uint32_t kAddrSynSetVoiceToRelease     = 0x801DEF2Cu; // synvoice.o: __SYNSetVoiceToRelease
inline constexpr uint32_t kAddrSynServiceVoice          = 0x801DEF5Cu; // synvoice.o: __SYNServiceVoice
inline constexpr uint32_t kAddrSynGetWavetableData      = 0x801DF0A8u; // synwt.o: __SYNGetWavetableData
inline constexpr uint32_t kAddrDspDebugPrintf           = 0x801DF9E8u; // dsp_debug.o: __DSP_debug_printf

inline constexpr size_t kAxSynthSymbolCount = 24u;
inline constexpr size_t kAxSynthMaxVoices   = 32u;

enum class SynSampleFormat : uint8_t {
    Adpcm = 0u,
    Pcm16 = 1u,
    Pcm8  = 2u
};

enum class SynVoicePhase : uint8_t {
    Idle    = 0u,
    Active  = 1u,
    Release = 2u
};

struct AxProfileSnapshot {
    uint64_t ax_frame_start_ticks = 0ull;
    uint64_t ax_frame_end_ticks   = 0ull;
    uint64_t dsp_start_ticks      = 0ull;
    uint64_t dsp_end_ticks        = 0ull;
    uint32_t active_voice_count   = 0u;
    uint32_t profile_index        = 0u;
};

struct AxArtLfoState {
    float    frequency_hz   = 5.0f;
    float    depth_cents    = 0.0f;
    float    phase_rad      = 0.0f;
    float    current_value  = 0.0f;
    uint32_t delay_frames   = 0u;
    uint32_t elapsed_frames = 0u;
};

struct AxReverbHi4ChParams {
    float coloration = 0.5f;   // [0.0f, 1.0f]
    float mix        = 0.25f;  // [0.0f, 1.0f]
    float time_sec   = 1.5f;   // [0.01f, 10.0f]
    float damping    = 0.4f;   // [0.0f, 1.0f]
    float pre_delay  = 0.02f;  // [0.0f, 0.1f]
    float crosstalk  = 0.15f;  // [0.0f, 1.0f]
};

struct AxReverbHi4ChState {
    bool                 initialized      = false;
    AxReverbHi4ChParams  params{};
    std::array<float, 4> channel_energy{}; // FL, FR, SL, SR
    std::array<float, 4> delay_feedback{}; // per-channel comb feedback gain
    uint64_t             callbacks_run    = 0ull;
};

struct SynWavetableRegion {
    uint16_t        region_id       = 0u;
    uint8_t         root_key        = 60u;
    int16_t         fine_tune_cents = 0;
    SynSampleFormat format          = SynSampleFormat::Adpcm;
    uint32_t        sample_rate_hz  = 32000u;
    uint32_t        aram_addr       = 0u;
    uint32_t        loop_start      = 0u;
    uint32_t        loop_end        = 0u;
    bool            loop_enabled    = false;
};

struct SynDeepVoiceState {
    bool            allocated          = false;
    SynVoicePhase   phase              = SynVoicePhase::Idle;
    uint8_t         midi_channel       = 0u;
    uint8_t         midi_note          = 60u;
    uint8_t         velocity           = 100u;
    uint16_t        region_id          = 0u;
    SynSampleFormat sample_format      = SynSampleFormat::Adpcm;
    uint32_t        sample_rate_hz     = 32000u;
    uint32_t        aram_addr          = 0u;
    uint32_t        loop_start         = 0u;
    uint32_t        loop_end           = 0u;
    bool            loop_enabled       = false;
    int32_t         base_pitch_cents   = 0;
    int32_t         art_cents_offset   = 0;
    float           lfo_pitch_cents    = 0.0f;
    float           pitch_ratio        = 1.0f;
    uint32_t        src_ratio_16_16    = 0x00010000u; // AX hardware 16.16 fixed-point
    float           envelope_level     = 0.0f;
    float           release_rate       = 0.1f;
    AxArtLfoState   lfo{};
};

struct AxSynthSymbolDescriptor {
    uint32_t         ppc_va = 0u;
    std::string_view unit_name{};
    std::string_view symbol_name{};
    LiftedDispatchFn handler = nullptr;
};

class VjLiftSdkAxProfSynthDeep {
public:
    VjLiftSdkAxProfSynthDeep();

    void reset() noexcept;

    // ---- AXProf.o ----
    void record_profile_frame(uint64_t ax_start, uint64_t ax_end, uint64_t dsp_start, uint64_t dsp_end) noexcept;
    [[nodiscard]] const AxProfileSnapshot& ax_get_current_profile() const noexcept;

    // ---- axartcents.o & axartlfo.o ----
    [[nodiscard]] static float ax_art_cents_to_ratio(int32_t cents) noexcept;
    [[nodiscard]] static uint32_t ax_ratio_to_src_16_16(float ratio) noexcept;
    void ax_art_apply_cents(size_t voice_idx, int32_t cents) noexcept;
    float ax_art_lfo_step(size_t voice_idx, float delta_sec) noexcept;

    // ---- dsp_debug.o ----
    void dsp_debug_log(std::string_view tag, uint32_t code);
    [[nodiscard]] uint64_t dsp_debug_count() const noexcept { return dsp_debug_count_; }
    [[nodiscard]] const std::string& last_dsp_debug_line() const noexcept { return last_dsp_debug_line_; }

    // ---- reverb_hi_4ch.o ----
    bool reverb_hi_create_dpl2(const AxReverbHi4ChParams& params) noexcept;
    bool reverb_hi_modify_dpl2(const AxReverbHi4ChParams& params) noexcept;
    bool axfx_reverb_hi_init_dpl2(const AxReverbHi4ChParams& params) noexcept;
    void axfx_reverb_hi_shutdown_dpl2() noexcept;
    bool axfx_reverb_hi_settings_dpl2(const AxReverbHi4ChParams& params) noexcept;
    void axfx_reverb_hi_callback_dpl2(std::array<float, 4>& io_quad_frame) noexcept;

    // ---- synwt.o ----
    bool register_wavetable_region(const SynWavetableRegion& region);
    [[nodiscard]] const SynWavetableRegion* syn_get_wavetable_data(uint16_t region_id) const noexcept;

    // ---- synlfo.o ----
    void syn_setup_lfo(size_t voice_idx, float freq_hz, float depth_cents, uint32_t delay_frames) noexcept;
    float syn_run_lfo(size_t voice_idx, float delta_sec) noexcept;

    // ---- synpitch.o ----
    [[nodiscard]] float syn_get_relative_pitch(size_t voice_idx) const noexcept;
    void syn_setup_pitch(size_t voice_idx, uint8_t midi_note, uint8_t root_key, int16_t fine_tune_cents) noexcept;
    void syn_setup_src(size_t voice_idx, uint32_t sample_rate_hz, uint32_t ax_output_hz = 32000u) noexcept;
    void syn_update_src(size_t voice_idx, uint32_t ax_output_hz = 32000u) noexcept;

    // ---- synsample.o ----
    bool syn_setup_adpcm(size_t voice_idx, uint32_t aram_addr, uint32_t loop_start, uint32_t loop_end, bool loop_en) noexcept;
    bool syn_setup_pcm16(size_t voice_idx, uint32_t aram_addr, uint32_t loop_start, uint32_t loop_end, bool loop_en) noexcept;
    bool syn_setup_pcm8(size_t voice_idx, uint32_t aram_addr, uint32_t loop_start, uint32_t loop_end, bool loop_en) noexcept;
    bool syn_setup_sample(size_t voice_idx, uint16_t region_id) noexcept;

    // ---- synvoice.o ----
    bool start_voice(size_t voice_idx, uint8_t channel, uint8_t midi_note, uint8_t velocity, uint16_t region_id) noexcept;
    void syn_clear_voice_references(size_t voice_idx) noexcept;
    void syn_set_voice_to_release(size_t voice_idx, float release_rate = 0.25f) noexcept;
    bool syn_service_voice(size_t voice_idx, float delta_sec) noexcept;

    // ---- Verified Dispatch & Registry Integration ----
    [[nodiscard]] static const std::array<AxSynthSymbolDescriptor, kAxSynthSymbolCount>& symbol_table() noexcept;
    [[nodiscard]] static bool is_verified_symbol(uint32_t ppc_va) noexcept;

    [[nodiscard]] DispatchRegisterStatus dispatch(
        uint32_t ppc_va,
        uint32_t arg0,
        uint32_t arg1,
        int32_t& out_return_code
    ) noexcept;

    template <typename RegistryT>
    size_t register_into(RegistryT& registry, bool register_entry_points = true) const {
        size_t registered = 0u;
        for (const auto& sym : symbol_table()) {
            if (register_entry_points) {
                (void)registry.register_known_entry_point(sym.ppc_va, sym.symbol_name);
            }
            const auto st = registry.register_handler(sym.ppc_va, sym.symbol_name, sym.handler, true);
            if (st == DispatchRegisterStatus::Ok) {
                ++registered;
            }
        }
        return registered;
    }

    // ---- Accessors ----
    [[nodiscard]] const SynDeepVoiceState& voice(size_t idx) const noexcept;
    [[nodiscard]] size_t active_voice_count() const noexcept;
    [[nodiscard]] const AxReverbHi4ChState& reverb_state() const noexcept { return reverb_; }
    [[nodiscard]] uint64_t dispatch_call_count() const noexcept { return dispatch_calls_; }
    [[nodiscard]] uint64_t dispatch_reject_count() const noexcept { return dispatch_rejects_; }

private:
    static AxReverbHi4ChParams clamp_reverb_params(const AxReverbHi4ChParams& in_p) noexcept;
    void recompute_reverb_feedback() noexcept;

    // Static thunks for all 24 verified symbols
    static int32_t thunk_ax_get_current_profile(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_reverb_create(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_reverb_modify(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_reverb_init(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_reverb_shutdown(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_reverb_settings(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_reverb_callback(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_ax_art_cents(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_ax_art_lfo(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_syn_setup_lfo(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_syn_run_lfo(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_syn_get_rel_pitch(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_syn_setup_pitch(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_syn_setup_src(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_syn_update_src(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_syn_setup_adpcm(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_syn_setup_pcm16(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_syn_setup_pcm8(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_syn_setup_sample(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_syn_clear_voice_refs(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_syn_set_voice_release(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_syn_service_voice(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_syn_get_wt_data(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_dsp_debug_printf(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;

    AxProfileSnapshot                                  profile_{};
    AxReverbHi4ChState                                 reverb_{};
    std::array<SynDeepVoiceState, kAxSynthMaxVoices>   voices_{};
    std::vector<SynWavetableRegion>                    regions_{};
    uint64_t                                           dsp_debug_count_ = 0ull;
    std::string                                        last_dsp_debug_line_{};
    uint64_t                                           dispatch_calls_  = 0ull;
    uint64_t                                           dispatch_rejects_ = 0ull;
};

} // namespace vj::decompiled

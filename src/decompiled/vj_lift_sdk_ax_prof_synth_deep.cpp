#include "decompiled/vj_lift_sdk_ax_prof_synth_deep.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace vj::decompiled {

namespace {
constexpr float kTwoPi = 6.2831853071795864769f;
} // namespace

VjLiftSdkAxProfSynthDeep::VjLiftSdkAxProfSynthDeep() {
    reset();
}

void VjLiftSdkAxProfSynthDeep::reset() noexcept {
    profile_ = AxProfileSnapshot{};
    reverb_  = AxReverbHi4ChState{};
    for (auto& v : voices_) {
        v = SynDeepVoiceState{};
    }
    regions_.clear();
    dsp_debug_count_ = 0ull;
    last_dsp_debug_line_.clear();
    dispatch_calls_   = 0ull;
    dispatch_rejects_ = 0ull;
}

void VjLiftSdkAxProfSynthDeep::record_profile_frame(
    uint64_t ax_start,
    uint64_t ax_end,
    uint64_t dsp_start,
    uint64_t dsp_end
) noexcept {
    profile_.ax_frame_start_ticks = ax_start;
    profile_.ax_frame_end_ticks   = ax_end;
    profile_.dsp_start_ticks      = dsp_start;
    profile_.dsp_end_ticks        = dsp_end;
    profile_.active_voice_count   = static_cast<uint32_t>(active_voice_count());
    ++profile_.profile_index;
}

const AxProfileSnapshot& VjLiftSdkAxProfSynthDeep::ax_get_current_profile() const noexcept {
    return profile_;
}

float VjLiftSdkAxProfSynthDeep::ax_art_cents_to_ratio(int32_t cents) noexcept {
    const int32_t clamped = std::clamp<int32_t>(cents, -4800, 4800);
    return std::pow(2.0f, static_cast<float>(clamped) / 1200.0f);
}

uint32_t VjLiftSdkAxProfSynthDeep::ax_ratio_to_src_16_16(float ratio) noexcept {
    const float clamped = std::clamp(ratio, 0.015625f, 16.0f);
    return static_cast<uint32_t>(std::llround(static_cast<double>(clamped) * 65536.0));
}

void VjLiftSdkAxProfSynthDeep::ax_art_apply_cents(size_t voice_idx, int32_t cents) noexcept {
    if (voice_idx >= kAxSynthMaxVoices) return;
    voices_[voice_idx].art_cents_offset = std::clamp<int32_t>(cents, -4800, 4800);
    syn_update_src(voice_idx);
}

float VjLiftSdkAxProfSynthDeep::ax_art_lfo_step(size_t voice_idx, float delta_sec) noexcept {
    return syn_run_lfo(voice_idx, delta_sec);
}

void VjLiftSdkAxProfSynthDeep::dsp_debug_log(std::string_view tag, uint32_t code) {
    char buf[128];
    const int n = std::snprintf(
        buf,
        sizeof(buf),
        "DSP_DBG[%.*s]=0x%08X",
        static_cast<int>((std::min)(tag.size(), static_cast<size_t>(64u))),
        tag.data(),
        code
    );
    if (n > 0) {
        last_dsp_debug_line_.assign(buf, static_cast<size_t>((std::min)(n, static_cast<int>(sizeof(buf) - 1u))));
    }
    ++dsp_debug_count_;
}

AxReverbHi4ChParams VjLiftSdkAxProfSynthDeep::clamp_reverb_params(const AxReverbHi4ChParams& in_p) noexcept {
    AxReverbHi4ChParams out{};
    out.coloration = std::clamp(in_p.coloration, 0.0f, 1.0f);
    out.mix        = std::clamp(in_p.mix, 0.0f, 1.0f);
    out.time_sec   = std::clamp(in_p.time_sec, 0.01f, 10.0f);
    out.damping    = std::clamp(in_p.damping, 0.0f, 1.0f);
    out.pre_delay  = std::clamp(in_p.pre_delay, 0.0f, 0.1f);
    out.crosstalk  = std::clamp(in_p.crosstalk, 0.0f, 1.0f);
    return out;
}

void VjLiftSdkAxProfSynthDeep::recompute_reverb_feedback() noexcept {
    const float base_fb = std::clamp(1.0f - (0.35f / (reverb_.params.time_sec + 0.35f)), 0.05f, 0.96f);
    const float damp_mul = 1.0f - 0.35f * reverb_.params.damping;
    reverb_.delay_feedback[0] = std::clamp(base_fb * damp_mul, 0.05f, 0.95f);
    reverb_.delay_feedback[1] = std::clamp(base_fb * damp_mul * 0.98f, 0.05f, 0.95f);
    reverb_.delay_feedback[2] = std::clamp(base_fb * damp_mul * (0.94f + 0.04f * reverb_.params.coloration), 0.05f, 0.95f);
    reverb_.delay_feedback[3] = std::clamp(base_fb * damp_mul * (0.92f + 0.04f * reverb_.params.coloration), 0.05f, 0.95f);
}

bool VjLiftSdkAxProfSynthDeep::reverb_hi_create_dpl2(const AxReverbHi4ChParams& params) noexcept {
    reverb_.params         = clamp_reverb_params(params);
    reverb_.initialized    = true;
    reverb_.channel_energy = {0.0f, 0.0f, 0.0f, 0.0f};
    reverb_.callbacks_run  = 0ull;
    recompute_reverb_feedback();
    return true;
}

bool VjLiftSdkAxProfSynthDeep::reverb_hi_modify_dpl2(const AxReverbHi4ChParams& params) noexcept {
    if (!reverb_.initialized) {
        return false;
    }
    reverb_.params = clamp_reverb_params(params);
    recompute_reverb_feedback();
    return true;
}

bool VjLiftSdkAxProfSynthDeep::axfx_reverb_hi_init_dpl2(const AxReverbHi4ChParams& params) noexcept {
    return reverb_hi_create_dpl2(params);
}

void VjLiftSdkAxProfSynthDeep::axfx_reverb_hi_shutdown_dpl2() noexcept {
    reverb_.initialized    = false;
    reverb_.channel_energy = {0.0f, 0.0f, 0.0f, 0.0f};
}

bool VjLiftSdkAxProfSynthDeep::axfx_reverb_hi_settings_dpl2(const AxReverbHi4ChParams& params) noexcept {
    return reverb_hi_modify_dpl2(params);
}

void VjLiftSdkAxProfSynthDeep::axfx_reverb_hi_callback_dpl2(std::array<float, 4>& io_quad_frame) noexcept {
    if (!reverb_.initialized) {
        return;
    }
    const float mix = reverb_.params.mix;
    const float xt  = reverb_.params.crosstalk;
    const float dry = 1.0f - mix;

    std::array<float, 4> next_energy{};
    for (size_t ch = 0u; ch < 4u; ++ch) {
        const size_t partner = ch ^ 1u; // FL<->FR, SL<->SR crosstalk
        const float wet_in = io_quad_frame[ch] * (1.0f - xt) + io_quad_frame[partner] * xt;
        next_energy[ch] = reverb_.channel_energy[ch] * reverb_.delay_feedback[ch] + wet_in * (1.0f - reverb_.delay_feedback[ch]);
        io_quad_frame[ch] = std::clamp(io_quad_frame[ch] * dry + next_energy[ch] * mix, -1.0f, 1.0f);
    }
    reverb_.channel_energy = next_energy;
    ++reverb_.callbacks_run;
}

bool VjLiftSdkAxProfSynthDeep::register_wavetable_region(const SynWavetableRegion& region) {
    if (region.sample_rate_hz == 0u) {
        return false;
    }
    for (auto& existing : regions_) {
        if (existing.region_id == region.region_id) {
            existing = region;
            return true;
        }
    }
    regions_.push_back(region);
    return true;
}

const SynWavetableRegion* VjLiftSdkAxProfSynthDeep::syn_get_wavetable_data(uint16_t region_id) const noexcept {
    for (const auto& r : regions_) {
        if (r.region_id == region_id) {
            return &r;
        }
    }
    return nullptr;
}

void VjLiftSdkAxProfSynthDeep::syn_setup_lfo(
    size_t voice_idx,
    float freq_hz,
    float depth_cents,
    uint32_t delay_frames
) noexcept {
    if (voice_idx >= kAxSynthMaxVoices) return;
    auto& lfo = voices_[voice_idx].lfo;
    lfo.frequency_hz   = std::clamp(freq_hz, 0.0f, 40.0f);
    lfo.depth_cents    = std::clamp(depth_cents, -1200.0f, 1200.0f);
    lfo.phase_rad      = 0.0f;
    lfo.current_value  = 0.0f;
    lfo.delay_frames   = delay_frames;
    lfo.elapsed_frames = 0u;
    voices_[voice_idx].lfo_pitch_cents = 0.0f;
}

float VjLiftSdkAxProfSynthDeep::syn_run_lfo(size_t voice_idx, float delta_sec) noexcept {
    if (voice_idx >= kAxSynthMaxVoices) return 0.0f;
    auto& v   = voices_[voice_idx];
    auto& lfo = v.lfo;
    const float dt = (std::max)(0.0f, delta_sec);
    if (lfo.elapsed_frames < lfo.delay_frames) {
        ++lfo.elapsed_frames;
        lfo.current_value = 0.0f;
        v.lfo_pitch_cents = 0.0f;
        return 0.0f;
    }
    lfo.phase_rad += kTwoPi * lfo.frequency_hz * dt;
    if (lfo.phase_rad >= kTwoPi) {
        lfo.phase_rad = std::fmod(lfo.phase_rad, kTwoPi);
    }
    lfo.current_value = std::sin(lfo.phase_rad);
    v.lfo_pitch_cents = lfo.current_value * lfo.depth_cents;
    syn_update_src(voice_idx);
    return v.lfo_pitch_cents;
}

float VjLiftSdkAxProfSynthDeep::syn_get_relative_pitch(size_t voice_idx) const noexcept {
    if (voice_idx >= kAxSynthMaxVoices) return 1.0f;
    const auto& v = voices_[voice_idx];
    const float total_cents = static_cast<float>(v.base_pitch_cents + v.art_cents_offset) + v.lfo_pitch_cents;
    return std::pow(2.0f, std::clamp(total_cents, -4800.0f, 4800.0f) / 1200.0f);
}

void VjLiftSdkAxProfSynthDeep::syn_setup_pitch(
    size_t voice_idx,
    uint8_t midi_note,
    uint8_t root_key,
    int16_t fine_tune_cents
) noexcept {
    if (voice_idx >= kAxSynthMaxVoices) return;
    auto& v = voices_[voice_idx];
    v.midi_note        = static_cast<uint8_t>(midi_note & 0x7Fu);
    const int32_t semi = static_cast<int32_t>(v.midi_note) - static_cast<int32_t>(root_key & 0x7Fu);
    v.base_pitch_cents = semi * 100 + static_cast<int32_t>(fine_tune_cents);
    syn_update_src(voice_idx);
}

void VjLiftSdkAxProfSynthDeep::syn_setup_src(
    size_t voice_idx,
    uint32_t sample_rate_hz,
    uint32_t ax_output_hz
) noexcept {
    if (voice_idx >= kAxSynthMaxVoices) return;
    voices_[voice_idx].sample_rate_hz = (sample_rate_hz == 0u) ? 32000u : sample_rate_hz;
    syn_update_src(voice_idx, ax_output_hz);
}

void VjLiftSdkAxProfSynthDeep::syn_update_src(size_t voice_idx, uint32_t ax_output_hz) noexcept {
    if (voice_idx >= kAxSynthMaxVoices) return;
    auto& v = voices_[voice_idx];
    const uint32_t out_hz = (ax_output_hz == 0u) ? 32000u : ax_output_hz;
    const float rel_pitch = syn_get_relative_pitch(voice_idx);
    const float rate_scale = static_cast<float>(v.sample_rate_hz) / static_cast<float>(out_hz);
    v.pitch_ratio     = rel_pitch * rate_scale;
    v.src_ratio_16_16 = ax_ratio_to_src_16_16(v.pitch_ratio);
}

bool VjLiftSdkAxProfSynthDeep::syn_setup_adpcm(
    size_t voice_idx,
    uint32_t aram_addr,
    uint32_t loop_start,
    uint32_t loop_end,
    bool loop_en
) noexcept {
    if (voice_idx >= kAxSynthMaxVoices) return false;
    auto& v = voices_[voice_idx];
    v.sample_format = SynSampleFormat::Adpcm;
    v.aram_addr     = aram_addr;
    v.loop_start    = loop_start;
    v.loop_end      = loop_end;
    v.loop_enabled  = loop_en;
    return true;
}

bool VjLiftSdkAxProfSynthDeep::syn_setup_pcm16(
    size_t voice_idx,
    uint32_t aram_addr,
    uint32_t loop_start,
    uint32_t loop_end,
    bool loop_en
) noexcept {
    if (voice_idx >= kAxSynthMaxVoices) return false;
    auto& v = voices_[voice_idx];
    v.sample_format = SynSampleFormat::Pcm16;
    v.aram_addr     = aram_addr;
    v.loop_start    = loop_start;
    v.loop_end      = loop_end;
    v.loop_enabled  = loop_en;
    return true;
}

bool VjLiftSdkAxProfSynthDeep::syn_setup_pcm8(
    size_t voice_idx,
    uint32_t aram_addr,
    uint32_t loop_start,
    uint32_t loop_end,
    bool loop_en
) noexcept {
    if (voice_idx >= kAxSynthMaxVoices) return false;
    auto& v = voices_[voice_idx];
    v.sample_format = SynSampleFormat::Pcm8;
    v.aram_addr     = aram_addr;
    v.loop_start    = loop_start;
    v.loop_end      = loop_end;
    v.loop_enabled  = loop_en;
    return true;
}

bool VjLiftSdkAxProfSynthDeep::syn_setup_sample(size_t voice_idx, uint16_t region_id) noexcept {
    if (voice_idx >= kAxSynthMaxVoices) return false;
    const SynWavetableRegion* reg = syn_get_wavetable_data(region_id);
    if (!reg) return false;
    voices_[voice_idx].region_id = region_id;
    bool ok = false;
    switch (reg->format) {
        case SynSampleFormat::Adpcm:
            ok = syn_setup_adpcm(voice_idx, reg->aram_addr, reg->loop_start, reg->loop_end, reg->loop_enabled);
            break;
        case SynSampleFormat::Pcm16:
            ok = syn_setup_pcm16(voice_idx, reg->aram_addr, reg->loop_start, reg->loop_end, reg->loop_enabled);
            break;
        case SynSampleFormat::Pcm8:
            ok = syn_setup_pcm8(voice_idx, reg->aram_addr, reg->loop_start, reg->loop_end, reg->loop_enabled);
            break;
    }
    if (ok) {
        syn_setup_src(voice_idx, reg->sample_rate_hz, 32000u);
    }
    return ok;
}

bool VjLiftSdkAxProfSynthDeep::start_voice(
    size_t voice_idx,
    uint8_t channel,
    uint8_t midi_note,
    uint8_t velocity,
    uint16_t region_id
) noexcept {
    if (voice_idx >= kAxSynthMaxVoices) return false;
    const SynWavetableRegion* reg = syn_get_wavetable_data(region_id);
    if (!reg) return false;
    auto& v = voices_[voice_idx];
    v.allocated      = true;
    v.phase          = SynVoicePhase::Active;
    v.midi_channel   = static_cast<uint8_t>(channel & 0xFu);
    v.velocity       = static_cast<uint8_t>(velocity & 0x7Fu);
    v.envelope_level = static_cast<float>(v.velocity) / 127.0f;
    v.art_cents_offset = 0;
    v.lfo_pitch_cents  = 0.0f;
    if (!syn_setup_sample(voice_idx, region_id)) {
        return false;
    }
    syn_setup_pitch(voice_idx, midi_note, reg->root_key, reg->fine_tune_cents);
    return true;
}

void VjLiftSdkAxProfSynthDeep::syn_clear_voice_references(size_t voice_idx) noexcept {
    if (voice_idx >= kAxSynthMaxVoices) return;
    voices_[voice_idx] = SynDeepVoiceState{};
}

void VjLiftSdkAxProfSynthDeep::syn_set_voice_to_release(size_t voice_idx, float release_rate) noexcept {
    if (voice_idx >= kAxSynthMaxVoices) return;
    auto& v = voices_[voice_idx];
    if (!v.allocated) return;
    v.phase        = SynVoicePhase::Release;
    v.release_rate = std::clamp(release_rate, 0.005f, 1.0f);
}

bool VjLiftSdkAxProfSynthDeep::syn_service_voice(size_t voice_idx, float delta_sec) noexcept {
    if (voice_idx >= kAxSynthMaxVoices) return false;
    auto& v = voices_[voice_idx];
    if (!v.allocated || v.phase == SynVoicePhase::Idle) {
        return false;
    }
    (void)syn_run_lfo(voice_idx, delta_sec);
    if (v.phase == SynVoicePhase::Release) {
        v.envelope_level = (std::max)(0.0f, v.envelope_level - v.release_rate);
        if (v.envelope_level <= 0.0001f) {
            syn_clear_voice_references(voice_idx);
            return false;
        }
    }
    return true;
}

const SynDeepVoiceState& VjLiftSdkAxProfSynthDeep::voice(size_t idx) const noexcept {
    return voices_[idx < kAxSynthMaxVoices ? idx : 0u];
}

size_t VjLiftSdkAxProfSynthDeep::active_voice_count() const noexcept {
    size_t count = 0u;
    for (const auto& v : voices_) {
        if (v.allocated && v.phase != SynVoicePhase::Idle) {
            ++count;
        }
    }
    return count;
}

// ---- Static Thunks ----
int32_t VjLiftSdkAxProfSynthDeep::thunk_ax_get_current_profile(void* ctx, uint32_t, uint32_t) noexcept {
    if (!ctx) return -1;
    return static_cast<int32_t>(static_cast<VjLiftSdkAxProfSynthDeep*>(ctx)->ax_get_current_profile().profile_index);
}

int32_t VjLiftSdkAxProfSynthDeep::thunk_reverb_create(void* ctx, uint32_t arg0, uint32_t arg1) noexcept {
    if (!ctx) return -1;
    AxReverbHi4ChParams p{};
    p.mix      = static_cast<float>(arg0 & 0xFFu) / 255.0f;
    p.time_sec = static_cast<float>((std::max)(arg1 & 0xFFu, 1u)) * 0.1f;
    return static_cast<VjLiftSdkAxProfSynthDeep*>(ctx)->reverb_hi_create_dpl2(p) ? 0 : -1;
}

int32_t VjLiftSdkAxProfSynthDeep::thunk_reverb_modify(void* ctx, uint32_t arg0, uint32_t arg1) noexcept {
    if (!ctx) return -1;
    auto* self = static_cast<VjLiftSdkAxProfSynthDeep*>(ctx);
    AxReverbHi4ChParams p = self->reverb_state().params;
    p.mix     = static_cast<float>(arg0 & 0xFFu) / 255.0f;
    p.damping = static_cast<float>(arg1 & 0xFFu) / 255.0f;
    return self->reverb_hi_modify_dpl2(p) ? 0 : -1;
}

int32_t VjLiftSdkAxProfSynthDeep::thunk_reverb_init(void* ctx, uint32_t arg0, uint32_t arg1) noexcept {
    return thunk_reverb_create(ctx, arg0, arg1);
}

int32_t VjLiftSdkAxProfSynthDeep::thunk_reverb_shutdown(void* ctx, uint32_t, uint32_t) noexcept {
    if (!ctx) return -1;
    static_cast<VjLiftSdkAxProfSynthDeep*>(ctx)->axfx_reverb_hi_shutdown_dpl2();
    return 0;
}

int32_t VjLiftSdkAxProfSynthDeep::thunk_reverb_settings(void* ctx, uint32_t arg0, uint32_t arg1) noexcept {
    return thunk_reverb_modify(ctx, arg0, arg1);
}

int32_t VjLiftSdkAxProfSynthDeep::thunk_reverb_callback(void* ctx, uint32_t, uint32_t) noexcept {
    if (!ctx) return -1;
    std::array<float, 4> frame{0.25f, 0.25f, 0.1f, 0.1f};
    static_cast<VjLiftSdkAxProfSynthDeep*>(ctx)->axfx_reverb_hi_callback_dpl2(frame);
    return 0;
}

int32_t VjLiftSdkAxProfSynthDeep::thunk_ax_art_cents(void* ctx, uint32_t arg0, uint32_t arg1) noexcept {
    if (!ctx) return -1;
    static_cast<VjLiftSdkAxProfSynthDeep*>(ctx)->ax_art_apply_cents(arg0, static_cast<int32_t>(arg1));
    return 0;
}

int32_t VjLiftSdkAxProfSynthDeep::thunk_ax_art_lfo(void* ctx, uint32_t arg0, uint32_t arg1) noexcept {
    if (!ctx) return -1;
    const float dt = static_cast<float>((std::max)(arg1, 1u)) / 1000.0f;
    (void)static_cast<VjLiftSdkAxProfSynthDeep*>(ctx)->ax_art_lfo_step(arg0, dt);
    return 0;
}

int32_t VjLiftSdkAxProfSynthDeep::thunk_syn_setup_lfo(void* ctx, uint32_t arg0, uint32_t arg1) noexcept {
    if (!ctx) return -1;
    const float freq_hz = static_cast<float>(arg1 & 0xFFFFu) * 0.1f;
    const float depth   = static_cast<float>((arg1 >> 16u) & 0xFFFFu);
    static_cast<VjLiftSdkAxProfSynthDeep*>(ctx)->syn_setup_lfo(arg0, freq_hz, depth, 0u);
    return 0;
}

int32_t VjLiftSdkAxProfSynthDeep::thunk_syn_run_lfo(void* ctx, uint32_t arg0, uint32_t arg1) noexcept {
    return thunk_ax_art_lfo(ctx, arg0, arg1);
}

int32_t VjLiftSdkAxProfSynthDeep::thunk_syn_get_rel_pitch(void* ctx, uint32_t arg0, uint32_t) noexcept {
    if (!ctx) return -1;
    const float ratio = static_cast<VjLiftSdkAxProfSynthDeep*>(ctx)->syn_get_relative_pitch(arg0);
    return static_cast<int32_t>(ax_ratio_to_src_16_16(ratio));
}

int32_t VjLiftSdkAxProfSynthDeep::thunk_syn_setup_pitch(void* ctx, uint32_t arg0, uint32_t arg1) noexcept {
    if (!ctx) return -1;
    const auto note = static_cast<uint8_t>(arg1 & 0x7Fu);
    const auto root = static_cast<uint8_t>((arg1 >> 8u) & 0x7Fu);
    static_cast<VjLiftSdkAxProfSynthDeep*>(ctx)->syn_setup_pitch(arg0, note, root, 0);
    return 0;
}

int32_t VjLiftSdkAxProfSynthDeep::thunk_syn_setup_src(void* ctx, uint32_t arg0, uint32_t arg1) noexcept {
    if (!ctx) return -1;
    static_cast<VjLiftSdkAxProfSynthDeep*>(ctx)->syn_setup_src(arg0, arg1, 32000u);
    return 0;
}

int32_t VjLiftSdkAxProfSynthDeep::thunk_syn_update_src(void* ctx, uint32_t arg0, uint32_t arg1) noexcept {
    if (!ctx) return -1;
    static_cast<VjLiftSdkAxProfSynthDeep*>(ctx)->syn_update_src(arg0, arg1 == 0u ? 32000u : arg1);
    return 0;
}

int32_t VjLiftSdkAxProfSynthDeep::thunk_syn_setup_adpcm(void* ctx, uint32_t arg0, uint32_t arg1) noexcept {
    if (!ctx) return -1;
    return static_cast<VjLiftSdkAxProfSynthDeep*>(ctx)->syn_setup_adpcm(arg0, arg1, 0u, 0u, false) ? 0 : -1;
}

int32_t VjLiftSdkAxProfSynthDeep::thunk_syn_setup_pcm16(void* ctx, uint32_t arg0, uint32_t arg1) noexcept {
    if (!ctx) return -1;
    return static_cast<VjLiftSdkAxProfSynthDeep*>(ctx)->syn_setup_pcm16(arg0, arg1, 0u, 0u, false) ? 0 : -1;
}

int32_t VjLiftSdkAxProfSynthDeep::thunk_syn_setup_pcm8(void* ctx, uint32_t arg0, uint32_t arg1) noexcept {
    if (!ctx) return -1;
    return static_cast<VjLiftSdkAxProfSynthDeep*>(ctx)->syn_setup_pcm8(arg0, arg1, 0u, 0u, false) ? 0 : -1;
}

int32_t VjLiftSdkAxProfSynthDeep::thunk_syn_setup_sample(void* ctx, uint32_t arg0, uint32_t arg1) noexcept {
    if (!ctx) return -1;
    return static_cast<VjLiftSdkAxProfSynthDeep*>(ctx)->syn_setup_sample(arg0, static_cast<uint16_t>(arg1 & 0xFFFFu)) ? 0 : -1;
}

int32_t VjLiftSdkAxProfSynthDeep::thunk_syn_clear_voice_refs(void* ctx, uint32_t arg0, uint32_t) noexcept {
    if (!ctx) return -1;
    static_cast<VjLiftSdkAxProfSynthDeep*>(ctx)->syn_clear_voice_references(arg0);
    return 0;
}

int32_t VjLiftSdkAxProfSynthDeep::thunk_syn_set_voice_release(void* ctx, uint32_t arg0, uint32_t) noexcept {
    if (!ctx) return -1;
    static_cast<VjLiftSdkAxProfSynthDeep*>(ctx)->syn_set_voice_to_release(arg0, 0.25f);
    return 0;
}

int32_t VjLiftSdkAxProfSynthDeep::thunk_syn_service_voice(void* ctx, uint32_t arg0, uint32_t arg1) noexcept {
    if (!ctx) return -1;
    const float dt = static_cast<float>((std::max)(arg1, 1u)) / 1000.0f;
    return static_cast<VjLiftSdkAxProfSynthDeep*>(ctx)->syn_service_voice(arg0, dt) ? 1 : 0;
}

int32_t VjLiftSdkAxProfSynthDeep::thunk_syn_get_wt_data(void* ctx, uint32_t arg0, uint32_t) noexcept {
    if (!ctx) return -1;
    const auto* reg = static_cast<VjLiftSdkAxProfSynthDeep*>(ctx)->syn_get_wavetable_data(static_cast<uint16_t>(arg0 & 0xFFFFu));
    return reg ? static_cast<int32_t>(reg->region_id) : -1;
}

int32_t VjLiftSdkAxProfSynthDeep::thunk_dsp_debug_printf(void* ctx, uint32_t arg0, uint32_t) noexcept {
    if (!ctx) return -1;
    static_cast<VjLiftSdkAxProfSynthDeep*>(ctx)->dsp_debug_log("AX", arg0);
    return 0;
}

const std::array<AxSynthSymbolDescriptor, kAxSynthSymbolCount>&
VjLiftSdkAxProfSynthDeep::symbol_table() noexcept {
    static const std::array<AxSynthSymbolDescriptor, kAxSynthSymbolCount> kTable{{
        {kAddrAxGetCurrentProfile,      "AXProf.o",        "__AXGetCurrentProfile",     &VjLiftSdkAxProfSynthDeep::thunk_ax_get_current_profile},
        {kAddrReverbHiCreateDpl2,       "reverb_hi_4ch.o", "ReverbHICreateDpl2",        &VjLiftSdkAxProfSynthDeep::thunk_reverb_create},
        {kAddrReverbHiModifyDpl2,       "reverb_hi_4ch.o", "ReverbHIModifyDpl2",        &VjLiftSdkAxProfSynthDeep::thunk_reverb_modify},
        {kAddrAxFxReverbHiInitDpl2,     "reverb_hi_4ch.o", "AXFXReverbHiInitDpl2",      &VjLiftSdkAxProfSynthDeep::thunk_reverb_init},
        {kAddrAxFxReverbHiShutdownDpl2, "reverb_hi_4ch.o", "AXFXReverbHiShutdownDpl2",  &VjLiftSdkAxProfSynthDeep::thunk_reverb_shutdown},
        {kAddrAxFxReverbHiSettingsDpl2, "reverb_hi_4ch.o", "AXFXReverbHiSettingsDpl2",  &VjLiftSdkAxProfSynthDeep::thunk_reverb_settings},
        {kAddrAxFxReverbHiCallbackDpl2, "reverb_hi_4ch.o", "AXFXReverbHiCallbackDpl2",  &VjLiftSdkAxProfSynthDeep::thunk_reverb_callback},
        {kAddrAxArtCents,               "axartcents.o",    "AXARTCents",                &VjLiftSdkAxProfSynthDeep::thunk_ax_art_cents},
        {kAddrAxArtLfo,                 "axartlfo.o",      "AXARTLfo",                  &VjLiftSdkAxProfSynthDeep::thunk_ax_art_lfo},
        {kAddrSynSetupLfo,              "synlfo.o",        "__SYNSetupLfo",             &VjLiftSdkAxProfSynthDeep::thunk_syn_setup_lfo},
        {kAddrSynRunLfo,                "synlfo.o",        "__SYNRunLfo",               &VjLiftSdkAxProfSynthDeep::thunk_syn_run_lfo},
        {kAddrSynGetRelativePitch,      "synpitch.o",      "__SYNGetRelativePitch",     &VjLiftSdkAxProfSynthDeep::thunk_syn_get_rel_pitch},
        {kAddrSynSetupPitch,            "synpitch.o",      "__SYNSetupPitch",           &VjLiftSdkAxProfSynthDeep::thunk_syn_setup_pitch},
        {kAddrSynSetupSrc,              "synpitch.o",      "__SYNSetupSrc",             &VjLiftSdkAxProfSynthDeep::thunk_syn_setup_src},
        {kAddrSynUpdateSrc,             "synpitch.o",      "__SYNUpdateSrc",            &VjLiftSdkAxProfSynthDeep::thunk_syn_update_src},
        {kAddrSynSetupAdpcm,            "synsample.o",     "__SYNSetupAdpcm",           &VjLiftSdkAxProfSynthDeep::thunk_syn_setup_adpcm},
        {kAddrSynSetupPcm16,            "synsample.o",     "__SYNSetupPcm16",           &VjLiftSdkAxProfSynthDeep::thunk_syn_setup_pcm16},
        {kAddrSynSetupPcm8,             "synsample.o",     "__SYNSetupPcm8",            &VjLiftSdkAxProfSynthDeep::thunk_syn_setup_pcm8},
        {kAddrSynSetupSample,           "synsample.o",     "__SYNSetupSample",          &VjLiftSdkAxProfSynthDeep::thunk_syn_setup_sample},
        {kAddrSynClearVoiceRefs,        "synvoice.o",      "__SYNClearVoiceReferences", &VjLiftSdkAxProfSynthDeep::thunk_syn_clear_voice_refs},
        {kAddrSynSetVoiceToRelease,     "synvoice.o",      "__SYNSetVoiceToRelease",    &VjLiftSdkAxProfSynthDeep::thunk_syn_set_voice_release},
        {kAddrSynServiceVoice,          "synvoice.o",      "__SYNServiceVoice",         &VjLiftSdkAxProfSynthDeep::thunk_syn_service_voice},
        {kAddrSynGetWavetableData,      "synwt.o",         "__SYNGetWavetableData",     &VjLiftSdkAxProfSynthDeep::thunk_syn_get_wt_data},
        {kAddrDspDebugPrintf,           "dsp_debug.o",     "__DSP_debug_printf",        &VjLiftSdkAxProfSynthDeep::thunk_dsp_debug_printf}
    }};
    return kTable;
}

bool VjLiftSdkAxProfSynthDeep::is_verified_symbol(uint32_t ppc_va) noexcept {
    for (const auto& entry : symbol_table()) {
        if (entry.ppc_va == ppc_va) {
            return true;
        }
    }
    return false;
}

DispatchRegisterStatus VjLiftSdkAxProfSynthDeep::dispatch(
    uint32_t ppc_va,
    uint32_t arg0,
    uint32_t arg1,
    int32_t& out_return_code
) noexcept {
    out_return_code = -1;
    if ((ppc_va & 3u) != 0u) {
        ++dispatch_rejects_;
        return DispatchRegisterStatus::UnalignedAddress;
    }
    if (ppc_va < kAxSynthTextStart || ppc_va >= kAxSynthTextEnd) {
        ++dispatch_rejects_;
        return DispatchRegisterStatus::OutOfTextSection;
    }
    for (const auto& entry : symbol_table()) {
        if (entry.ppc_va == ppc_va) {
            out_return_code = entry.handler(this, arg0, arg1);
            ++dispatch_calls_;
            return DispatchRegisterStatus::Ok;
        }
    }
    ++dispatch_rejects_;
    return DispatchRegisterStatus::NonEntryHookRejected;
}

} // namespace vj::decompiled

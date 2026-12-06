#include "vj_lift_sdk_syn_seq_axart.hpp"

#include <algorithm>
#include <cmath>

namespace vj::decompiled {

namespace {

using namespace syn_seq_axart_anchors;

inline SynSeqAxartLiftContext* unwrap_ctx(void* user_ctx) noexcept {
    auto* ctx = static_cast<SynSeqAxartLiftContext*>(user_ctx);
    if (!ctx || !ctx->ppc || !ctx->mem) {
        return nullptr;
    }
    return ctx;
}

inline void finish_ppc_call(vj::runtime::PPCContext& ppc) noexcept {
    ppc.pc = ppc.lr & 0xFFFFFFFCu;
}

inline void reset_channel_defaults(SynChannelState& ch) noexcept {
    ch.cc.fill(0u);
    ch.cc[7u] = 100u;  // Volume
    ch.cc[10u] = 64u;  // Pan center
    ch.cc[11u] = 127u; // Expression
    ch.pitch_bend = 0;
}

// ============================================================================
// seq.o
// ============================================================================
int32_t lift_SEQHandleSynthEvent(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t seq_va = ctx->ppc->r[3];
    const uint32_t status = ctx->ppc->r[4] & 0xFFu;
    auto& seq = ctx->state.sequences[seq_va];
    seq.seq_va = seq_va;
    ++seq.synth_events_handled;
    if (seq_va != 0u) {
        ctx->mem->write_u32(seq_va + 0x10u, status);
        ctx->mem->write_u32(seq_va + 0x14u, seq.synth_events_handled);
    }
    ctx->ppc->r[3] = seq.synth_events_handled;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_SEQRunEvent(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t seq_va = ctx->ppc->r[3];
    auto& seq = ctx->state.sequences[seq_va];
    seq.seq_va = seq_va;
    ++seq.events_run;
    if (seq_va != 0u) {
        ctx->mem->write_u32(seq_va + 0x0Cu, seq.events_run);
    }
    ctx->ppc->r[3] = seq.events_run;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_SEQRunAudioFrame(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    uint32_t playing = 0u;
    for (auto& kv : ctx->state.sequences) {
        auto& seq = kv.second;
        if (seq.state == 1u || seq.state == 2u) {
            ++seq.frames_run;
            if (seq.seq_va != 0u) {
                ctx->mem->write_u32(seq.seq_va + 0x08u, seq.frames_run);
            }
            ++playing;
        }
    }
    ctx->ppc->r[3] = playing;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_SEQSetState(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t seq_va = ctx->ppc->r[3];
    const uint32_t st = ctx->ppc->r[4];
    auto& seq = ctx->state.sequences[seq_va];
    seq.seq_va = seq_va;
    seq.state = st;
    if (seq_va != 0u) {
        ctx->mem->write_u32(seq_va + 0x04u, st);
    }
    ctx->ppc->r[3] = st;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

// ============================================================================
// syn.o
// ============================================================================
int32_t lift_SYNRemoveSynthFromList(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t synth_va = ctx->ppc->r[3];
    const size_t erased = ctx->state.synths.erase(synth_va);
    ctx->ppc->r[3] = static_cast<uint32_t>(erased);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_SYNRunAudioFrame(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ++ctx->state.syn_frames_run;
    for (auto& kv : ctx->state.synths) {
        auto& syn = kv.second;
        while (!syn.midi_queue.empty()) {
            const auto pkt = syn.midi_queue.front();
            syn.midi_queue.pop_front();
            const uint8_t ch_idx = pkt.status & 0x0Fu;
            const uint8_t cmd = pkt.status & 0xF0u;
            auto& ch = syn.channels[ch_idx];
            if (cmd == 0x90u && pkt.data2 > 0u) {
                ch.last_note = pkt.data1;
                ch.last_velocity = pkt.data2;
                ++ch.note_on_count;
            } else if (cmd == 0xB0u) {
                ch.cc[pkt.data1 & 0x7Fu] = pkt.data2;
            } else if (cmd == 0xC0u) {
                ch.program = pkt.data1;
            }
        }
    }
    ctx->ppc->r[3] = ctx->state.syn_frames_run;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_SYNInitSynth(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t synth_va = ctx->ppc->r[3];
    const uint32_t wt_va = ctx->ppc->r[4];
    const uint32_t aram_base = ctx->ppc->r[5];
    const uint32_t prio = ctx->ppc->r[6];
    SynInstanceState inst{};
    inst.synth_va = synth_va;
    inst.wt_va = wt_va;
    inst.sample_base = aram_base;
    inst.priority = prio;
    inst.active = true;
    for (auto& ch : inst.channels) {
        reset_channel_defaults(ch);
    }
    ctx->state.synths[synth_va] = std::move(inst);
    if (synth_va != 0u) {
        ctx->mem->write_u32(synth_va + 0x00u, wt_va);
        ctx->mem->write_u32(synth_va + 0x04u, aram_base);
        ctx->mem->write_u32(synth_va + 0x08u, prio);
    }
    ctx->ppc->r[3] = 0u;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_SYNQuitSynth(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t synth_va = ctx->ppc->r[3];
    auto it = ctx->state.synths.find(synth_va);
    if (it != ctx->state.synths.end()) {
        it->second.active = false;
        ctx->state.synths.erase(it);
    }
    ctx->ppc->r[3] = 0u;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_SYNMidiInput(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t synth_va = ctx->ppc->r[3];
    const uint32_t input_va = ctx->ppc->r[4];
    auto& syn = ctx->state.synths[synth_va];
    syn.synth_va = synth_va;
    if (input_va != 0u) {
        SynMidiPacket pkt{};
        pkt.status = ctx->mem->read_u8(input_va + 0u);
        pkt.data1 = ctx->mem->read_u8(input_va + 1u);
        pkt.data2 = ctx->mem->read_u8(input_va + 2u);
        syn.midi_queue.push_back(pkt);
    }
    ctx->ppc->r[3] = static_cast<uint32_t>(syn.midi_queue.size());
    finish_ppc_call(*ctx->ppc);
    return 0;
}

// ============================================================================
// synctrl.o
// ============================================================================
int32_t lift_SYNSetData(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t synth_va = ctx->ppc->r[3];
    const uint8_t ch_idx = static_cast<uint8_t>(ctx->ppc->r[4] & 0x0Fu);
    const uint8_t val = static_cast<uint8_t>(ctx->ppc->r[5] & 0x7Fu);
    ctx->state.synths[synth_va].channels[ch_idx].cc[6u] = val; // Data Entry MSB
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_SYNSetController(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t synth_va = ctx->ppc->r[3];
    const uint8_t ch_idx = static_cast<uint8_t>(ctx->ppc->r[4] & 0x0Fu);
    const uint8_t ctrl = static_cast<uint8_t>(ctx->ppc->r[5] & 0x7Fu);
    const uint8_t val = static_cast<uint8_t>(ctx->ppc->r[6] & 0x7Fu);
    ctx->state.synths[synth_va].channels[ch_idx].cc[ctrl] = val;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_SYNResetController0(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t synth_va = ctx->ppc->r[3];
    const uint8_t ch_idx = static_cast<uint8_t>(ctx->ppc->r[4] & 0x0Fu);
    ctx->state.synths[synth_va].channels[ch_idx].cc[0u] = 0u;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_SYNResetController(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t synth_va = ctx->ppc->r[3];
    const uint8_t ch_idx = static_cast<uint8_t>(ctx->ppc->r[4] & 0x0Fu);
    reset_channel_defaults(ctx->state.synths[synth_va].channels[ch_idx]);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_SYNResetAllControllers(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t synth_va = ctx->ppc->r[3];
    for (auto& ch : ctx->state.synths[synth_va].channels) {
        reset_channel_defaults(ch);
    }
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_SYNNoteOn(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t synth_va = ctx->ppc->r[3];
    const uint8_t ch_idx = static_cast<uint8_t>(ctx->ppc->r[4] & 0x0Fu);
    const uint8_t note = static_cast<uint8_t>(ctx->ppc->r[5] & 0x7Fu);
    const uint8_t vel = static_cast<uint8_t>(ctx->ppc->r[6] & 0x7Fu);
    auto& ch = ctx->state.synths[synth_va].channels[ch_idx];
    ch.last_note = note;
    ch.last_velocity = vel;
    ++ch.note_on_count;
    ctx->ppc->r[3] = ch.note_on_count;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_SYNRunInputBufferEvents(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t synth_va = ctx->ppc->r[3];
    auto& syn = ctx->state.synths[synth_va];
    uint32_t processed = 0u;
    while (!syn.midi_queue.empty()) {
        const auto pkt = syn.midi_queue.front();
        syn.midi_queue.pop_front();
        const uint8_t ch_idx = pkt.status & 0x0Fu;
        const uint8_t cmd = pkt.status & 0xF0u;
        if (cmd == 0x90u && pkt.data2 > 0u) {
            syn.channels[ch_idx].last_note = pkt.data1;
            syn.channels[ch_idx].last_velocity = pkt.data2;
            ++syn.channels[ch_idx].note_on_count;
        } else if (cmd == 0xB0u) {
            syn.channels[ch_idx].cc[pkt.data1 & 0x7Fu] = pkt.data2;
        }
        ++processed;
    }
    ctx->ppc->r[3] = processed;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

// ============================================================================
// synenv.o
// ============================================================================
int32_t lift_SYNSetupVolumeEnvelope(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t voice_va = ctx->ppc->r[3];
    auto& v = ctx->state.voices[voice_va];
    v.volume_stage = 0;
    v.volume_level = 0;
    v.volume_delta = 4096;
    if (voice_va != 0u) {
        ctx->mem->write_u32(voice_va + 0x00u, static_cast<uint32_t>(v.volume_stage));
        ctx->mem->write_u32(voice_va + 0x04u, static_cast<uint32_t>(v.volume_level));
    }
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_SYNSetupPitchEnvelope(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t voice_va = ctx->ppc->r[3];
    auto& v = ctx->state.voices[voice_va];
    v.pitch_stage = 0;
    v.pitch_cents = 0;
    v.pitch_delta = 32;
    if (voice_va != 0u) {
        ctx->mem->write_u32(voice_va + 0x08u, static_cast<uint32_t>(v.pitch_stage));
        ctx->mem->write_u32(voice_va + 0x0Cu, static_cast<uint32_t>(v.pitch_cents));
    }
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_SYNRunVolumeEnvelope(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t voice_va = ctx->ppc->r[3];
    auto& v = ctx->state.voices[voice_va];
    v.volume_level = std::min<int32_t>(v.volume_level + v.volume_delta, 0x0000FFFF);
    if (v.volume_level >= 0x0000FFFF && v.volume_stage == 0) {
        v.volume_stage = 1;
    }
    if (voice_va != 0u) {
        ctx->mem->write_u32(voice_va + 0x00u, static_cast<uint32_t>(v.volume_stage));
        ctx->mem->write_u32(voice_va + 0x04u, static_cast<uint32_t>(v.volume_level));
    }
    ctx->ppc->r[3] = static_cast<uint32_t>(v.volume_level);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_SYNRunPitchEnvelope(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t voice_va = ctx->ppc->r[3];
    auto& v = ctx->state.voices[voice_va];
    v.pitch_cents += v.pitch_delta;
    if (voice_va != 0u) {
        ctx->mem->write_u32(voice_va + 0x0Cu, static_cast<uint32_t>(v.pitch_cents));
    }
    ctx->ppc->r[3] = static_cast<uint32_t>(v.pitch_cents);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

// ============================================================================
// synmix.o
// ============================================================================
int32_t lift_SYNSetupVolume(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t voice_va = ctx->ppc->r[3];
    auto& v = ctx->state.voices[voice_va];
    v.voice_input_db = static_cast<int32_t>(ctx->ppc->r[4]);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_SYNSetupPan(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t voice_va = ctx->ppc->r[3];
    auto& v = ctx->state.voices[voice_va];
    v.pan = static_cast<uint8_t>(std::min<uint32_t>(ctx->ppc->r[4], 127u));
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_SYNGetVoiceInput(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t voice_va = ctx->ppc->r[3];
    ctx->ppc->r[3] = static_cast<uint32_t>(ctx->state.voices[voice_va].voice_input_db);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_SYNGetVoiceFader(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t voice_va = ctx->ppc->r[3];
    ctx->ppc->r[3] = static_cast<uint32_t>(ctx->state.voices[voice_va].voice_fader_db);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_SYNUpdateMix(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t voice_va = ctx->ppc->r[3];
    auto& v = ctx->state.voices[voice_va];
    ++v.mix_updates;
    if (voice_va != 0u) {
        ctx->mem->write_u32(voice_va + 0x10u, static_cast<uint32_t>(v.voice_input_db));
        ctx->mem->write_u32(voice_va + 0x14u, static_cast<uint32_t>(v.pan));
    }
    ctx->ppc->r[3] = v.mix_updates;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

// ============================================================================
// axart.o / axart3d.o
// ============================================================================
int32_t lift_AXARTInit(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.axart_initialized = true;
    ctx->state.axart_service_count = 0u;
    ctx->ppc->r[3] = 0u;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXARTServiceSounds(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ++ctx->state.axart_service_count;
    ctx->ppc->r[3] = ctx->state.axart_service_count;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXARTSet3DDopplerScale(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.doppler_scale = static_cast<float>(ctx->ppc->f[1]);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXARTSet3DDistanceScale(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.distance_scale = static_cast<float>(ctx->ppc->f[1]);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXART3DSound(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    // Reads Big-Endian 3D position (x,y,z floats at +0x00..+0x08) and writes distance attenuation (+0x10) & pan (+0x14)
    const uint32_t emitter_va = ctx->ppc->r[3];
    if (emitter_va != 0u && ctx->mem->is_valid_range(emitter_va, 0x18u)) {
        const float px = ctx->mem->read_f32(emitter_va + 0x00u);
        const float py = ctx->mem->read_f32(emitter_va + 0x04u);
        const float pz = ctx->mem->read_f32(emitter_va + 0x08u);
        const float dist = std::sqrt(px * px + py * py + pz * pz) * ctx->state.distance_scale;
        const float atten = 1.0f / (1.0f + dist * 0.05f);
        const uint32_t pan = static_cast<uint32_t>(std::clamp<float>(64.0f + px * 4.0f, 0.0f, 127.0f));
        ctx->mem->write_f32(emitter_va + 0x10u, atten);
        ctx->mem->write_u32(emitter_va + 0x14u, pan);
    }
    ++ctx->state.axart3d_eval_count;
    ctx->ppc->r[3] = ctx->state.axart3d_eval_count;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

struct HookBinding {
    uint32_t ppc_va;
    std::string_view unit_name;
    std::string_view symbol_name;
    LiftedDispatchFn fn;
};

constexpr std::array<HookBinding, 30u> kAllBindings = {{
    // seq.o (4)
    {kSeqHandleSynthEventVa,     "seq.o",     "__SEQHandleSynthEvent",    &lift_SEQHandleSynthEvent},
    {kSeqRunEventVa,             "seq.o",     "__SEQRunEvent",            &lift_SEQRunEvent},
    {kSeqRunAudioFrameVa,        "seq.o",     "SEQRunAudioFrame",         &lift_SEQRunAudioFrame},
    {kSeqSetStateVa,             "seq.o",     "SEQSetState",              &lift_SEQSetState},
    // syn.o (5)
    {kSynRemoveSynthFromListVa,  "syn.o",     "__SYNRemoveSynthFromList", &lift_SYNRemoveSynthFromList},
    {kSynRunAudioFrameVa,        "syn.o",     "SYNRunAudioFrame",         &lift_SYNRunAudioFrame},
    {kSynInitSynthVa,            "syn.o",     "SYNInitSynth",             &lift_SYNInitSynth},
    {kSynQuitSynthVa,            "syn.o",     "SYNQuitSynth",             &lift_SYNQuitSynth},
    {kSynMidiInputVa,            "syn.o",     "SYNMidiInput",             &lift_SYNMidiInput},
    // synctrl.o (7)
    {kSynSetDataVa,              "synctrl.o", "__SYNSetData",             &lift_SYNSetData},
    {kSynSetControllerVa,        "synctrl.o", "__SYNSetController",       &lift_SYNSetController},
    {kSynResetController0Va,     "synctrl.o", "__SYNResetController0",    &lift_SYNResetController0},
    {kSynResetControllerVa,      "synctrl.o", "__SYNResetController",     &lift_SYNResetController},
    {kSynResetAllControllersVa,  "synctrl.o", "__SYNResetAllControllers", &lift_SYNResetAllControllers},
    {kSynNoteOnVa,               "synctrl.o", "__SYNNoteOn",              &lift_SYNNoteOn},
    {kSynRunInputBufferEventsVa, "synctrl.o", "__SYNRunInputBufferEvents",&lift_SYNRunInputBufferEvents},
    // synenv.o (4)
    {kSynSetupVolumeEnvelopeVa,  "synenv.o",  "__SYNSetupVolumeEnvelope", &lift_SYNSetupVolumeEnvelope},
    {kSynSetupPitchEnvelopeVa,   "synenv.o",  "__SYNSetupPitchEnvelope",  &lift_SYNSetupPitchEnvelope},
    {kSynRunVolumeEnvelopeVa,    "synenv.o",  "__SYNRunVolumeEnvelope",   &lift_SYNRunVolumeEnvelope},
    {kSynRunPitchEnvelopeVa,     "synenv.o",  "__SYNRunPitchEnvelope",    &lift_SYNRunPitchEnvelope},
    // synmix.o (5)
    {kSynSetupVolumeVa,          "synmix.o",  "__SYNSetupVolume",         &lift_SYNSetupVolume},
    {kSynSetupPanVa,             "synmix.o",  "__SYNSetupPan",            &lift_SYNSetupPan},
    {kSynGetVoiceInputVa,        "synmix.o",  "__SYNGetVoiceInput",       &lift_SYNGetVoiceInput},
    {kSynGetVoiceFaderVa,        "synmix.o",  "__SYNGetVoiceFader",       &lift_SYNGetVoiceFader},
    {kSynUpdateMixVa,            "synmix.o",  "__SYNUpdateMix",           &lift_SYNUpdateMix},
    // axart.o (2)
    {kAxartInitVa,               "axart.o",   "AXARTInit",                &lift_AXARTInit},
    {kAxartServiceSoundsVa,      "axart.o",   "AXARTServiceSounds",       &lift_AXARTServiceSounds},
    // axart3d.o (3)
    {kAxartSet3dDopplerScaleVa,  "axart3d.o", "AXARTSet3DDopplerScale",   &lift_AXARTSet3DDopplerScale},
    {kAxartSet3dDistanceScaleVa, "axart3d.o", "AXARTSet3DDistanceScale",  &lift_AXARTSet3DDistanceScale},
    {kAxart3dSoundVa,            "axart3d.o", "AXART3DSound",             &lift_AXART3DSound},
}};

constexpr std::array<SynSeqAxartVerifiedEntry, 30u> kVerifiedEntries = []() constexpr {
    std::array<SynSeqAxartVerifiedEntry, 30u> arr{};
    for (size_t i = 0u; i < kAllBindings.size(); ++i) {
        arr[i] = SynSeqAxartVerifiedEntry{kAllBindings[i].ppc_va, kAllBindings[i].unit_name, kAllBindings[i].symbol_name};
    }
    return arr;
}();

size_t register_unit(DecompDispatchRegistry& reg, std::string_view unit, bool allow_override) {
    size_t count = 0u;
    for (const auto& b : kAllBindings) {
        if (b.unit_name == unit) {
            if (reg.register_handler(b.ppc_va, b.symbol_name, b.fn, allow_override) == DispatchRegisterStatus::Ok) {
                ++count;
            }
        }
    }
    return count;
}

} // namespace

std::span<const SynSeqAxartVerifiedEntry> syn_seq_axart_verified_entries() noexcept {
    return kVerifiedEntries;
}

size_t register_syn_seq_axart_known_entries(DecompDispatchRegistry& reg) {
    size_t count = 0u;
    for (const auto& e : kVerifiedEntries) {
        if (reg.register_known_entry_point(e.ppc_va, e.symbol_name)) {
            ++count;
        }
    }
    return count;
}

size_t register_seq_hooks(DecompDispatchRegistry& reg, bool allow_override)     { return register_unit(reg, "seq.o", allow_override); }
size_t register_syn_hooks(DecompDispatchRegistry& reg, bool allow_override)     { return register_unit(reg, "syn.o", allow_override); }
size_t register_synctrl_hooks(DecompDispatchRegistry& reg, bool allow_override) { return register_unit(reg, "synctrl.o", allow_override); }
size_t register_synenv_hooks(DecompDispatchRegistry& reg, bool allow_override)  { return register_unit(reg, "synenv.o", allow_override); }
size_t register_synmix_hooks(DecompDispatchRegistry& reg, bool allow_override)  { return register_unit(reg, "synmix.o", allow_override); }
size_t register_axart_hooks(DecompDispatchRegistry& reg, bool allow_override)   { return register_unit(reg, "axart.o", allow_override); }
size_t register_axart3d_hooks(DecompDispatchRegistry& reg, bool allow_override) { return register_unit(reg, "axart3d.o", allow_override); }

size_t register_syn_seq_axart_hooks(DecompDispatchRegistry& reg, bool allow_override) {
    size_t total = 0u;
    total += register_seq_hooks(reg, allow_override);
    total += register_syn_hooks(reg, allow_override);
    total += register_synctrl_hooks(reg, allow_override);
    total += register_synenv_hooks(reg, allow_override);
    total += register_synmix_hooks(reg, allow_override);
    total += register_axart_hooks(reg, allow_override);
    total += register_axart3d_hooks(reg, allow_override);
    return total;
}

} // namespace vj::decompiled

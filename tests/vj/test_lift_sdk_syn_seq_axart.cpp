#include "decompiled/vj_lift_sdk_syn_seq_axart.hpp"

#include <cstdio>
#include <cstdlib>

namespace {

int g_assertions = 0;

void check(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        std::fprintf(stderr, "FAIL [line %d]: %s\n", line, expr);
        std::exit(1);
    }
}

#define CHECK(cond) check((cond), #cond, __LINE__)

int32_t dummy_handler(void*, uint32_t, uint32_t) { return 0; }

} // namespace

int main() {
    using namespace vj::decompiled;
    using namespace vj::decompiled::syn_seq_axart_anchors;

    constexpr uint32_t kTextStart = 0x80003100u;
    constexpr uint32_t kTextEnd   = 0x801F6760u;

    DecompDispatchRegistry reg(kTextStart, kTextEnd);
    CHECK(register_syn_seq_axart_known_entries(reg) == 30u);

    CHECK(reg.register_handler(kSynInitSynthVa + 4u, "non_entry", &dummy_handler) == DispatchRegisterStatus::NonEntryHookRejected);
    CHECK(reg.register_handler(kSeqSetStateVa + 2u, "unaligned", &dummy_handler) == DispatchRegisterStatus::UnalignedAddress);
    CHECK(reg.register_handler(kAxartInitVa, "null_fn", nullptr) == DispatchRegisterStatus::NullHandler);

    CHECK(register_syn_seq_axart_hooks(reg) == 30u);
    CHECK(reg.audit_report().registered_handler_count == 30u);

    vj::runtime::Memory mem;
    vj::runtime::PPCContext ppc;
    ppc.reset(kSynInitSynthVa);
    SynSeqAxartLiftContext ctx{&ppc, &mem, {}};

    auto call = [&](uint32_t va) {
        ppc.lr = kSynInitSynthVa;
        int32_t rc = -99;
        CHECK(reg.dispatch(va, &ctx, 0u, 0u, rc));
        CHECK(rc == 0);
        CHECK(ppc.pc == kSynInitSynthVa);
    };

    const uint32_t seq_va     = vj::runtime::kGcRamBase + 0x00520000u;
    const uint32_t synth_va   = vj::runtime::kGcRamBase + 0x00521000u;
    const uint32_t midi_va    = vj::runtime::kGcRamBase + 0x00522000u;
    const uint32_t voice_va   = vj::runtime::kGcRamBase + 0x00523000u;
    const uint32_t emitter_va = vj::runtime::kGcRamBase + 0x00524000u;

    // 1. SEQ
    ppc.r[3] = seq_va; ppc.r[4] = 1u; call(kSeqSetStateVa);
    CHECK(mem.read_u32(seq_va + 0x04u) == 1u);
    call(kSeqRunAudioFrameVa);
    CHECK(ppc.r[3] == 1u);
    CHECK(mem.read_u32(seq_va + 0x08u) == 1u);
    ppc.r[3] = seq_va; call(kSeqRunEventVa);
    CHECK(mem.read_u32(seq_va + 0x0Cu) == 1u);
    ppc.r[3] = seq_va; ppc.r[4] = 0x90u; call(kSeqHandleSynthEventVa);
    CHECK(mem.read_u32(seq_va + 0x10u) == 0x90u);

    // 2. SYN + SYNCTRL
    ppc.r[3] = synth_va;
    ppc.r[4] = vj::runtime::kGcRamBase + 0x00530000u;
    ppc.r[5] = 0x00020000u;
    ppc.r[6] = 20u;
    call(kSynInitSynthVa);
    CHECK(mem.read_u32(synth_va + 0x08u) == 20u);

    mem.write_u8(midi_va + 0u, 0x92u); // Note On ch 2
    mem.write_u8(midi_va + 1u, 60u);   // Middle C
    mem.write_u8(midi_va + 2u, 110u);  // Vel
    ppc.r[3] = synth_va; ppc.r[4] = midi_va; call(kSynMidiInputVa);
    CHECK(ppc.r[3] == 1u);
    ppc.r[3] = synth_va; call(kSynRunInputBufferEventsVa);
    CHECK(ppc.r[3] == 1u);
    CHECK(ctx.state.synths[synth_va].channels[2u].last_note == 60u);

    ppc.r[3] = synth_va; ppc.r[4] = 2u; ppc.r[5] = 7u; ppc.r[6] = 90u; call(kSynSetControllerVa);
    CHECK(ctx.state.synths[synth_va].channels[2u].cc[7u] == 90u);
    ppc.r[3] = synth_va; ppc.r[4] = 2u; ppc.r[5] = 55u; call(kSynSetDataVa);
    CHECK(ctx.state.synths[synth_va].channels[2u].cc[6u] == 55u);
    ppc.r[3] = synth_va; ppc.r[4] = 2u; call(kSynResetController0Va);
    ppc.r[3] = synth_va; ppc.r[4] = 2u; call(kSynResetControllerVa);
    CHECK(ctx.state.synths[synth_va].channels[2u].cc[7u] == 100u);
    ppc.r[3] = synth_va; call(kSynResetAllControllersVa);
    ppc.r[3] = synth_va; ppc.r[4] = 3u; ppc.r[5] = 64u; ppc.r[6] = 127u; call(kSynNoteOnVa);
    CHECK(ctx.state.synths[synth_va].channels[3u].last_note == 64u);

    call(kSynRunAudioFrameVa);
    CHECK(ppc.r[3] == 1u);

    // 3. SYNENV + SYNMIX
    ppc.r[3] = voice_va; call(kSynSetupVolumeEnvelopeVa);
    ppc.r[3] = voice_va; call(kSynRunVolumeEnvelopeVa);
    CHECK(ppc.r[3] == 4096u);
    CHECK(mem.read_u32(voice_va + 0x04u) == 4096u);

    ppc.r[3] = voice_va; call(kSynSetupPitchEnvelopeVa);
    ppc.r[3] = voice_va; call(kSynRunPitchEnvelopeVa);
    CHECK(ppc.r[3] == 32u);

    ppc.r[3] = voice_va; ppc.r[4] = static_cast<uint32_t>(-120); call(kSynSetupVolumeVa);
    ppc.r[3] = voice_va; ppc.r[4] = 96u; call(kSynSetupPanVa);
    ppc.r[3] = voice_va; call(kSynGetVoiceInputVa);
    CHECK(static_cast<int32_t>(ppc.r[3]) == -120);
    ppc.r[3] = voice_va; call(kSynGetVoiceFaderVa);
    CHECK(ppc.r[3] == 0u);
    ppc.r[3] = voice_va; call(kSynUpdateMixVa);
    CHECK(mem.read_u32(voice_va + 0x14u) == 96u);

    // 4. AXART + AXART3D
    call(kAxartInitVa);
    CHECK(ctx.state.axart_initialized);
    call(kAxartServiceSoundsVa);
    CHECK(ppc.r[3] == 1u);
    ppc.f[1] = 1.25; call(kAxartSet3dDopplerScaleVa);
    ppc.f[1] = 2.0;  call(kAxartSet3dDistanceScaleVa);
    mem.write_f32(emitter_va + 0x00u, 5.0f);
    mem.write_f32(emitter_va + 0x04u, 0.0f);
    mem.write_f32(emitter_va + 0x08u, 0.0f);
    ppc.r[3] = emitter_va; call(kAxart3dSoundVa);
    CHECK(mem.read_f32(emitter_va + 0x10u) < 1.0f);
    CHECK(mem.read_u32(emitter_va + 0x14u) == 84u);

    // Quit & remove synth
    ppc.r[3] = synth_va; call(kSynQuitSynthVa);
    ppc.r[3] = synth_va; call(kSynRemoveSynthFromListVa);

    std::printf("test_lift_sdk_syn_seq_axart PASSED (%d assertions)\n", g_assertions);
    return 0;
}

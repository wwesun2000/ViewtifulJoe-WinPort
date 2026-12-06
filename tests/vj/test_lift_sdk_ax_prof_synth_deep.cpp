#include "decompiled/vj_lift_sdk_ax_prof_synth_deep.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string_view>
#include <unordered_map>

namespace {

int g_checks_passed = 0;
int g_checks_failed = 0;

void expect_true(bool cond, const char* msg) {
    if (cond) {
        ++g_checks_passed;
    } else {
        ++g_checks_failed;
        std::cerr << "[FAIL] " << msg << "\n";
    }
}

struct MockAxRegistry {
    std::unordered_map<uint32_t, std::string_view> entries;
    std::unordered_map<uint32_t, vj::decompiled::LiftedDispatchFn> handlers;

    bool register_known_entry_point(uint32_t va, std::string_view name) {
        entries[va] = name;
        return true;
    }

    vj::decompiled::DispatchRegisterStatus register_handler(
        uint32_t va,
        std::string_view,
        vj::decompiled::LiftedDispatchFn fn,
        bool
    ) {
        if (!fn) return vj::decompiled::DispatchRegisterStatus::NullHandler;
        if (entries.find(va) == entries.end()) return vj::decompiled::DispatchRegisterStatus::NonEntryHookRejected;
        handlers[va] = fn;
        return vj::decompiled::DispatchRegisterStatus::Ok;
    }
};

} // namespace

int main() {
    using namespace vj::decompiled;

    VjLiftSdkAxProfSynthDeep synth;

    // 1. Verify all 24 verified audio SDK symbols
    expect_true(VjLiftSdkAxProfSynthDeep::symbol_table().size() == 24u, "symbol_table has 24 verified audio SDK entries");
    bool all_valid = true;
    for (const auto& s : VjLiftSdkAxProfSynthDeep::symbol_table()) {
        if ((s.ppc_va & 3u) != 0u || s.ppc_va < kAxSynthTextStart || s.ppc_va >= kAxSynthTextEnd || s.handler == nullptr) {
            all_valid = false;
        }
    }
    expect_true(all_valid, "all 24 audio SDK addresses are aligned and in GVFJ08 .text");

    // 2. Register wavetable regions (ADPCM, PCM16, PCM8) and lookup via __SYNGetWavetableData
    SynWavetableRegion reg_adpcm{};
    reg_adpcm.region_id       = 10u;
    reg_adpcm.root_key        = 60u;
    reg_adpcm.fine_tune_cents = 0;
    reg_adpcm.format          = SynSampleFormat::Adpcm;
    reg_adpcm.sample_rate_hz  = 32000u;
    reg_adpcm.aram_addr       = 0x00100000u;
    reg_adpcm.loop_start      = 128u;
    reg_adpcm.loop_end        = 4096u;
    reg_adpcm.loop_enabled    = true;

    SynWavetableRegion reg_pcm16{};
    reg_pcm16.region_id       = 20u;
    reg_pcm16.root_key        = 60u;
    reg_pcm16.fine_tune_cents = 50;
    reg_pcm16.format          = SynSampleFormat::Pcm16;
    reg_pcm16.sample_rate_hz  = 48000u;
    reg_pcm16.aram_addr       = 0x00200000u;

    SynWavetableRegion reg_pcm8{};
    reg_pcm8.region_id       = 30u;
    reg_pcm8.root_key        = 69u;
    reg_pcm8.format          = SynSampleFormat::Pcm8;
    reg_pcm8.sample_rate_hz  = 16000u;
    reg_pcm8.aram_addr       = 0x00300000u;

    expect_true(synth.register_wavetable_region(reg_adpcm), "register ADPCM wavetable region");
    expect_true(synth.register_wavetable_region(reg_pcm16), "register PCM16 wavetable region");
    expect_true(synth.register_wavetable_region(reg_pcm8), "register PCM8 wavetable region");
    expect_true(synth.syn_get_wavetable_data(10u) != nullptr && synth.syn_get_wavetable_data(999u) == nullptr,
                "__SYNGetWavetableData returns matching region or nullptr");

    // 3. Wavetable voice start + pitch cents (+1200 cents = 2.0x, -1200 cents = 0.5x)
    expect_true(synth.start_voice(0u, 0u, 72u, 110u, 10u), "start voice 0 one octave above root");
    expect_true(std::fabs(synth.syn_get_relative_pitch(0u) - 2.0f) < 1e-4f, "+1200 cents yields 2.0x pitch ratio");
    expect_true(synth.voice(0u).src_ratio_16_16 == 0x00020000u, "2.0x pitch at 32kHz yields 0x00020000 16.16 SRC");
    expect_true(synth.voice(0u).sample_format == SynSampleFormat::Adpcm && synth.voice(0u).loop_enabled, "voice 0 bound to ADPCM loop");

    // 4. AXARTCents modulation
    synth.ax_art_apply_cents(0u, -1200);
    expect_true(std::fabs(synth.syn_get_relative_pitch(0u) - 1.0f) < 1e-4f, "AXARTCents -1200 cancels +1200 back to 1.0x");
    expect_true(std::fabs(VjLiftSdkAxProfSynthDeep::ax_art_cents_to_ratio(1200) - 2.0f) < 1e-4f, "ax_art_cents_to_ratio(1200)==2.0");
    expect_true(std::fabs(VjLiftSdkAxProfSynthDeep::ax_art_cents_to_ratio(-1200) - 0.5f) < 1e-4f, "ax_art_cents_to_ratio(-1200)==0.5");

    // 5. PCM16 (48kHz -> 1.5x base SRC) & PCM8 (16kHz -> 0.5x base SRC)
    expect_true(synth.start_voice(1u, 1u, 60u, 100u, 20u), "start PCM16 voice 1");
    expect_true(synth.voice(1u).sample_format == SynSampleFormat::Pcm16, "voice 1 uses PCM16");
    expect_true(synth.voice(1u).pitch_ratio > 1.5f, "48kHz + 50 fine cents produces pitch_ratio > 1.5");

    expect_true(synth.start_voice(2u, 2u, 69u, 90u, 30u), "start PCM8 voice 2 at root");
    expect_true(synth.voice(2u).sample_format == SynSampleFormat::Pcm8, "voice 2 uses PCM8");
    expect_true(synth.voice(2u).src_ratio_16_16 == 0x00008000u, "16kHz at 1.0x rel pitch yields 0x00008000 SRC");

    // 6. LFO setup, delay frames, and sinusoidal pitch modulation
    synth.syn_setup_lfo(0u, 4.0f, 100.0f, 2u); // 4 Hz, +-100 cents, 2-frame delay
    expect_true(std::fabs(synth.syn_run_lfo(0u, 0.0625f)) < 1e-6f, "LFO frame 0 suppressed during delay");
    expect_true(std::fabs(synth.syn_run_lfo(0u, 0.0625f)) < 1e-6f, "LFO frame 1 suppressed during delay");
    const float lfo_peak = synth.syn_run_lfo(0u, 0.0625f); // quarter cycle of 4 Hz -> sin(pi/2)=+1.0 -> +100 cents
    expect_true(std::fabs(lfo_peak - 100.0f) < 0.5f, "LFO quarter cycle reaches +100 cents peak");
    expect_true(synth.syn_get_relative_pitch(0u) > 1.05f, "LFO peak shifts relative pitch upward");

    // 7. Voice release & service lifecycle
    expect_true(synth.active_voice_count() == 3u, "3 voices active before release");
    synth.syn_set_voice_to_release(2u, 0.5f);
    expect_true(synth.voice(2u).phase == SynVoicePhase::Release, "voice 2 enters Release phase");
    expect_true(synth.syn_service_voice(2u, 0.016f), "voice 2 still active after first release step");
    expect_true(!synth.syn_service_voice(2u, 0.016f), "voice 2 completes release and clears");
    expect_true(!synth.voice(2u).allocated && synth.active_voice_count() == 2u, "cleared voice reduces active count to 2");

    // 8. 4ch DPL2 Reverb lifecycle (Init, Modify, Settings, Callback, Shutdown)
    AxReverbHi4ChParams rev_p{};
    rev_p.coloration = 0.6f;
    rev_p.mix        = 0.5f;
    rev_p.time_sec   = 2.0f;
    rev_p.damping    = 0.3f;
    rev_p.pre_delay  = 0.02f;
    rev_p.crosstalk  = 0.2f;
    expect_true(!synth.reverb_hi_modify_dpl2(rev_p), "ReverbHIModifyDpl2 fails before init");
    expect_true(synth.axfx_reverb_hi_init_dpl2(rev_p), "AXFXReverbHiInitDpl2 succeeds");
    expect_true(synth.reverb_state().initialized, "4ch reverb marked initialized");

    std::array<float, 4> quad{0.8f, 0.0f, 0.4f, 0.0f};
    synth.axfx_reverb_hi_callback_dpl2(quad);
    expect_true(synth.reverb_state().callbacks_run == 1ull, "4ch reverb callback count incremented");
    expect_true(quad[1] > 0.0f && quad[3] > 0.0f, "DPL2 crosstalk bleeds FL->FR and SL->SR");

    rev_p.mix = 0.8f;
    expect_true(synth.axfx_reverb_hi_settings_dpl2(rev_p) && std::fabs(synth.reverb_state().params.mix - 0.8f) < 1e-5f,
                "AXFXReverbHiSettingsDpl2 updates mix cleanly");
    synth.axfx_reverb_hi_shutdown_dpl2();
    expect_true(!synth.reverb_state().initialized, "AXFXReverbHiShutdownDpl2 shuts down cleanly");

    // 9. AXProf & DSP debug printf
    synth.record_profile_frame(1000ull, 1400ull, 1100ull, 1350ull);
    expect_true(synth.ax_get_current_profile().active_voice_count == 2u && synth.ax_get_current_profile().profile_index == 1u,
                "__AXGetCurrentProfile reflects active voices and frame index");
    synth.dsp_debug_log("SYN", 0x1234ABCDu);
    expect_true(synth.dsp_debug_count() == 1ull && synth.last_dsp_debug_line() == "DSP_DBG[SYN]=0x1234ABCD",
                "__DSP_debug_printf formats safe trace line");

    // 10. Registry integration & dispatch safety
    MockAxRegistry mock_reg;
    expect_true(synth.register_into(mock_reg, true) == 24u, "register_into registers all 24 verified audio SDK handlers");
    int32_t rc = -1;
    expect_true(synth.dispatch(kAddrAxGetCurrentProfile, 0u, 0u, rc) == DispatchRegisterStatus::Ok && rc == 1,
                "dispatch __AXGetCurrentProfile succeeds");
    expect_true(synth.dispatch(kAddrSynSetupLfo + 2u, 0u, 0u, rc) == DispatchRegisterStatus::UnalignedAddress,
                "dispatch rejects unaligned address");
    expect_true(synth.dispatch(kAddrSynSetupLfo + 4u, 0u, 0u, rc) == DispatchRegisterStatus::NonEntryHookRejected,
                "dispatch rejects mid-function non-entry address");

    std::cout << "work22 test_lift_sdk_ax_prof_synth_deep: "
              << g_checks_passed << " passed, " << g_checks_failed << " failed.\n";
    return g_checks_failed == 0 ? 0 : 1;
}

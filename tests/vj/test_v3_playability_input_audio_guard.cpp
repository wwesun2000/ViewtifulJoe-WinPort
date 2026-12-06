#include "runtime/vj_v3_playability_input_audio_guard.hpp"

#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <vector>

namespace {

int g_vj_v3_guard_failures = 0;

void vj_v3_expect(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "[FAIL] " << msg << "\n";
        ++g_vj_v3_guard_failures;
    }
}

void test_dodge_axis_separation_and_nan_safety() {
    vj::runtime::VjV3DodgeAxisFilter filter{};

    // Inside radial deadzone -> zero output
    const auto dz = filter.filter_raw_i16(2000, -2500);
    vj_v3_expect(dz.inside_deadzone && dz.stick_x == 0 && dz.stick_y == 0 &&
                 dz.dodge_intent == vj::runtime::VjV3DodgeIntent::None,
        "Small thumbstick jitter must remain inside deadzone");

    // VJ01/06 high attack dodge (mostly DOWN with slight horizontal drift) -> X snapped to 0
    const auto down_dodge = filter.filter_raw_i16(6500, -30000);
    vj_v3_expect(down_dodge.dodge_intent == vj::runtime::VjV3DodgeIntent::DodgeHighDown &&
                 down_dodge.horizontal_suppressed_for_dodge &&
                 down_dodge.stick_x == 0 && down_dodge.stick_y < -90,
        "Downward dodge with minor horizontal drift must snap stick_x to 0");

    // VJ02/06 low attack dodge (mostly UP with slight horizontal drift) -> X snapped to 0
    const auto up_dodge = filter.filter_raw_i16(-5000, 31000);
    vj_v3_expect(up_dodge.dodge_intent == vj::runtime::VjV3DodgeIntent::DodgeLowUp &&
                 up_dodge.horizontal_suppressed_for_dodge &&
                 up_dodge.stick_x == 0 && up_dodge.stick_y > 90,
        "Upward dodge with minor horizontal drift must snap stick_x to 0");

    // Horizontal run with slight vertical wobble -> Y snapped to 0 (no accidental dodge/jump)
    const auto run_right = filter.filter_raw_i16(30000, 4500);
    vj_v3_expect(run_right.vertical_suppressed_for_run && run_right.stick_y == 0 && run_right.stick_x > 90,
        "Horizontal run with minor vertical wobble must snap stick_y to 0");

    // NaN / Inf input safety
    const float nan_v = std::numeric_limits<float>::quiet_NaN();
    const float inf_v = std::numeric_limits<float>::infinity();
    const auto nan_out = filter.filter_normalized(nan_v, inf_v);
    vj_v3_expect(nan_out.inside_deadzone && nan_out.stick_x == 0 && nan_out.stick_y == 0,
        "NaN/Inf stick inputs must sanitize cleanly to zero");
}

void test_vfx_trigger_hysteresis_and_keyboard_override() {
    vj::runtime::VjV3VfxTriggerCurve curve{};

    // Below deadzone -> 0, not engaged
    const auto off = curve.evaluate(10u, 10u);
    vj_v3_expect(off.shaped_left_l == 0u && !off.slow_l_digital && !off.mach_r_digital,
        "Triggers below deadzone must output 0 and remain disengaged");

    // Cross engage threshold -> Slow L engages
    const auto on = curve.evaluate(210u, 0u);
    vj_v3_expect(on.slow_l_digital && !on.mach_r_digital,
        "Slow L must engage once shaped trigger crosses engage_threshold");

    // Drop into hysteresis band (between release=110 and engage=160) -> MUST stay engaged without flicker
    const auto mid = curve.evaluate(165u, 0u);
    vj_v3_expect(mid.slow_l_digital && mid.hysteresis_held_l,
        "Slow L must remain held inside hysteresis band to prevent VFX flicker");

    // Drop below release threshold -> cleanly disengages
    const auto rel = curve.evaluate(90u, 0u);
    vj_v3_expect(!rel.slow_l_digital,
        "Slow L must disengage below release_threshold");

    // Keyboard digital override -> instant 255 and engaged
    const auto kb = curve.evaluate(0u, 0u, false, true);
    vj_v3_expect(kb.shaped_right_r == 255u && kb.mach_r_digital && !kb.slow_l_digital,
        "Keyboard Mach Speed override must output 255 and engage digital flag");
}

void test_audio_soft_limiter_and_128_sample_underrun_ramp() {
    vj::runtime::VjV3AudioSoftLimiter limiter{};

    // Below -1.5 dBFS (0.5f) must remain strictly linear
    bool limited = true;
    const float linear_out = limiter.soft_limit_sample(0.5f, &limited, nullptr);
    vj_v3_expect(!limited && std::fabs(linear_out - 0.5f) < 1e-6f,
        "Samples below -1.5 dBFS must pass linearly untouched");

    // Hot 64-voice mix peak (+6 dB = 2.0f) must soft-limit below ceiling without hard clipping
    const float hot_out = limiter.soft_limit_sample(2.0f, &limited, nullptr);
    vj_v3_expect(limited && hot_out > vj::runtime::kVjV3SoftKneeThresholdLinear && hot_out < 0.996f,
        "Hot mix peaks must soft-limit smoothly between -1.5 dBFS and ceiling");

    // NaN / Inf sanitization
    bool sanitized = false;
    const float bad = limiter.soft_limit_sample(std::numeric_limits<float>::quiet_NaN(), nullptr, &sanitized);
    vj_v3_expect(sanitized && bad == 0.0f, "NaN audio sample must sanitize to 0.0f");

    // Process stereo float subframe, trigger 128-sample underrun ramp-down, then verify ramp-up on recovery
    std::array<float, 160u * 2u> buf{};
    for (size_t i = 0u; i < 160u; ++i) {
        buf[i * 2u] = 0.80f;
        buf[i * 2u + 1u] = -0.80f;
    }
    limiter.process_stereo_float(buf.data(), 160u);

    std::array<float, 160u * 2u> fade_out{};
    limiter.generate_underrun_fade_out_float(fade_out.data(), 160u);
    vj_v3_expect(limiter.is_recovery_ramp_armed(), "Underrun fade-out must arm 128-sample recovery ramp-up");
    vj_v3_expect(fade_out[0] > 0.70f && std::fabs(fade_out[127u * 2u]) < 1e-5f &&
                 std::fabs(fade_out[159u * 2u]) < 1e-5f,
        "Underrun fade-out must ramp smoothly to 0.0 over 128 stereo samples");

    // Recovery subframe starts near 0 and ramps cleanly up to 0.80f by sample 128
    std::array<float, 160u * 2u> recovery{};
    for (size_t i = 0u; i < 160u; ++i) {
        recovery[i * 2u] = 0.80f;
        recovery[i * 2u + 1u] = 0.80f;
    }
    limiter.process_stereo_float(recovery.data(), 160u);
    vj_v3_expect(recovery[0] < 0.02f && std::fabs(recovery[128u * 2u] - 0.80f) < 1e-4f,
        "Recovery subframe must ramp smoothly from 0 to unity over 128 samples");
    vj_v3_expect(!limiter.is_recovery_ramp_armed(), "Recovery ramp must disarm after 128 samples");
}

void test_coordinator_default_shadow_mode_and_active_optin() {
    vj::runtime::VjV3PlayabilityInputAudioGuard shadow_guard{};
    vj_v3_expect(shadow_guard.is_shadow_mode(), "Guard must default to Read-Only Shadow Mode");

    std::array<int16_t, 160u * 2u> pcm{};
    pcm.fill(32000); // Above -1.5 dBFS (~27570)
    const auto shadow_snap = shadow_guard.process_frame(
        0, -30000, 220u, 0u, false, false, pcm.data(), 160u, false
    );
    vj_v3_expect(shadow_snap.shadow_mode_active && pcm[0] == 32000,
        "Shadow Mode MUST NOT mutate caller PCM buffer");
    vj_v3_expect(shadow_snap.audio_stats.samples_soft_limited > 0ull,
        "Shadow Mode must still record soft-limiting telemetry");

    vj::runtime::VjV3GuardConfig active_cfg{};
    active_cfg.shadow_observation_only = false;
    vj::runtime::VjV3PlayabilityInputAudioGuard active_guard(active_cfg);
    const auto active_snap = active_guard.process_frame(
        0, -30000, 220u, 0u, false, false, pcm.data(), 160u, false
    );
    vj_v3_expect(!active_snap.shadow_mode_active && pcm[0] < 32000 && pcm[0] > 27500,
        "Active opt-in mode must soft-limit hot int16 PCM in-place");
}

} // namespace

int main() {
    test_dodge_axis_separation_and_nan_safety();
    test_vfx_trigger_hysteresis_and_keyboard_override();
    test_audio_soft_limiter_and_128_sample_underrun_ramp();
    test_coordinator_default_shadow_mode_and_active_optin();

    if (g_vj_v3_guard_failures != 0) {
        std::cerr << "VjV3PlayabilityInputAudioGuard tests FAILED: " << g_vj_v3_guard_failures << " failure(s).\n";
        return 1;
    }
    std::cout << "VjV3PlayabilityInputAudioGuard tests PASSED (all assertions green).\n";
    return 0;
}

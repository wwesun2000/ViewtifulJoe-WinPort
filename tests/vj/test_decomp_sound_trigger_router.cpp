#include "../../src/decompiled/vj_decomp_sound_trigger_router.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check((expr), #expr)

} // namespace

int main() {
    using namespace vj::decompiled;

    VjDecompSoundTriggerRouter router(3u);

    // 1. Simultaneous cue priority & per-frame deduplication
    VJ_CHECK(router.submit_cue(SndTrigCue::MenuConfirm));
    VJ_CHECK(!router.submit_cue(SndTrigCue::MenuConfirm)); // duplicate in same frame rejected
    VJ_CHECK(router.submit_cue(SndTrigCue::DodgeSkull));
    VJ_CHECK(router.submit_cue(SndTrigCue::Henshin));
    VJ_CHECK(router.submit_cue(SndTrigCue::BossStun));

    auto f0 = router.flush_frame();
    VJ_CHECK(f0.size() == 3u); // capped at max_cues_per_frame=3
    VJ_CHECK(f0[0].cue == SndTrigCue::Henshin);
    VJ_CHECK(f0[0].bus == SndTrigBus::Voice);
    VJ_CHECK(f0[1].cue == SndTrigCue::BossStun);
    VJ_CHECK(f0[2].cue == SndTrigCue::DodgeSkull);
    VJ_CHECK(router.stats().deduped_same_frame == 1ull);
    VJ_CHECK(router.stats().dropped_voice_cap == 1ull);

    // 2. Cooldown deduplication across frames
    VJ_CHECK(!router.submit_cue(SndTrigCue::Henshin)); // cooldown=8, only 1 frame elapsed
    VJ_CHECK(router.stats().suppressed_cooldown == 1ull);

    // Advance 7 more frames so Henshin cooldown expires
    for (int i = 0; i < 7; ++i) {
        (void)router.flush_frame();
    }
    VJ_CHECK(router.submit_cue(SndTrigCue::Henshin));

    // 3. Slow-motion voice pitch vs UI unpitched routing
    router.set_vfx_pitch_mode(SndTrigVfxPitchMode::Slow);
    VJ_CHECK(router.submit_cue(SndTrigCue::CalloutViewtiful));
    VJ_CHECK(router.submit_cue(SndTrigCue::MenuConfirm));

    auto f_slow = router.flush_frame();
    VJ_CHECK(f_slow.size() == 3u);
    VJ_CHECK(f_slow[0].cue == SndTrigCue::Henshin);
    VJ_CHECK(std::fabs(f_slow[0].pitch_ratio - 0.68f) < 1e-4f);
    VJ_CHECK(std::fabs(f_slow[0].bgm_pitch - 0.72f) < 1e-4f);
    VJ_CHECK(f_slow[0].bgm_lpf_hz < 3000.0f);

    VJ_CHECK(f_slow[1].cue == SndTrigCue::CalloutViewtiful);
    VJ_CHECK(std::fabs(f_slow[1].pitch_ratio - 0.68f) < 1e-4f);

    VJ_CHECK(f_slow[2].cue == SndTrigCue::MenuConfirm);
    VJ_CHECK(f_slow[2].bus == SndTrigBus::Ui);
    VJ_CHECK(std::fabs(f_slow[2].pitch_ratio - 1.0f) < 1e-4f);

    // 4. Mach Speed pitch routing
    router.set_vfx_pitch_mode(SndTrigVfxPitchMode::MachSpeed);
    VJ_CHECK(router.submit_cue(SndTrigCue::MachIgnite));
    VJ_CHECK(router.submit_cue(SndTrigCue::ZoomStrike));
    auto f_mach = router.flush_frame();
    VJ_CHECK(f_mach.size() == 2u);
    VJ_CHECK(f_mach[0].cue == SndTrigCue::ZoomStrike);
    VJ_CHECK(std::fabs(f_mach[0].pitch_ratio - 1.25f) < 1e-4f);
    VJ_CHECK(std::fabs(f_mach[0].bgm_pitch - 1.18f) < 1e-4f);

    VJ_CHECK(VjDecompSoundTriggerRouter::cue_to_string(SndTrigCue::CalloutViewtiful) == "CalloutViewtiful");
    router.reset();
    VJ_CHECK(router.current_frame() == 0ull);

    std::cout << "VjDecompSoundTriggerRouter tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}

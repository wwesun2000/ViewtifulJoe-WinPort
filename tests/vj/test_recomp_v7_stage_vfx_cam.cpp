#include "../../src/decompiled/vj_recomp_v7_stage_vfx_cam.hpp"

#include <cassert>
#include <cmath>
#include <iostream>

int main() {
    using namespace vj::decompiled;

    VjV7StageVfxCamState st{};
    const float dt = 1.0f / 60.0f;

    // 1. Cutscene skip -> VJ01/06 -> VJ02/06 -> Free Practice -> Forest Live
    assert(vj_v7_dispatch_slice4_va(kVjV7AddrTitleHandler, st, kVjV7PadZ, dt));
    assert(st.tutorial_stage == VjV7TutorialStage::Vj01DodgeDown);

    for (int i = 0; i < 160; ++i) {
        vj_v7_recomp_tutorial_fsm_tick(st, kVjV7PadDown, dt);
        vj_v7_recomp_camera_fovy_tick(st, kVjV7PadDown, dt);
    }
    assert(st.tutorial_stage == VjV7TutorialStage::Vj02DodgeUp);
    assert(std::fabs(st.camera_fovy_deg - 30.0f) < 1e-4f);

    for (int i = 0; i < 160; ++i) {
        vj_v7_recomp_tutorial_fsm_tick(st, kVjV7PadUp, dt);
    }
    assert(st.tutorial_stage == VjV7TutorialStage::FreePracticeRoom);
    assert(st.g_sys_vfx_bitmask == kVjV7MaskFreePractice);

    vj_v7_recomp_tutorial_fsm_tick(st, kVjV7PadZ, dt);
    assert(st.tutorial_stage == VjV7TutorialStage::ForestLiveCombat);
    assert(st.g_sys_vfx_bitmask == kVjV7MaskForestLive);

    for (int i = 0; i < 60; ++i) {
        assert(vj_v7_dispatch_slice4_va(kVjV7AddrCameraFovyUpdate, st, 0u, dt));
    }
    assert(std::fabs(st.camera_fovy_deg - 50.0f) < 1e-4f);

    // 2. V-Watch unlock gate: VFX stays locked until vwatch_unlocked == true
    assert(vj_v7_dispatch_slice4_va(kVjV7AddrVfxDispatch0, st, kVjV7PadL, dt));
    assert((st.g_sys_vfx_bitmask & kVjV7BitVfxSlow) == 0u);

    // 3. Unlock V-Watch -> Slow+Zoom drains gauge -> overheat -> recovery
    st.vwatch_unlocked = true;
    for (int i = 0; i < 200; ++i) {
        assert(vj_v7_dispatch_slice4_va(kVjV7AddrVfxDispatch1, st, static_cast<uint16_t>(kVjV7PadL | kVjV7PadZ), dt));
        if (st.vfx_overheated) break;
    }
    assert(st.vfx_overheated);
    assert((st.g_sys_vfx_bitmask & 0x7u) == 0u);

    for (int i = 0; i < 150; ++i) {
        assert(vj_v7_dispatch_slice4_va(kVjV7AddrVfxDispatch2, st, 0u, dt));
    }
    assert(!st.vfx_overheated);
    assert(st.vfx_gauge >= 50.0f);

    // Unknown VA returns false
    assert(!vj_v7_dispatch_slice4_va(0x80000000u, st, 0u, dt));

    std::cout << "[PASS] test_recomp_v7_stage_vfx_cam\n";
    return 0;
}

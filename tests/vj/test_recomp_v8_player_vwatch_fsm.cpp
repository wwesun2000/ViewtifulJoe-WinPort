#include "../../src/decompiled/vj_recomp_v8_player_vwatch_fsm.hpp"

#include <cassert>
#include <iostream>

int main() {
    using namespace vj::decompiled;

    VjV8PlayerVWatchState st{};

    // Ukemi recovery from knockback
    st.hitstun_knockback = true;
    st.grounded = false;
    assert(vj_v8_dispatch_slice8_va(kVjV8PwfAddrVfxDispatch1, st, kVjV8PwfPadA, 1.0f / 60.0f));
    assert(st.current_move == VjV8PlayerMove::Ukemi);
    assert(!st.hitstun_knockback && st.grounded);

    // Air Red Hot Kick
    st.grounded = false;
    assert(vj_v8_dispatch_slice8_va(kVjV8PwfAddrVfxDispatch1, st, kVjV8PwfPadX | kVjV8PwfPadDown, 1.0f / 60.0f));
    assert(st.current_move == VjV8PlayerMove::RedHotKick);

    // Ground Sliding
    st.grounded = true;
    assert(vj_v8_dispatch_slice8_va(kVjV8PwfAddrVfxDispatch1, st, kVjV8PwfPadX | kVjV8PwfPadDown, 1.0f / 60.0f));
    assert(st.current_move == VjV8PlayerMove::Sliding);

    // Mach Speed flame ignition after 5 consecutive hits
    for (int i = 0; i < 5; ++i) {
        assert(vj_v8_dispatch_slice8_va(kVjV8PwfAddrVfxDispatch0, st, kVjV8PwfPadR, 0.1f));
        assert(vj_v8_dispatch_slice8_va(kVjV8PwfAddrVfxDispatch1, st, kVjV8PwfPadB, 0.1f));
        assert(vj_v8_dispatch_slice8_va(kVjV8PwfAddrVfxDispatch2, st, kVjV8PwfPadR, 0.1f));
    }
    assert(st.mach_flame_ignited);
    assert(st.last_damage_multiplier > 1.3f);

    // Zoom-In spin attack multiplier
    assert(vj_v8_dispatch_slice8_va(kVjV8PwfAddrVfxDispatch0, st, kVjV8PwfPadZ, 0.1f));
    assert(vj_v8_dispatch_slice8_va(kVjV8PwfAddrVfxDispatch1, st, kVjV8PwfPadX, 0.1f));
    assert(vj_v8_dispatch_slice8_va(kVjV8PwfAddrVfxDispatch2, st, kVjV8PwfPadZ, 0.1f));
    assert(st.current_move == VjV8PlayerMove::ZoomSpin);
    assert(st.last_damage_multiplier >= 2.0f);

    // Drain to overheat and verify recovery
    for (int i = 0; i < 100 && !st.overheated; ++i) {
        assert(vj_v8_dispatch_slice8_va(kVjV8PwfAddrVfxDispatch0, st, kVjV8PwfPadL | kVjV8PwfPadR | kVjV8PwfPadZ, 0.2f));
    }
    assert(st.overheated);
    assert(st.g_sys_vfx_bitmask == 0u);
    for (int i = 0; i < 25; ++i) {
        assert(vj_v8_dispatch_slice8_va(kVjV8PwfAddrVfxDispatch0, st, 0u, 0.2f));
    }
    assert(!st.overheated);
    assert(st.vfx_gauge >= 50.0f);

    std::cout << "[PASS] test_recomp_v8_player_vwatch_fsm (all checks OK)\n";
    return 0;
}

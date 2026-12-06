#include "../../src/runtime/vj_v11_h4m_av_pacer.hpp"

#include <cassert>
#include <iostream>

namespace {

void test_single_present_dedup_and_av_sync_policy() {
    vj::VjV11H4mAvPacer pacer;

    // Normal in-sync tick on VI field 1
    const auto d1 = pacer.evaluate_tick(1ull, 33367ull, 35000ull);
    assert(d1.action == vj::VjV11AvAction::DecodeAndPresent);
    assert(d1.present_permitted);

    // Duplicate Present attempt in the same VI field (e.g. GXCopyDisp after H4M) is blocked!
    assert(!pacer.try_claim_present_for_vi_field(1ull));
    assert(pacer.stats().duplicate_presents_blocked == 1ull);

    // Video ahead of audio by 25ms -> RepeatLastFrame
    const auto d2 = pacer.evaluate_tick(2ull, 100000ull, 75000ull);
    assert(d2.action == vj::VjV11AvAction::RepeatLastFrame);
    assert(d2.present_permitted);

    // Video behind audio by 120ms -> DropAndCatchUp bounded to max_drop_per_tick (2)
    const auto d3 = pacer.evaluate_tick(3ull, 100000ull, 220000ull);
    assert(d3.action == vj::VjV11AvAction::DropAndCatchUp);
    assert(d3.frames_to_drop == 2u);
    assert(d3.present_permitted);
    assert(pacer.stats().frames_dropped == 2ull);

    // Minimize, resize and failed GPU presentation must leave the field eligible for a retry.
    assert(pacer.can_present_for_vi_field(4ull));
    assert(pacer.can_present_for_vi_field(4ull));
    pacer.record_present_for_vi_field(4ull);
    assert(!pacer.can_present_for_vi_field(4ull));
    pacer.reset();
    assert(pacer.try_claim_present_for_vi_field(UINT64_MAX));
    const auto drift = pacer.evaluate_tick(0u, UINT64_MAX, 0u);
    assert(drift.action == vj::VjV11AvAction::RepeatLastFrame);
    assert(drift.av_drift_usec == INT64_MIN);
}

} // namespace

int main() {
    test_single_present_dedup_and_av_sync_policy();
    std::cout << "[PASS] test_v11_h4m_av_pacer (all suites passed)\n";
    return 0;
}

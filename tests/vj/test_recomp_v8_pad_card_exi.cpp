#include "../../src/decompiled/vj_recomp_v8_pad_card_exi.hpp"

#include <array>
#include <cassert>
#include <cmath>
#include <iostream>

int main() {
    using namespace vj::decompiled;

    VjV8PadCardExiState st{};
    VjV8PadRawInput raw{};

    // Deadzone suppresses small stick drift; trigger_l >= 110 asserts L bit
    raw.stick_x = 12;
    raw.stick_y = -127;
    raw.trigger_l = 180u;
    vj_v8_pad_set_rumble(st, 0.8f);
    assert(vj_v8_dispatch_slice9_va(kVjV8PadAddrPollProcess, st, raw, 0.1f));
    assert(st.port0.norm_stick_x == 0.0f);
    assert(std::fabs(st.port0.norm_stick_y + 1.0f) < 1e-4f);
    assert((st.port0.held & kVjV8PadBitL) != 0u);
    assert((st.port0.trig & kVjV8PadBitL) != 0u);
    assert(st.port0.rumble_intensity < 0.8f);

    // Release detection
    raw.trigger_l = 0u;
    assert(vj_v8_dispatch_slice9_va(kVjV8PadAddrPollProcess, st, raw, 0.5f));
    assert((st.port0.release & kVjV8PadBitL) != 0u);
    assert(st.port0.rumble_intensity == 0.0f);

    // CARD mount + checksum verification (Slot A valid, Slot B corrupt)
    const std::array<uint8_t, 8> save_hdr{0x47u, 0x56u, 0x46u, 0x4Au, 0x30u, 0x38u, 0x01u, 0x02u};
    const uint32_t good_crc = vj_v8_card_compute_checksum(save_hdr.data(), save_hdr.size());
    vj_v8_card_insert_and_mount(st, 0u, save_hdr.data(), save_hdr.size(), good_crc);
    vj_v8_card_insert_and_mount(st, 1u, save_hdr.data(), save_hdr.size(), good_crc ^ 1u);
    for (int i = 0; i < 4; ++i) {
        assert(vj_v8_dispatch_slice9_va(kVjV8CardAddrWorkPtr, st, raw, 1.0f / 60.0f));
    }
    assert(st.card_slots[0].status == VjV8CardMountStatus::Ready);
    assert(st.card_slots[1].status == VjV8CardMountStatus::BrokenChecksum);

    std::cout << "[PASS] test_recomp_v8_pad_card_exi (all checks OK)\n";
    return 0;
}

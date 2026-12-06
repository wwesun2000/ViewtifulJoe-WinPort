#include "vj_recomp_v8_pad_card_exi.hpp"

#include <algorithm>
#include <cmath>

namespace vj::decompiled {

namespace {
float normalize_stick_axis(int8_t raw_axis) noexcept {
    const int32_t v = static_cast<int32_t>(raw_axis);
    const int32_t mag = (v < 0) ? -v : v;
    if (mag <= static_cast<int32_t>(kVjV8PadStickDeadzone)) {
        return 0.0f;
    }
    const float span = 127.0f - static_cast<float>(kVjV8PadStickDeadzone);
    const float scaled = (static_cast<float>(mag) - static_cast<float>(kVjV8PadStickDeadzone)) / span;
    const float clamped = std::clamp(scaled, 0.0f, 1.0f);
    return (v < 0) ? -clamped : clamped;
}
} // namespace

uint32_t vj_v8_card_compute_checksum(const uint8_t* data, size_t len) noexcept {
    uint32_t sum = 0x564A3038u;
    if (data == nullptr) {
        return sum;
    }
    for (size_t i = 0u; i < len; ++i) {
        sum = ((sum << 5u) + sum) ^ static_cast<uint32_t>(data[i]);
    }
    return sum;
}

void vj_v8_pad_set_rumble(VjV8PadCardExiState& state, float intensity) noexcept {
    state.port0.rumble_intensity = std::clamp(intensity, 0.0f, 1.0f);
}

void vj_v8_card_insert_and_mount(
    VjV8PadCardExiState& state,
    uint8_t slot_idx,
    const uint8_t* payload,
    size_t len,
    uint32_t expected_checksum
) noexcept {
    if (slot_idx >= 2u) {
        return;
    }
    auto& slot = state.card_slots[slot_idx];
    slot.slot_index = slot_idx;
    slot.inserted = true;
    slot.mount_ticks = 0u;
    slot.last_checksum = vj_v8_card_compute_checksum(payload, len);
    slot.status = (slot.last_checksum == expected_checksum)
        ? VjV8CardMountStatus::Mounting
        : VjV8CardMountStatus::BrokenChecksum;
}

void vj_v8_recomp_pad_poll_tick(VjV8PadCardExiState& state, const VjV8PadRawInput& raw, float dt_sec) noexcept {
    uint32_t current = static_cast<uint32_t>(raw.buttons);
    if (raw.trigger_l >= kVjV8PadTriggerThreshold) {
        current |= static_cast<uint32_t>(kVjV8PadBitL);
    }
    if (raw.trigger_r >= kVjV8PadTriggerThreshold) {
        current |= static_cast<uint32_t>(kVjV8PadBitR);
    }

    const uint32_t prev = state.port0.held;
    state.port0.held = current;
    state.port0.trig = current & (~prev);
    state.port0.release = prev & (~current);

    if (current != 0u && current == prev) {
        ++state.port0.hold_frames;
        state.port0.repeat = (state.port0.hold_frames >= 20u && (state.port0.hold_frames % 4u == 0u)) ? current : 0u;
    } else {
        state.port0.hold_frames = 0u;
        state.port0.repeat = state.port0.trig;
    }

    state.port0.norm_stick_x = normalize_stick_axis(raw.stick_x);
    state.port0.norm_stick_y = normalize_stick_axis(raw.stick_y);

    // Rumble motor exponential/linear decay
    const float dt = std::clamp(dt_sec, 0.0f, 0.25f);
    state.port0.rumble_intensity = std::max(0.0f, state.port0.rumble_intensity - (dt * 2.5f));

    // Standard GameCube B + X + START soft-reset chord
    constexpr uint32_t kSoftResetChord = 0x1600u;
    state.soft_reset_requested = ((current & kSoftResetChord) == kSoftResetChord);
}

void vj_v8_recomp_card_exi_tick(VjV8PadCardExiState& state, const VjV8PadRawInput& /*raw*/, float /*dt_sec*/) noexcept {
    for (auto& slot : state.card_slots) {
        if (!slot.inserted) {
            slot.status = VjV8CardMountStatus::NoCard;
            continue;
        }
        if (slot.status == VjV8CardMountStatus::Mounting) {
            ++slot.mount_ticks;
            if (slot.mount_ticks >= 3u) {
                slot.status = VjV8CardMountStatus::Ready;
            }
        }
    }
}

const std::array<VjV8RecompSlice9Entry, 3>& vj_v8_get_slice9_dispatch_table() noexcept {
    static constexpr std::array<VjV8RecompSlice9Entry, 3> kTable{{
        {kVjV8PadAddrPollProcess, "vj_v8_recomp_pad_poll_tick", &vj_v8_recomp_pad_poll_tick},
        {kVjV8CardAddrWorkPtr,    "vj_v8_recomp_card_exi_tick", &vj_v8_recomp_card_exi_tick},
        {kVjV8DiscAddrResetGate,  "vj_v8_recomp_pad_poll_tick", &vj_v8_recomp_pad_poll_tick}
    }};
    return kTable;
}

bool vj_v8_dispatch_slice9_va(uint32_t guest_va, VjV8PadCardExiState& state, const VjV8PadRawInput& raw, float dt_sec) noexcept {
    for (const auto& entry : vj_v8_get_slice9_dispatch_table()) {
        if (entry.verified_guest_va == guest_va && entry.handler != nullptr) {
            entry.handler(state, raw, dt_sec);
            return true;
        }
    }
    return false;
}

} // namespace vj::decompiled

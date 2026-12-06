#include "vj_si_pad_controller.hpp"

#include <algorithm>

namespace vj::runtime {

VjSiPadController::VjSiPadController() noexcept {
    reset();
}

void VjSiPadController::reset() noexcept {
    clamp_region_      = SiPadCtrlClampRegion{};
    repeat_cfg_        = SiPadCtrlRepeatConfig{};
    rumble_decay_step_ = 0.25f;
    total_polls_       = 0ull;
    for (auto& p : ports_) {
        p = InternalPort{};
    }
}

void VjSiPadController::set_rumble_decay_step(float decay_per_frame) noexcept {
    if (decay_per_frame <= 0.0f) {
        rumble_decay_step_ = 0.05f;
    } else if (decay_per_frame > 1.0f) {
        rumble_decay_step_ = 1.0f;
    } else {
        rumble_decay_step_ = decay_per_frame;
    }
}

int8_t VjSiPadController::clamp_signed_axis(int32_t delta) noexcept {
    if (delta < -128) return -128;
    if (delta > 127)  return 127;
    return static_cast<int8_t>(delta);
}

void VjSiPadController::write_be32(uint8_t* dst, uint32_t val) noexcept {
    dst[0] = static_cast<uint8_t>((val >> 24u) & 0xFFu);
    dst[1] = static_cast<uint8_t>((val >> 16u) & 0xFFu);
    dst[2] = static_cast<uint8_t>((val >> 8u) & 0xFFu);
    dst[3] = static_cast<uint8_t>(val & 0xFFu);
}

void VjSiPadController::clamp_stick_octagonal(
    int8_t& px,
    int8_t& py,
    int8_t max_axis,
    int8_t xy_diag,
    int8_t min_deadzone
) noexcept {
    int32_t x = static_cast<int32_t>(px);
    int32_t y = static_cast<int32_t>(py);

    const int32_t sign_x = (x >= 0) ? 1 : -1;
    const int32_t sign_y = (y >= 0) ? 1 : -1;
    if (x < 0) x = -x;
    if (y < 0) y = -y;

    const int32_t dz = static_cast<int32_t>(min_deadzone);
    x = (x <= dz) ? 0 : (x - dz);
    y = (y <= dz) ? 0 : (y - dz);

    if (x == 0 && y == 0) {
        px = 0;
        py = 0;
        return;
    }

    const int32_t m  = static_cast<int32_t>(max_axis);
    const int32_t xy = static_cast<int32_t>(xy_diag);
    if (m <= 0 || xy <= 0 || xy > m) {
        px = clamp_signed_axis(sign_x * x);
        py = clamp_signed_axis(sign_y * y);
        return;
    }

    const int32_t limit = m * xy;
    if (x >= y) {
        const int32_t d = xy * x + (m - xy) * y;
        if (d > limit) {
            x = (x * limit) / d;
            y = (y * limit) / d;
        }
    } else {
        const int32_t d = xy * y + (m - xy) * x;
        if (d > limit) {
            x = (x * limit) / d;
            y = (y * limit) / d;
        }
    }

    px = clamp_signed_axis(sign_x * x);
    py = clamp_signed_axis(sign_y * y);
}

uint8_t VjSiPadController::clamp_trigger_deadzone(
    uint8_t raw_value,
    uint8_t min_trigger,
    uint8_t max_trigger
) noexcept {
    if (raw_value <= min_trigger) {
        return 0u;
    }
    if (max_trigger <= min_trigger) {
        return 0u;
    }
    const uint8_t capped = (raw_value > max_trigger) ? max_trigger : raw_value;
    return static_cast<uint8_t>(capped - min_trigger);
}

SiPadCtrlStatus VjSiPadController::apply_pad_clamp(
    const SiPadCtrlStatus& raw,
    const SiPadCtrlClampRegion& region
) noexcept {
    SiPadCtrlStatus out = raw;
    if (out.err != SiPadCtrlError::None) {
        return out;
    }
    clamp_stick_octagonal(out.stick_x, out.stick_y, region.max_stick, region.xy_stick, region.min_stick);
    clamp_stick_octagonal(out.substick_x, out.substick_y, region.max_substick, region.xy_substick, region.min_substick);
    out.trigger_left  = clamp_trigger_deadzone(out.trigger_left, region.min_trigger, region.max_trigger);
    out.trigger_right = clamp_trigger_deadzone(out.trigger_right, region.min_trigger, region.max_trigger);
    return out;
}

std::array<uint8_t, kSiPadCtrlPadStatusBytes> VjSiPadController::serialize_status_be(
    const SiPadCtrlStatus& st
) noexcept {
    std::array<uint8_t, kSiPadCtrlPadStatusBytes> raw{};
    raw[0]  = static_cast<uint8_t>((st.buttons >> 8u) & 0xFFu);
    raw[1]  = static_cast<uint8_t>(st.buttons & 0xFFu);
    raw[2]  = static_cast<uint8_t>(st.stick_x);
    raw[3]  = static_cast<uint8_t>(st.stick_y);
    raw[4]  = static_cast<uint8_t>(st.substick_x);
    raw[5]  = static_cast<uint8_t>(st.substick_y);
    raw[6]  = st.trigger_left;
    raw[7]  = st.trigger_right;
    raw[8]  = st.analog_a;
    raw[9]  = st.analog_b;
    raw[10] = static_cast<uint8_t>(st.err);
    raw[11] = st.reserved;
    return raw;
}

bool VjSiPadController::connect_port(uint8_t port) noexcept {
    if (port >= kSiPadCtrlPortCount) {
        return false;
    }
    auto& p = ports_[port];
    p.connected = true;
    p.raw_status.err     = SiPadCtrlError::None;
    p.clamped_status.err = SiPadCtrlError::None;
    calibrate_origin(port);
    return true;
}

bool VjSiPadController::disconnect_port(uint8_t port) noexcept {
    if (port >= kSiPadCtrlPortCount) {
        return false;
    }
    auto& p = ports_[port];
    p.connected = false;
    p.raw_status     = SiPadCtrlStatus{};
    p.clamped_status = SiPadCtrlStatus{};
    p.edges          = SiPadCtrlEdgeState{};
    std::fill(p.hold_frames.begin(), p.hold_frames.end(), uint16_t{0u});
    p.motor       = SiPadCtrlMotorState{};
    p.motor_queue.clear();
    return true;
}

bool VjSiPadController::is_connected(uint8_t port) const noexcept {
    if (port >= kSiPadCtrlPortCount) {
        return false;
    }
    return ports_[port].connected;
}

bool VjSiPadController::set_raw_input(uint8_t port, const SiPadCtrlRawInput& input) noexcept {
    if (port >= kSiPadCtrlPortCount) {
        return false;
    }
    ports_[port].raw_input = input;
    return true;
}

bool VjSiPadController::calibrate_origin(uint8_t port) noexcept {
    if (port >= kSiPadCtrlPortCount) {
        return false;
    }
    auto& p = ports_[port];
    p.origin.stick_x    = p.raw_input.stick_x;
    p.origin.stick_y    = p.raw_input.stick_y;
    p.origin.substick_x = p.raw_input.substick_x;
    p.origin.substick_y = p.raw_input.substick_y;
    p.origin.trigger_l  = p.raw_input.trigger_l;
    p.origin.trigger_r  = p.raw_input.trigger_r;
    p.origin.calibrated = true;
    return true;
}

void VjSiPadController::calibrate_all_origins() noexcept {
    for (uint8_t i = 0u; i < kSiPadCtrlPortCount; ++i) {
        if (ports_[i].connected) {
            calibrate_origin(i);
        }
    }
}

bool VjSiPadController::poll_port(uint8_t port) noexcept {
    if (port >= kSiPadCtrlPortCount) {
        return false;
    }
    auto& p = ports_[port];
    if (!p.connected) {
        p.raw_status     = SiPadCtrlStatus{};
        p.clamped_status = SiPadCtrlStatus{};
        p.edges          = SiPadCtrlEdgeState{};
        std::fill(p.hold_frames.begin(), p.hold_frames.end(), uint16_t{0u});
        return false;
    }

    if (!p.origin.calibrated) {
        calibrate_origin(port);
    }

    SiPadCtrlStatus raw{};
    raw.buttons    = static_cast<uint16_t>(p.raw_input.buttons & 0x1F7Fu);
    raw.stick_x    = clamp_signed_axis(static_cast<int32_t>(p.raw_input.stick_x) - static_cast<int32_t>(p.origin.stick_x));
    raw.stick_y    = clamp_signed_axis(static_cast<int32_t>(p.raw_input.stick_y) - static_cast<int32_t>(p.origin.stick_y));
    raw.substick_x = clamp_signed_axis(static_cast<int32_t>(p.raw_input.substick_x) - static_cast<int32_t>(p.origin.substick_x));
    raw.substick_y = clamp_signed_axis(static_cast<int32_t>(p.raw_input.substick_y) - static_cast<int32_t>(p.origin.substick_y));
    raw.trigger_left  = (p.raw_input.trigger_l > p.origin.trigger_l)
                            ? static_cast<uint8_t>(p.raw_input.trigger_l - p.origin.trigger_l)
                            : uint8_t{0u};
    raw.trigger_right = (p.raw_input.trigger_r > p.origin.trigger_r)
                            ? static_cast<uint8_t>(p.raw_input.trigger_r - p.origin.trigger_r)
                            : uint8_t{0u};
    raw.analog_a = p.raw_input.analog_a;
    raw.analog_b = p.raw_input.analog_b;
    raw.err      = SiPadCtrlError::None;

    p.raw_status     = raw;
    p.clamped_status = apply_pad_clamp(raw, clamp_region_);

    // Update button edge state machine (held / trig / release / repeat)
    const uint32_t prev_held = p.edges.held;
    const uint32_t curr_held = static_cast<uint32_t>(p.clamped_status.buttons);
    const uint32_t trig      = curr_held & ~prev_held;
    const uint32_t release   = prev_held & ~curr_held;
    uint32_t       repeat    = 0u;

    const uint16_t delay  = (repeat_cfg_.initial_delay_frames == 0u) ? uint16_t{1u} : repeat_cfg_.initial_delay_frames;
    const uint16_t period = (repeat_cfg_.repeat_period_frames == 0u) ? uint16_t{1u} : repeat_cfg_.repeat_period_frames;

    for (uint32_t bit = 0u; bit < 16u; ++bit) {
        const uint32_t mask = (uint32_t{1u} << bit);
        if ((curr_held & mask) != 0u) {
            if ((trig & mask) != 0u) {
                p.hold_frames[bit] = 1u;
                repeat |= mask; // Initial press fires repeat alongside trig
            } else {
                if (p.hold_frames[bit] < 65535u) {
                    ++p.hold_frames[bit];
                }
                const uint16_t held_cnt = p.hold_frames[bit];
                if (held_cnt >= delay && ((held_cnt - delay) % period) == 0u) {
                    repeat |= mask;
                }
            }
        } else {
            p.hold_frames[bit] = 0u;
        }
    }

    p.edges.held    = curr_held;
    p.edges.trig    = trig;
    p.edges.release = release;
    p.edges.repeat  = repeat;

    ++p.poll_count;
    ++total_polls_;
    return true;
}

uint8_t VjSiPadController::poll_all() noexcept {
    uint8_t polled_mask = 0u;
    for (uint8_t i = 0u; i < kSiPadCtrlPortCount; ++i) {
        if (poll_port(i)) {
            polled_mask = static_cast<uint8_t>(polled_mask | static_cast<uint8_t>(1u << i));
        }
    }
    return polled_mask;
}

bool VjSiPadController::mirror_edges_be(uint8_t port, std::span<uint8_t> out_16_bytes) const noexcept {
    if (port >= kSiPadCtrlPortCount || out_16_bytes.size() < kSiPadCtrlPort0MirrorSize) {
        return false;
    }
    const auto& e = ports_[port].edges;
    write_be32(&out_16_bytes[0],  e.held);
    write_be32(&out_16_bytes[4],  e.trig);
    write_be32(&out_16_bytes[8],  e.release);
    write_be32(&out_16_bytes[12], e.repeat);
    return true;
}

bool VjSiPadController::mirror_edges_to_mem1(
    uint8_t port,
    std::span<uint8_t> mem1_buffer,
    size_t byte_offset
) const noexcept {
    if (byte_offset > mem1_buffer.size() || (mem1_buffer.size() - byte_offset) < kSiPadCtrlPort0MirrorSize) {
        return false;
    }
    return mirror_edges_be(port, mem1_buffer.subspan(byte_offset, kSiPadCtrlPort0MirrorSize));
}

void VjSiPadController::apply_motor_request(InternalPort& p, const SiPadCtrlMotorRequest& req) noexcept {
    p.motor.active_command = req.command;
    ++p.motor.commands_applied;

    if (req.command == SiPadCtrlMotorCmd::Rumble) {
        p.motor.motor_spinning   = true;
        p.motor.intensity        = 1.0f;
        p.motor.remaining_frames = req.duration_frames;
    } else if (req.command == SiPadCtrlMotorCmd::StopHard) {
        p.motor.motor_spinning   = false;
        p.motor.intensity        = 0.0f;
        p.motor.remaining_frames = 0u;
        ++p.motor.hard_stops;
    } else {
        // Stop (coast-down): motor stops driving; intensity decays on subsequent frames
        p.motor.motor_spinning   = false;
        p.motor.remaining_frames = 0u;
    }
}

bool VjSiPadController::enqueue_motor_command(uint8_t port, SiPadCtrlMotorCmd cmd, uint16_t duration_frames) {
    if (port >= kSiPadCtrlPortCount || !ports_[port].connected) {
        return false;
    }
    ports_[port].motor_queue.push_back(SiPadCtrlMotorRequest{cmd, duration_frames});
    return true;
}

bool VjSiPadController::control_motor_immediate(uint8_t port, SiPadCtrlMotorCmd cmd, uint16_t duration_frames) {
    if (port >= kSiPadCtrlPortCount || !ports_[port].connected) {
        return false;
    }
    auto& p = ports_[port];
    p.motor_queue.clear();
    apply_motor_request(p, SiPadCtrlMotorRequest{cmd, duration_frames});
    return true;
}

SiPadCtrlMotorState VjSiPadController::step_motor_frame(uint8_t port) {
    if (port >= kSiPadCtrlPortCount || !ports_[port].connected) {
        return SiPadCtrlMotorState{};
    }
    auto& p = ports_[port];

    // Consume next queued motor command when idle or when the current timed command expires.
    if (!p.motor_queue.empty()) {
        const bool can_dequeue = (!p.motor.motor_spinning && p.motor.remaining_frames == 0u);
        if (can_dequeue) {
            const SiPadCtrlMotorRequest next_req = p.motor_queue.front();
            p.motor_queue.pop_front();
            apply_motor_request(p, next_req);
            return p.motor;
        }
    }

    if (p.motor.motor_spinning) {
        if (p.motor.remaining_frames > 0u) {
            --p.motor.remaining_frames;
            if (p.motor.remaining_frames == 0u) {
                p.motor.motor_spinning = false;
                p.motor.active_command = SiPadCtrlMotorCmd::Stop;
            }
        }
    } else if (p.motor.intensity > 0.0f) {
        p.motor.intensity = std::max<float>(0.0f, p.motor.intensity - rumble_decay_step_);
    }

    return p.motor;
}

void VjSiPadController::step_all_motors() {
    for (uint8_t i = 0u; i < kSiPadCtrlPortCount; ++i) {
        if (ports_[i].connected) {
            (void)step_motor_frame(i);
        }
    }
}

SiPadCtrlPortSnapshot VjSiPadController::port_snapshot(uint8_t port) const noexcept {
    SiPadCtrlPortSnapshot snap{};
    if (port >= kSiPadCtrlPortCount) {
        return snap;
    }
    const auto& p = ports_[port];
    snap.connected      = p.connected;
    snap.poll_count     = p.poll_count;
    snap.origin         = p.origin;
    snap.raw_status     = p.raw_status;
    snap.clamped_status = p.clamped_status;
    snap.edges          = p.edges;
    snap.motor          = p.motor;
    snap.queued_motors  = p.motor_queue.size();
    return snap;
}

SiPadCtrlStatus VjSiPadController::clamped_status(uint8_t port) const noexcept {
    if (port >= kSiPadCtrlPortCount) {
        return SiPadCtrlStatus{};
    }
    return ports_[port].clamped_status;
}

SiPadCtrlEdgeState VjSiPadController::edge_state(uint8_t port) const noexcept {
    if (port >= kSiPadCtrlPortCount) {
        return SiPadCtrlEdgeState{};
    }
    return ports_[port].edges;
}

} // namespace vj::runtime

#include "vj_si_pad_controller.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <vector>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check_true(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

uint32_t read_be32(const uint8_t* p) {
    return (static_cast<uint32_t>(p[0]) << 24u) |
           (static_cast<uint32_t>(p[1]) << 16u) |
           (static_cast<uint32_t>(p[2]) << 8u)  |
           static_cast<uint32_t>(p[3]);
}

#define VJ_EXPECT(expr) check_true(static_cast<bool>(expr), #expr, __LINE__)

constexpr uint16_t kBtnA     = 0x0100u;
constexpr uint16_t kBtnB     = 0x0200u;
constexpr uint16_t kBtnStart = 0x1000u;

void test_four_port_polling_and_origin() {
    vj::runtime::VjSiPadController ctrl;

    // Out-of-range port rejected
    VJ_EXPECT(!ctrl.connect_port(4u));
    VJ_EXPECT(!ctrl.is_connected(0u));
    VJ_EXPECT(ctrl.poll_all() == 0u);

    // Connect ports 0 and 2
    VJ_EXPECT(ctrl.connect_port(0u));
    VJ_EXPECT(ctrl.connect_port(2u));
    VJ_EXPECT(ctrl.is_connected(0u));
    VJ_EXPECT(!ctrl.is_connected(1u));
    VJ_EXPECT(ctrl.is_connected(2u));

    // Set off-center resting stick on port 2, calibrate origin, verify zero delta
    vj::runtime::SiPadCtrlRawInput p2_rest{};
    p2_rest.stick_x = 132u;
    p2_rest.stick_y = 124u;
    p2_rest.trigger_l = 12u;
    VJ_EXPECT(ctrl.set_raw_input(2u, p2_rest));
    VJ_EXPECT(ctrl.calibrate_origin(2u));

    const uint8_t mask = ctrl.poll_all();
    VJ_EXPECT(mask == 0x05u); // bits 0 and 2
    VJ_EXPECT(ctrl.clamped_status(2u).stick_x == 0);
    VJ_EXPECT(ctrl.clamped_status(2u).stick_y == 0);
    VJ_EXPECT(ctrl.clamped_status(2u).trigger_left == 0u);
    VJ_EXPECT(ctrl.clamped_status(1u).err == vj::runtime::SiPadCtrlError::NoController);
    VJ_EXPECT(ctrl.total_polls() == 2ull);

    // Disconnect port 2 resets status
    VJ_EXPECT(ctrl.disconnect_port(2u));
    VJ_EXPECT(!ctrl.is_connected(2u));
    VJ_EXPECT(ctrl.poll_all() == 0x01u);
}

void test_octagonal_pad_clamp_and_triggers() {
    vj::runtime::VjSiPadController ctrl;
    VJ_EXPECT(ctrl.connect_port(0u));

    // Inside deadzone (delta <= 15) -> snaps to 0
    vj::runtime::SiPadCtrlRawInput dz{};
    dz.stick_x    = 128u + 14u;
    dz.stick_y    = 128u - 15u;
    dz.substick_x = 128u + 10u;
    dz.substick_y = 128u - 10u;
    dz.trigger_l  = 29u; // below min_trigger=30
    dz.trigger_r  = 30u; // at min_trigger=30 -> 0
    ctrl.set_raw_input(0u, dz);
    ctrl.poll_port(0u);

    auto st = ctrl.clamped_status(0u);
    VJ_EXPECT(st.stick_x == 0 && st.stick_y == 0);
    VJ_EXPECT(st.substick_x == 0 && st.substick_y == 0);
    VJ_EXPECT(st.trigger_left == 0u && st.trigger_right == 0u);

    // Pure cardinal right (+120) clamps to max_stick = 72
    vj::runtime::SiPadCtrlRawInput card{};
    card.stick_x    = 248u; // +120
    card.stick_y    = 128u; // 0
    card.substick_y = 248u; // +120 -> clamps to max_substick = 59
    card.trigger_l  = 220u; // above max_trigger=180 -> 180 - 30 = 150
    card.trigger_r  = 110u; // 110 - 30 = 80
    ctrl.set_raw_input(0u, card);
    ctrl.poll_port(0u);

    st = ctrl.clamped_status(0u);
    VJ_EXPECT(st.stick_x == 72 && st.stick_y == 0);
    VJ_EXPECT(st.substick_x == 0 && st.substick_y == 59);
    VJ_EXPECT(st.trigger_left == 150u);
    VJ_EXPECT(st.trigger_right == 80u);

    // Full 45-degree diagonal (+120, +120) clamps to octagonal corner (xy_stick=40, 40)
    vj::runtime::SiPadCtrlRawInput diag{};
    diag.stick_x    = 248u;
    diag.stick_y    = 248u;
    diag.substick_x = 8u;   // -120
    diag.substick_y = 8u;   // -120 -> clamps to (-31, -31)
    ctrl.set_raw_input(0u, diag);
    ctrl.poll_port(0u);

    st = ctrl.clamped_status(0u);
    VJ_EXPECT(st.stick_x == 40 && st.stick_y == 40);
    VJ_EXPECT(st.substick_x == -31 && st.substick_y == -31);

    // Verify 12-byte Big-Endian PADStatus serialization
    const auto be12 = vj::runtime::VjSiPadController::serialize_status_be(st);
    VJ_EXPECT(static_cast<int8_t>(be12[2]) == 40);
    VJ_EXPECT(static_cast<int8_t>(be12[3]) == 40);
    VJ_EXPECT(static_cast<int8_t>(be12[4]) == -31);
    VJ_EXPECT(static_cast<int8_t>(be12[5]) == -31);
    VJ_EXPECT(static_cast<int8_t>(be12[10]) == 0);
}

void test_button_edges_repeat_and_be_mem1_mirror() {
    vj::runtime::VjSiPadController ctrl;
    ctrl.set_repeat_config(vj::runtime::SiPadCtrlRepeatConfig{5u, 2u});
    VJ_EXPECT(ctrl.connect_port(0u));

    vj::runtime::SiPadCtrlRawInput in{};
    in.buttons = kBtnA | kBtnStart;
    ctrl.set_raw_input(0u, in);

    // Frame 1: rising edge (trig + repeat fire)
    ctrl.poll_port(0u);
    auto e = ctrl.edge_state(0u);
    VJ_EXPECT(e.held == (kBtnA | kBtnStart));
    VJ_EXPECT(e.trig == (kBtnA | kBtnStart));
    VJ_EXPECT(e.release == 0u);
    VJ_EXPECT(e.repeat == (kBtnA | kBtnStart));

    // Mirror to synthetic MEM1 buffer at offset 0x20 and verify Big-Endian layout
    std::vector<uint8_t> fake_mem1(64u, uint8_t{0u});
    VJ_EXPECT(ctrl.mirror_edges_to_mem1(0u, fake_mem1, 0x20u));
    VJ_EXPECT(read_be32(&fake_mem1[0x20u]) == (kBtnA | kBtnStart));
    VJ_EXPECT(read_be32(&fake_mem1[0x24u]) == (kBtnA | kBtnStart));
    VJ_EXPECT(read_be32(&fake_mem1[0x28u]) == 0u);
    VJ_EXPECT(read_be32(&fake_mem1[0x2Cu]) == (kBtnA | kBtnStart));

    // Frames 2..4: held only, no trig/repeat
    for (int f = 2; f <= 4; ++f) {
        ctrl.poll_port(0u);
        e = ctrl.edge_state(0u);
        VJ_EXPECT(e.held == (kBtnA | kBtnStart));
        VJ_EXPECT(e.trig == 0u);
        VJ_EXPECT(e.repeat == 0u);
    }

    // Frame 5 (initial_delay_frames = 5): repeat fires
    ctrl.poll_port(0u);
    VJ_EXPECT(ctrl.edge_state(0u).repeat == (kBtnA | kBtnStart));

    // Frame 6: no repeat; Frame 7 (5 + 2): repeat fires again
    ctrl.poll_port(0u);
    VJ_EXPECT(ctrl.edge_state(0u).repeat == 0u);
    ctrl.poll_port(0u);
    VJ_EXPECT(ctrl.edge_state(0u).repeat == (kBtnA | kBtnStart));

    // Release Start, press B simultaneously
    in.buttons = kBtnA | kBtnB;
    ctrl.set_raw_input(0u, in);
    ctrl.poll_port(0u);
    e = ctrl.edge_state(0u);
    VJ_EXPECT(e.held == (kBtnA | kBtnB));
    VJ_EXPECT(e.trig == kBtnB);
    VJ_EXPECT(e.release == kBtnStart);
    VJ_EXPECT(e.repeat == kBtnB);

    // Out-of-bounds MEM1 mirror rejected cleanly
    VJ_EXPECT(!ctrl.mirror_edges_to_mem1(0u, fake_mem1, 56u));
}

void test_rumble_motor_queue_and_decay() {
    vj::runtime::VjSiPadController ctrl;
    ctrl.set_rumble_decay_step(0.25f);
    VJ_EXPECT(ctrl.connect_port(0u));

    // Enqueue 2-frame rumble burst
    VJ_EXPECT(ctrl.enqueue_motor_command(0u, vj::runtime::SiPadCtrlMotorCmd::Rumble, 2u));
    VJ_EXPECT(ctrl.port_snapshot(0u).queued_motors == 1u);

    // Step 1: dequeues rumble -> spinning, intensity 1.0, remaining 2
    auto m = ctrl.step_motor_frame(0u);
    VJ_EXPECT(m.motor_spinning);
    VJ_EXPECT(std::fabs(m.intensity - 1.0f) < 1e-5f);
    VJ_EXPECT(m.remaining_frames == 2u);

    // Step 2: remaining 1, still spinning
    m = ctrl.step_motor_frame(0u);
    VJ_EXPECT(m.motor_spinning);
    VJ_EXPECT(m.remaining_frames == 1u);

    // Step 3: remaining hits 0 -> transitions to Stop coast-down (intensity still 1.0 before decay)
    m = ctrl.step_motor_frame(0u);
    VJ_EXPECT(!m.motor_spinning);
    VJ_EXPECT(m.active_command == vj::runtime::SiPadCtrlMotorCmd::Stop);

    // Steps 4..7: intensity decays 0.75 -> 0.50 -> 0.25 -> 0.00
    m = ctrl.step_motor_frame(0u);
    VJ_EXPECT(std::fabs(m.intensity - 0.75f) < 1e-5f);
    m = ctrl.step_motor_frame(0u);
    VJ_EXPECT(std::fabs(m.intensity - 0.50f) < 1e-5f);
    m = ctrl.step_motor_frame(0u);
    VJ_EXPECT(std::fabs(m.intensity - 0.25f) < 1e-5f);
    m = ctrl.step_motor_frame(0u);
    VJ_EXPECT(std::fabs(m.intensity - 0.0f) < 1e-5f);

    // Immediate rumble followed by StopHard brakes instantly to 0.0
    VJ_EXPECT(ctrl.control_motor_immediate(0u, vj::runtime::SiPadCtrlMotorCmd::Rumble, 10u));
    VJ_EXPECT(ctrl.port_snapshot(0u).motor.motor_spinning);
    VJ_EXPECT(ctrl.control_motor_immediate(0u, vj::runtime::SiPadCtrlMotorCmd::StopHard, 0u));
    m = ctrl.port_snapshot(0u).motor;
    VJ_EXPECT(!m.motor_spinning);
    VJ_EXPECT(std::fabs(m.intensity - 0.0f) < 1e-5f);
    VJ_EXPECT(m.hard_stops == 1ull);
}

} // namespace

int main() {
    test_four_port_polling_and_origin();
    test_octagonal_pad_clamp_and_triggers();
    test_button_edges_repeat_and_be_mem1_mirror();
    test_rumble_motor_queue_and_decay();

    std::cout << "test_si_pad_controller: " << g_assertions << " assertions, "
              << g_failures << " failures.\n";
    return (g_failures == 0) ? 0 : 1;
}

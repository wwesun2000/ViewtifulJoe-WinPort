#include "runtime/vj_prod_input_macro_pad_bridge.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace vj::runtime {

namespace {

inline float clamp_f32(float v, float lo, float hi) noexcept {
    return (std::max)(lo, (std::min)(hi, v));
}

inline int8_t clamp_s8(int32_t v) noexcept {
    return static_cast<int8_t>((std::max)(-128, (std::min)(127, v)));
}

} // namespace

VjProdInputMacroPadBridge::VjProdInputMacroPadBridge(const ProdInputCurveConfig& cfg) {
    configure_curves(cfg);
    reset();
}

void VjProdInputMacroPadBridge::reset() noexcept {
    for (auto& p : ports_) {
        const auto saved_macro = p.macro;
        p = InternalPortState{};
        p.macro = saved_macro;
    }
    frame_index_      = 0ull;
    mem1_sync_writes_ = 0ull;
}

void VjProdInputMacroPadBridge::configure_curves(const ProdInputCurveConfig& cfg) noexcept {
    cfg_ = cfg;
    cfg_.left_stick_deadzone       = clamp_f32(cfg_.left_stick_deadzone, 0.0f, 0.85f);
    cfg_.right_stick_deadzone      = clamp_f32(cfg_.right_stick_deadzone, 0.0f, 0.85f);
    cfg_.stick_response_gamma      = clamp_f32(cfg_.stick_response_gamma, 0.25f, 4.0f);
    cfg_.rumble_decay_per_frame    = clamp_f32(cfg_.rumble_decay_per_frame, 0.01f, 1.0f);
    if (cfg_.trigger_analog_saturation <= cfg_.trigger_analog_deadzone) {
        cfg_.trigger_analog_saturation = static_cast<uint8_t>(
            (std::min)(255u, static_cast<uint32_t>(cfg_.trigger_analog_deadzone) + 1u)
        );
    }
}

bool VjProdInputMacroPadBridge::set_port_macro_profile(
    uint8_t port,
    const ProdInputMacroProfile& profile
) {
    if (port >= kSiPadCtrlPortCount) {
        return false;
    }
    ports_[port].macro = profile;
    return true;
}

ProdInputMacroProfile VjProdInputMacroPadBridge::port_macro_profile(uint8_t port) const {
    if (port >= kSiPadCtrlPortCount) {
        return ProdInputMacroProfile{};
    }
    return ports_[port].macro;
}

void VjProdInputMacroPadBridge::reset_all_latches() noexcept {
    for (auto& p : ports_) {
        p.latches      = ProdInputLatchState{};
        p.prev_slow_in = false;
        p.prev_mach_in = false;
        p.prev_zoom_in = false;
    }
}

bool VjProdInputMacroPadBridge::request_rumble(
    uint8_t port,
    SiPadCtrlMotorCmd cmd,
    uint16_t duration_frames
) noexcept {
    if (port >= kSiPadCtrlPortCount) {
        return false;
    }
    auto& m = ports_[port].motor;
    m.active_command = cmd;
    ++m.commands_applied;
    if (cmd == SiPadCtrlMotorCmd::Rumble) {
        m.motor_spinning   = true;
        m.remaining_frames = duration_frames;
        m.intensity        = 1.0f;
    } else if (cmd == SiPadCtrlMotorCmd::StopHard) {
        m.motor_spinning   = false;
        m.remaining_frames = 0u;
        m.intensity        = 0.0f;
        ++m.hard_stops;
    } else {
        m.motor_spinning   = false;
        m.remaining_frames = 0u;
    }
    return true;
}

void VjProdInputMacroPadBridge::apply_stick_curve(
    int16_t raw_x,
    int16_t raw_y,
    float deadzone_norm,
    float gamma,
    int8_t& out_x,
    int8_t& out_y
) noexcept {
    const float nx = clamp_f32(static_cast<float>(raw_x) / 32767.0f, -1.0f, 1.0f);
    const float ny = clamp_f32(static_cast<float>(raw_y) / 32767.0f, -1.0f, 1.0f);
    const float mag = std::sqrt(nx * nx + ny * ny);
    const float dz  = clamp_f32(deadzone_norm, 0.0f, 0.90f);

    if (mag <= dz || mag < 1e-6f) {
        out_x = 0;
        out_y = 0;
        return;
    }

    const float rescaled = clamp_f32((mag - dz) / (1.0f - dz), 0.0f, 1.0f);
    const float curved   = std::pow(rescaled, clamp_f32(gamma, 0.25f, 4.0f));
    const float scale    = (curved * 127.0f) / mag;

    out_x = clamp_s8(static_cast<int32_t>(std::lround(nx * scale)));
    out_y = clamp_s8(static_cast<int32_t>(std::lround(ny * scale)));
}

uint8_t VjProdInputMacroPadBridge::apply_trigger_curve(
    uint8_t raw_val,
    uint8_t deadzone_raw,
    uint8_t saturation_raw
) noexcept {
    if (raw_val <= deadzone_raw) {
        return 0u;
    }
    if (raw_val >= saturation_raw || saturation_raw <= deadzone_raw) {
        return 255u;
    }
    const float norm = static_cast<float>(raw_val - deadzone_raw) /
                       static_cast<float>(saturation_raw - deadzone_raw);
    const int32_t scaled = static_cast<int32_t>(std::lround(clamp_f32(norm, 0.0f, 1.0f) * 255.0f));
    return static_cast<uint8_t>((std::max)(0, (std::min)(255, scaled)));
}

void VjProdInputMacroPadBridge::clamp_stick_octagonal(
    int8_t& px,
    int8_t& py,
    int8_t max_axis,
    int8_t xy_diag,
    int8_t min_deadzone
) noexcept {
    int32_t x = static_cast<int32_t>(px);
    int32_t y = static_cast<int32_t>(py);
    const int32_t sign_x = (x < 0) ? -1 : 1;
    const int32_t sign_y = (y < 0) ? -1 : 1;
    x = (x < 0) ? -x : x;
    y = (y < 0) ? -y : y;

    const int32_t dz = static_cast<int32_t>(min_deadzone);
    const int32_t mx = static_cast<int32_t>(max_axis);
    const int32_t xy = static_cast<int32_t>(xy_diag);

    x = (x <= dz) ? 0 : (x - dz);
    y = (y <= dz) ? 0 : (y - dz);

    const int32_t span = (std::max)(1, mx - dz);
    const int32_t diag = (std::max)(1, xy - dz);

    if (x == 0 && y == 0) {
        px = 0;
        py = 0;
        return;
    }

    // Standard Dolphin SDK octagonal boundary clamp:
    // Segment between (span, 0) and (diag, diag) -> (span - diag)*y + diag*x <= span*diag (when x >= y).
    if (x >= y) {
        const int64_t lhs = static_cast<int64_t>(span - diag) * y + static_cast<int64_t>(diag) * x;
        const int64_t rhs = static_cast<int64_t>(span) * diag;
        if (lhs > rhs && lhs > 0) {
            x = static_cast<int32_t>((static_cast<int64_t>(x) * rhs) / lhs);
            y = static_cast<int32_t>((static_cast<int64_t>(y) * rhs) / lhs);
        }
    } else {
        const int64_t lhs = static_cast<int64_t>(span - diag) * x + static_cast<int64_t>(diag) * y;
        const int64_t rhs = static_cast<int64_t>(span) * diag;
        if (lhs > rhs && lhs > 0) {
            x = static_cast<int32_t>((static_cast<int64_t>(x) * rhs) / lhs);
            y = static_cast<int32_t>((static_cast<int64_t>(y) * rhs) / lhs);
        }
    }

    x = (std::min)(span, x);
    y = (std::min)(span, y);
    px = clamp_s8(sign_x * x);
    py = clamp_s8(sign_y * y);
}

SiPadCtrlStatus VjProdInputMacroPadBridge::map_desktop_to_raw(
    const ProdInputPortSample& sample
) const noexcept {
    using namespace prod_input_anchors;
    SiPadCtrlStatus out{};
    if (!sample.connected) {
        out.err = SiPadCtrlError::NoController;
        return out;
    }
    out.err = SiPadCtrlError::None;

    uint16_t btns = 0u;
    int8_t sx = 0;
    int8_t sy = 0;
    int8_t cx = 0;
    int8_t cy = 0;
    uint8_t tl = 0u;
    uint8_t tr = 0u;

    if (sample.xinput.connected) {
        const uint16_t xb = sample.xinput.buttons;
        if ((xb & kXiDpadLeft)  != 0u) { btns |= kGcLeft; }
        if ((xb & kXiDpadRight) != 0u) { btns |= kGcRight; }
        if ((xb & kXiDpadDown)  != 0u) { btns |= kGcDown; }
        if ((xb & kXiDpadUp)    != 0u) { btns |= kGcUp; }
        if ((xb & kXiStart)     != 0u) { btns |= kGcStart; }

        if (cfg_.scheme == ProdInputScheme::BumperVfx) {
            if ((xb & kXiA) != 0u)             { btns |= kGcA; }
            if ((xb & kXiB) != 0u)             { btns |= kGcB; }
            if ((xb & kXiX) != 0u)             { btns |= kGcX; }
            if ((xb & kXiY) != 0u)             { btns |= kGcY; }
            if ((xb & kXiLeftShoulder) != 0u)  { btns |= kGcL; tl = 255u; }
            if ((xb & kXiRightShoulder) != 0u) { btns |= kGcR; tr = 255u; }
            if (sample.xinput.right_trigger >= cfg_.trigger_digital_threshold) { btns |= kGcZ; }
        } else {
            if ((xb & kXiA) != 0u)             { btns |= kGcA; }
            if ((xb & kXiB) != 0u)             { btns |= kGcB; }
            if ((xb & kXiX) != 0u)             { btns |= kGcX; }
            if ((xb & kXiY) != 0u)             { btns |= kGcY; }
            if ((xb & kXiRightShoulder) != 0u) { btns |= kGcZ; }
            if ((xb & kXiLeftShoulder) != 0u)  { btns |= kGcL; }

            tl = apply_trigger_curve(
                sample.xinput.left_trigger,
                cfg_.trigger_analog_deadzone,
                cfg_.trigger_analog_saturation
            );
            tr = apply_trigger_curve(
                sample.xinput.right_trigger,
                cfg_.trigger_analog_deadzone,
                cfg_.trigger_analog_saturation
            );
            if (tl >= cfg_.trigger_digital_threshold) { btns |= kGcL; }
            if (tr >= cfg_.trigger_digital_threshold) { btns |= kGcR; }
        }

        apply_stick_curve(
            sample.xinput.thumb_lx,
            sample.xinput.thumb_ly,
            cfg_.left_stick_deadzone,
            cfg_.stick_response_gamma,
            sx,
            sy
        );
        apply_stick_curve(
            sample.xinput.thumb_rx,
            sample.xinput.thumb_ry,
            cfg_.right_stick_deadzone,
            cfg_.stick_response_gamma,
            cx,
            cy
        );
    }

    if (cfg_.enable_keyboard) {
        const auto& kb = sample.keyboard;
        int32_t kx = 0;
        int32_t ky = 0;
        if (kb.is_down(kVkA) || kb.is_down(kVkLeft))  { kx -= 100; }
        if (kb.is_down(kVkD) || kb.is_down(kVkRight)) { kx += 100; }
        if (kb.is_down(kVkW) || kb.is_down(kVkUp))    { ky += 100; }
        if (kb.is_down(kVkS) || kb.is_down(kVkDown))  { ky -= 100; }
        if (kx != 0 || ky != 0) {
            sx = clamp_s8(kx);
            sy = clamp_s8(ky);
        }
        if (kb.is_down(kVkSpace) || kb.is_down(kVkJ)) { btns |= kGcA; }
        if (kb.is_down(kVkK))                         { btns |= kGcY; }
        if (kb.is_down(kVkL))                         { btns |= kGcX; }
        if (kb.is_down(kVkShift))                     { btns |= kGcB; }
        if (kb.is_down(kVkQ) || kb.is_down(kVkU))     { btns |= kGcL; tl = 255u; }
        if (kb.is_down(kVkE) || kb.is_down(kVkO))     { btns |= kGcR; tr = 255u; }
        if (kb.is_down(kVkI))                         { btns |= kGcZ; }
        if (kb.is_down(kVkReturn))                    { btns |= kGcStart; }
    }

    out.buttons       = btns;
    out.stick_x       = sx;
    out.stick_y       = sy;
    out.substick_x    = cx;
    out.substick_y    = cy;
    out.trigger_left  = tl;
    out.trigger_right = tr;
    out.analog_a      = ((btns & kGcA) != 0u) ? 255u : 0u;
    out.analog_b      = ((btns & kGcB) != 0u) ? 255u : 0u;
    return out;
}

void VjProdInputMacroPadBridge::apply_macros(
    InternalPortState& st,
    SiPadCtrlStatus& raw,
    bool zoom_slow_combo
) noexcept {
    using namespace prod_input_anchors;
    const bool slow_in = (raw.buttons & kGcL) != 0u;
    const bool mach_in = (raw.buttons & kGcR) != 0u;
    const bool zoom_in = (raw.buttons & kGcZ) != 0u;

    bool slow_out = slow_in;
    bool mach_out = mach_in;
    bool zoom_out = zoom_in;

    if (st.macro.slow_mode == ProdVfxLatchMode::Toggle) {
        if (slow_in && !st.prev_slow_in) {
            st.latches.slow_latched = !st.latches.slow_latched;
            if (st.latches.slow_latched && st.macro.slow_and_mach_mutually_ex) {
                st.latches.mach_latched = false;
            }
        }
        slow_out = st.latches.slow_latched;
    } else {
        st.latches.slow_latched = slow_in;
    }

    if (st.macro.mach_mode == ProdVfxLatchMode::Toggle) {
        if (mach_in && !st.prev_mach_in) {
            st.latches.mach_latched = !st.latches.mach_latched;
            if (st.latches.mach_latched && st.macro.slow_and_mach_mutually_ex) {
                st.latches.slow_latched = false;
                if (st.macro.slow_mode == ProdVfxLatchMode::Toggle) {
                    slow_out = false;
                }
            }
        }
        mach_out = st.latches.mach_latched;
    } else {
        st.latches.mach_latched = mach_in;
    }

    if (st.macro.zoom_mode == ProdVfxLatchMode::Toggle) {
        if (zoom_in && !st.prev_zoom_in) {
            st.latches.zoom_latched = !st.latches.zoom_latched;
        }
        zoom_out = st.latches.zoom_latched;
    } else {
        st.latches.zoom_latched = zoom_in;
    }

    st.prev_slow_in = slow_in;
    st.prev_mach_in = mach_in;
    st.prev_zoom_in = zoom_in;

    if (zoom_slow_combo && st.macro.enable_zoom_slow_onekey) {
        slow_out = true;
        zoom_out = true;
        if (st.macro.slow_and_mach_mutually_ex) {
            mach_out = false;
        }
    }

    raw.buttons = static_cast<uint16_t>(raw.buttons & static_cast<uint16_t>(~(kGcL | kGcR | kGcZ)));
    if (slow_out) {
        raw.buttons |= kGcL;
        raw.trigger_left = (std::max)(raw.trigger_left, cfg_.trigger_digital_threshold);
    } else if (st.macro.slow_mode == ProdVfxLatchMode::Toggle) {
        raw.trigger_left = 0u;
    }
    if (mach_out) {
        raw.buttons |= kGcR;
        raw.trigger_right = (std::max)(raw.trigger_right, cfg_.trigger_digital_threshold);
    } else if (st.macro.mach_mode == ProdVfxLatchMode::Toggle) {
        raw.trigger_right = 0u;
    }
    if (zoom_out) {
        raw.buttons |= kGcZ;
    }
}

SiPadCtrlStatus VjProdInputMacroPadBridge::apply_pad_clamp(const SiPadCtrlStatus& raw) const noexcept {
    SiPadCtrlStatus out = raw;
    if (out.err != SiPadCtrlError::None) {
        out.buttons       = 0u;
        out.stick_x       = 0;
        out.stick_y       = 0;
        out.substick_x    = 0;
        out.substick_y    = 0;
        out.trigger_left  = 0u;
        out.trigger_right = 0u;
        return out;
    }
    clamp_stick_octagonal(
        out.stick_x,
        out.stick_y,
        cfg_.clamp_region.max_stick,
        cfg_.clamp_region.xy_stick,
        cfg_.clamp_region.min_stick
    );
    clamp_stick_octagonal(
        out.substick_x,
        out.substick_y,
        cfg_.clamp_region.max_substick,
        cfg_.clamp_region.xy_substick,
        cfg_.clamp_region.min_substick
    );

    auto clamp_trig = [&](uint8_t val) noexcept -> uint8_t {
        if (val <= cfg_.clamp_region.min_trigger) {
            return 0u;
        }
        if (val >= cfg_.clamp_region.max_trigger) {
            return static_cast<uint8_t>(cfg_.clamp_region.max_trigger - cfg_.clamp_region.min_trigger);
        }
        return static_cast<uint8_t>(val - cfg_.clamp_region.min_trigger);
    };
    out.trigger_left  = clamp_trig(out.trigger_left);
    out.trigger_right = clamp_trig(out.trigger_right);
    return out;
}

void VjProdInputMacroPadBridge::update_edges(InternalPortState& st, uint16_t buttons) noexcept {
    const uint32_t prev = st.edges.held;
    const uint32_t curr = static_cast<uint32_t>(buttons);
    st.edges.held    = curr;
    st.edges.trig    = curr & (~prev);
    st.edges.release = prev & (~curr);

    uint32_t rep = 0u;
    const uint16_t init_delay = (std::max)(uint16_t{ 1u }, cfg_.repeat_cfg.initial_delay_frames);
    const uint16_t period     = (std::max)(uint16_t{ 1u }, cfg_.repeat_cfg.repeat_period_frames);

    for (uint32_t bit = 0u; bit < 16u; ++bit) {
        const uint32_t mask = 1u << bit;
        if ((curr & mask) != 0u) {
            if (st.hold_frames[bit] < 0xFFFFu) {
                ++st.hold_frames[bit];
            }
            if (st.hold_frames[bit] == 1u) {
                rep |= mask;
            } else if (st.hold_frames[bit] > init_delay &&
                       ((st.hold_frames[bit] - init_delay) % period) == 0u) {
                rep |= mask;
            }
        } else {
            st.hold_frames[bit] = 0u;
        }
    }
    st.edges.repeat = rep;
}

void VjProdInputMacroPadBridge::step_motor(InternalPortState& st) noexcept {
    auto& m = st.motor;
    if (m.active_command == SiPadCtrlMotorCmd::Rumble && m.motor_spinning) {
        m.intensity = 1.0f;
        if (m.remaining_frames > 0u) {
            --m.remaining_frames;
            if (m.remaining_frames == 0u) {
                m.motor_spinning = false;
                m.active_command = SiPadCtrlMotorCmd::Stop;
            }
        }
    } else if (m.active_command == SiPadCtrlMotorCmd::StopHard) {
        m.motor_spinning = false;
        m.intensity      = 0.0f;
    } else {
        m.motor_spinning = false;
        m.intensity      = (std::max)(0.0f, m.intensity - cfg_.rumble_decay_per_frame);
    }
}

bool VjProdInputMacroPadBridge::write_mem1_u8(
    std::span<uint8_t> mem1, uint32_t vaddr, uint8_t val
) noexcept {
    if (vaddr < prod_input_anchors::kMem1CachedBase) {
        return false;
    }
    const size_t off = static_cast<size_t>(vaddr - prod_input_anchors::kMem1CachedBase);
    if (off >= mem1.size()) {
        return false;
    }
    mem1[off] = val;
    return true;
}

bool VjProdInputMacroPadBridge::write_mem1_u16_be(
    std::span<uint8_t> mem1, uint32_t vaddr, uint16_t val
) noexcept {
    return write_mem1_u8(mem1, vaddr, static_cast<uint8_t>((val >> 8u) & 0xFFu)) &&
           write_mem1_u8(mem1, vaddr + 1u, static_cast<uint8_t>(val & 0xFFu));
}

bool VjProdInputMacroPadBridge::write_mem1_u32_be(
    std::span<uint8_t> mem1, uint32_t vaddr, uint32_t val
) noexcept {
    return write_mem1_u8(mem1, vaddr, static_cast<uint8_t>((val >> 24u) & 0xFFu)) &&
           write_mem1_u8(mem1, vaddr + 1u, static_cast<uint8_t>((val >> 16u) & 0xFFu)) &&
           write_mem1_u8(mem1, vaddr + 2u, static_cast<uint8_t>((val >> 8u) & 0xFFu)) &&
           write_mem1_u8(mem1, vaddr + 3u, static_cast<uint8_t>(val & 0xFFu));
}

bool VjProdInputMacroPadBridge::write_mem1_f32_be(
    std::span<uint8_t> mem1, uint32_t vaddr, float val
) noexcept {
    uint32_t bits = 0u;
    std::memcpy(&bits, &val, sizeof(bits));
    return write_mem1_u32_be(mem1, vaddr, bits);
}

bool VjProdInputMacroPadBridge::write_port_to_mem1(
    std::span<uint8_t> mem1,
    uint8_t port,
    const InternalPortState& st
) noexcept {
    using namespace prod_input_anchors;
    if (mem1.empty() || port >= kSiPadCtrlPortCount) {
        return false;
    }

    // 1. Raw PADStatus (12 bytes @ 0x802C6EF4 + port * 12)
    const uint32_t raw_addr = kAddrRawPadStatusArray + static_cast<uint32_t>(port) * kRawPadStatusStride;
    bool ok = true;
    ok = ok && write_mem1_u16_be(mem1, raw_addr + 0u, st.clamped_status.buttons);
    ok = ok && write_mem1_u8(mem1, raw_addr + 2u, static_cast<uint8_t>(st.clamped_status.stick_x));
    ok = ok && write_mem1_u8(mem1, raw_addr + 3u, static_cast<uint8_t>(st.clamped_status.stick_y));
    ok = ok && write_mem1_u8(mem1, raw_addr + 4u, static_cast<uint8_t>(st.clamped_status.substick_x));
    ok = ok && write_mem1_u8(mem1, raw_addr + 5u, static_cast<uint8_t>(st.clamped_status.substick_y));
    ok = ok && write_mem1_u8(mem1, raw_addr + 6u, st.clamped_status.trigger_left);
    ok = ok && write_mem1_u8(mem1, raw_addr + 7u, st.clamped_status.trigger_right);
    ok = ok && write_mem1_u8(mem1, raw_addr + 8u, st.clamped_status.analog_a);
    ok = ok && write_mem1_u8(mem1, raw_addr + 9u, st.clamped_status.analog_b);
    ok = ok && write_mem1_u8(mem1, raw_addr + 10u, static_cast<uint8_t>(st.clamped_status.err));
    ok = ok && write_mem1_u8(mem1, raw_addr + 11u, 0u);

    // 2. Staging pad array (60 bytes @ 0x8026FA80 + port * 60)
    const uint32_t stg_addr = kAddrStagingPadArray + static_cast<uint32_t>(port) * kStagingPadStride;
    ok = ok && write_mem1_u32_be(mem1, stg_addr + 0u, st.edges.held);
    ok = ok && write_mem1_u32_be(mem1, stg_addr + 4u, st.edges.trig);
    ok = ok && write_mem1_u32_be(mem1, stg_addr + 8u, st.edges.release);
    ok = ok && write_mem1_u32_be(mem1, stg_addr + 12u, st.edges.repeat);

    // 3. Game pad array (0xB8 bytes @ 0x8026F7A0 + port * 0xB8)
    const uint32_t gp_addr = kAddrGamePadArray + static_cast<uint32_t>(port) * kGamePadStride;
    ok = ok && write_mem1_u32_be(mem1, gp_addr + kSlotOffConnectedFlag, st.connected ? 1u : 0u);
    ok = ok && write_mem1_u8(mem1, gp_addr + kSlotOffStickX, static_cast<uint8_t>(st.clamped_status.stick_x));
    ok = ok && write_mem1_u8(mem1, gp_addr + kSlotOffStickY, static_cast<uint8_t>(st.clamped_status.stick_y));
    ok = ok && write_mem1_u8(mem1, gp_addr + kSlotOffSubstickX, static_cast<uint8_t>(st.clamped_status.substick_x));
    ok = ok && write_mem1_u8(mem1, gp_addr + kSlotOffSubstickY, static_cast<uint8_t>(st.clamped_status.substick_y));
    ok = ok && write_mem1_u8(mem1, gp_addr + kSlotOffTriggerL, st.clamped_status.trigger_left);
    ok = ok && write_mem1_u8(mem1, gp_addr + kSlotOffTriggerR, st.clamped_status.trigger_right);
    ok = ok && write_mem1_u8(mem1, gp_addr + kSlotOffErrCode, static_cast<uint8_t>(st.clamped_status.err));
    ok = ok && write_mem1_u32_be(mem1, gp_addr + kSlotOffHeld, st.edges.held);
    ok = ok && write_mem1_u32_be(mem1, gp_addr + kSlotOffTrig, st.edges.trig);
    ok = ok && write_mem1_u32_be(mem1, gp_addr + kSlotOffRelease, st.edges.release);
    ok = ok && write_mem1_u32_be(mem1, gp_addr + kSlotOffRepeat, st.edges.repeat);
    ok = ok && write_mem1_u32_be(mem1, gp_addr + kSlotOffRumbleCmd, static_cast<uint32_t>(st.motor.active_command));
    ok = ok && write_mem1_u32_be(mem1, gp_addr + kSlotOffRumbleRemaining, static_cast<uint32_t>(st.motor.remaining_frames));
    ok = ok && write_mem1_f32_be(mem1, gp_addr + kSlotOffRumbleIntensity, st.motor.intensity);

    if (ok) {
        ++mem1_sync_writes_;
    }
    return ok;
}

ProdInputFrameOutput VjProdInputMacroPadBridge::step_frame(
    const std::array<ProdInputPortSample, kSiPadCtrlPortCount>& port_samples,
    std::span<uint8_t> mem1_buffer
) {
    ProdInputFrameOutput out{};
    out.frame_index = frame_index_++;

    uint8_t polled_mask = 0u;
    bool all_mem1_ok    = !mem1_buffer.empty();

    for (uint8_t p = 0u; p < kSiPadCtrlPortCount; ++p) {
        auto& st = ports_[p];
        const auto& sample = port_samples[p];
        st.connected = sample.connected;

        if (sample.connected) {
            polled_mask = static_cast<uint8_t>(polled_mask | static_cast<uint8_t>(1u << p));
            st.raw_status = map_desktop_to_raw(sample);
            apply_macros(st, st.raw_status, sample.macro_zoom_slow_pressed);
            st.clamped_status = apply_pad_clamp(st.raw_status);
            update_edges(st, st.clamped_status.buttons);
        } else {
            st.raw_status       = SiPadCtrlStatus{};
            st.raw_status.err   = SiPadCtrlError::NoController;
            st.clamped_status   = st.raw_status;
            update_edges(st, 0u);
        }

        step_motor(st);

        if (!mem1_buffer.empty()) {
            all_mem1_ok = write_port_to_mem1(mem1_buffer, p, st) && all_mem1_ok;
        }

        out.ports[p].connected      = st.connected;
        out.ports[p].raw_status     = st.raw_status;
        out.ports[p].clamped_status = st.clamped_status;
        out.ports[p].edges          = st.edges;
        out.ports[p].latches        = st.latches;
        out.ports[p].motor          = st.motor;
    }

    out.polled_port_mask = polled_mask;
    out.connected_ports  = static_cast<uint8_t>(std::popcount(polled_mask));
    out.mem1_synced      = all_mem1_ok;
    return out;
}

} // namespace vj::runtime

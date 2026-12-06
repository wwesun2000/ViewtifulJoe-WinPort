#include "runtime/vj_host_input_ergonomics_adapter.hpp"

#include <algorithm>
#include <bit>
#include <cmath>

namespace vj::runtime {

uint8_t VjHostInputErgonomicsAdapter::normalized_axis_to_raw_u8(float axis_norm) noexcept {
    if (!std::isfinite(axis_norm)) {
        return 128u;
    }
    const float clamped = std::clamp<float>(axis_norm, -1.0f, 1.0f);
    const long v = std::lround(128.0f + clamped * 127.0f);
    return static_cast<uint8_t>(std::clamp<long>(v, 0L, 255L));
}

ControlSchemePreset VjHostInputErgonomicsAdapter::preset_from_launcher(
    vj::launcher::InputPresetKind kind
) noexcept {
    switch (kind) {
        case vj::launcher::InputPresetKind::TypeA_Classic:
            return ControlSchemePreset::StandardGc;
        case vj::launcher::InputPresetKind::TypeB_Swapped:
            return ControlSchemePreset::BumperVfx;
        case vj::launcher::InputPresetKind::TypeC_Modern:
            return ControlSchemePreset::ClassicAction;
        case vj::launcher::InputPresetKind::Custom:
            return ControlSchemePreset::StandardGc;
    }
    return ControlSchemePreset::StandardGc;
}

VjHostInputErgonomicsAdapter::VjHostInputErgonomicsAdapter() {
    reset();
}

void VjHostInputErgonomicsAdapter::reset() {
    mapper_.configure(InputMapperSettings{});
    mapper_.reset_rumble();
    si_pad_.reset();
    for (auto& binder : macro_binders_) {
        binder.reset_latches();
    }
    remap_model_ = vj::launcher::ControllerRemapModel{};
    frame_index_ = 0ull;
    hot_applies_ = 0ull;
}

bool VjHostInputErgonomicsAdapter::hot_apply_remap_model(
    const vj::launcher::ControllerRemapModel& model
) {
    if (model.has_conflicts()) {
        return false;
    }

    remap_model_ = model;

    // 1. Update VjInputMapper settings from launcher preset + stick/trigger curves
    InputMapperSettings settings = mapper_.settings();
    settings.apply_preset(preset_from_launcher(model.active_preset()));
    const vj::launcher::StickCurveConfig stick_cfg = model.stick_curve();
    const vj::launcher::TriggerCurveConfig trig_cfg = model.trigger_curve();

    settings.left_stick_deadzone = std::clamp<float>(stick_cfg.inner_deadzone, 0.0f, 0.5f);
    settings.right_stick_deadzone = settings.left_stick_deadzone;
    const long trig_u8 = std::lround(std::clamp<float>(trig_cfg.actuation_threshold, 0.05f, 0.95f) * 255.0f);
    settings.trigger_digital_threshold = static_cast<uint8_t>(std::clamp<long>(trig_u8, 1L, 254L));
    mapper_.configure(settings);

    // 2. Propagate stick sensitivity curve & trigger threshold to all 4 port macro binders
    for (auto& binder : macro_binders_) {
        MacroBindProfile updated = binder.active_profile();
        updated.stick_deadzone = settings.left_stick_deadzone;
        updated.stick_exponent = std::clamp<float>(stick_cfg.response_exponent, 0.5f, 3.0f);
        updated.trigger_threshold = settings.trigger_digital_threshold;
        binder.add_or_update_profile(updated);
        (void)binder.select_profile(updated.name);
    }

    ++hot_applies_;
    return true;
}

bool VjHostInputErgonomicsAdapter::set_port_macro_profile(
    uint8_t port,
    const MacroBindProfile& profile,
    bool select_now
) {
    if (port >= kSiPadCtrlPortCount || profile.name.empty()) {
        return false;
    }
    macro_binders_[port].add_or_update_profile(profile);
    if (select_now) {
        return macro_binders_[port].select_profile(profile.name);
    }
    return true;
}

bool VjHostInputErgonomicsAdapter::select_port_macro_profile(
    uint8_t port,
    const std::string& profile_name
) {
    if (port >= kSiPadCtrlPortCount) {
        return false;
    }
    return macro_binders_[port].select_profile(profile_name);
}

void VjHostInputErgonomicsAdapter::set_all_ports_macro_profile(
    const MacroBindProfile& profile,
    bool select_now
) {
    for (uint8_t p = 0u; p < kSiPadCtrlPortCount; ++p) {
        (void)set_port_macro_profile(p, profile, select_now);
    }
}

void VjHostInputErgonomicsAdapter::reset_all_latches() noexcept {
    for (auto& binder : macro_binders_) {
        binder.reset_latches();
    }
}

InputErgoFrameOutput VjHostInputErgonomicsAdapter::step_frame(const InputErgoFrameInput& input) {
    InputErgoFrameOutput out{};

    for (uint8_t p = 0u; p < kSiPadCtrlPortCount; ++p) {
        const InputErgoPortInput& pin = input.ports[p];
        const bool was_connected = si_pad_.is_connected(p);

        if (pin.connected) {
            if (!was_connected) {
                (void)si_pad_.connect_port(p);
                (void)si_pad_.calibrate_origin(p);
            }

            const VirtualPadOverride* ov = pin.has_virtual_override ? &pin.virtual_override : nullptr;
            const GcPadStatus mapped = mapper_.map_frame(pin.xinput, pin.keyboard, ov);

            MacroBindPadState macro_in{};
            macro_in.buttons = mapped.button;
            macro_in.stick_x = std::clamp<float>(static_cast<float>(mapped.stick_x) / 127.0f, -1.0f, 1.0f);
            macro_in.stick_y = std::clamp<float>(static_cast<float>(mapped.stick_y) / 127.0f, -1.0f, 1.0f);
            macro_in.c_stick_x = std::clamp<float>(static_cast<float>(mapped.substick_x) / 127.0f, -1.0f, 1.0f);
            macro_in.c_stick_y = std::clamp<float>(static_cast<float>(mapped.substick_y) / 127.0f, -1.0f, 1.0f);
            macro_in.trigger_l = mapped.trigger_left;
            macro_in.trigger_r = mapped.trigger_right;
            macro_in.macro_zoom_slow = pin.macro_zoom_slow_pressed;

            const MacroBindPadState macro_out = macro_binders_[p].process_frame(macro_in);

            SiPadCtrlRawInput si_raw{};
            si_raw.buttons = macro_out.buttons;
            si_raw.stick_x = normalized_axis_to_raw_u8(macro_out.stick_x);
            si_raw.stick_y = normalized_axis_to_raw_u8(macro_out.stick_y);
            si_raw.substick_x = normalized_axis_to_raw_u8(macro_out.c_stick_x);
            si_raw.substick_y = normalized_axis_to_raw_u8(macro_out.c_stick_y);
            si_raw.trigger_l = macro_out.trigger_l;
            si_raw.trigger_r = macro_out.trigger_r;
            si_raw.analog_a = mapped.analog_a;
            si_raw.analog_b = mapped.analog_b;

            (void)si_pad_.set_raw_input(p, si_raw);

            out.ports[p].connected = true;
            out.ports[p].mapped_pad = mapped;
            out.ports[p].macro_pad = macro_out;
        } else {
            if (was_connected) {
                (void)si_pad_.disconnect_port(p);
                macro_binders_[p].reset_latches();
            }
            out.ports[p].connected = false;
        }
    }

    out.connected_ports = static_cast<uint8_t>(std::popcount(si_pad_.poll_all()));
    si_pad_.step_all_motors();

    for (uint8_t p = 0u; p < kSiPadCtrlPortCount; ++p) {
        out.ports[p].clamped_status = si_pad_.clamped_status(p);
        out.ports[p].edges = si_pad_.edge_state(p);
        out.ports[p].latches = macro_binders_[p].latch_state();
    }

    if (input.write_port0_mem1 && !input.mem1_buffer.empty()) {
        out.port0_mem1_written =
            si_pad_.mirror_edges_to_mem1(0u, input.mem1_buffer, input.port0_mem1_offset);
    }

    ++frame_index_;
    out.frame_index = frame_index_;
    return out;
}

} // namespace vj::runtime

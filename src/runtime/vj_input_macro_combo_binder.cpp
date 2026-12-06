#include "runtime/vj_input_macro_combo_binder.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>

namespace vj::runtime {

namespace {

[[nodiscard]] bool parse_int_strict(const std::string& s, int& out_val) noexcept {
    if (s.empty()) return false;
    const char* first = s.data();
    const char* last = s.data() + s.size();
    const auto [ptr, ec] = std::from_chars(first, last, out_val);
    return ec == std::errc{} && ptr == last;
}

[[nodiscard]] bool parse_float_safe(const std::string& s, float& out_val) noexcept {
    if (s.empty()) return false;
    char* end_ptr = nullptr;
    const float v = std::strtof(s.c_str(), &end_ptr);
    if (end_ptr == s.c_str() || !std::isfinite(v)) {
        return false;
    }
    out_val = v;
    return true;
}

} // namespace

VjInputMacroComboBinder::VjInputMacroComboBinder() {
    profiles_[active_profile_.name] = active_profile_;
}

void VjInputMacroComboBinder::reset_latches() noexcept {
    latch_ = MacroBindLatchState{};
}

void VjInputMacroComboBinder::add_or_update_profile(const MacroBindProfile& profile) {
    MacroBindProfile clean = profile;
    clean.stick_deadzone = std::clamp<float>(clean.stick_deadzone, 0.0f, 0.45f);
    clean.stick_exponent = std::clamp<float>(clean.stick_exponent, 0.5f, 4.0f);
    profiles_[clean.name] = clean;
    if (clean.name == active_profile_.name) {
        active_profile_ = clean;
    }
}

bool VjInputMacroComboBinder::select_profile(const std::string& name) {
    const auto it = profiles_.find(name);
    if (it == profiles_.end()) {
        return false;
    }
    active_profile_ = it->second;
    reset_latches();
    return true;
}

float VjInputMacroComboBinder::apply_stick_curve(
    float raw_axis,
    float deadzone,
    float exponent
) noexcept {
    const float clamped = std::clamp<float>(raw_axis, -1.0f, 1.0f);
    const float dz = std::clamp<float>(deadzone, 0.0f, 0.45f);
    const float exp_v = std::clamp<float>(exponent, 0.5f, 4.0f);
    const float mag = std::fabs(clamped);
    if (mag <= dz) {
        return 0.0f;
    }
    const float rescaled = (mag - dz) / (1.0f - dz);
    const float curved = std::pow(std::clamp<float>(rescaled, 0.0f, 1.0f), exp_v);
    return (clamped < 0.0f) ? -curved : curved;
}

MacroBindPadState VjInputMacroComboBinder::process_frame(const MacroBindPadState& raw_input) noexcept {
    MacroBindPadState out = raw_input;
    out.stick_x = apply_stick_curve(raw_input.stick_x, active_profile_.stick_deadzone, active_profile_.stick_exponent);
    out.stick_y = apply_stick_curve(raw_input.stick_y, active_profile_.stick_deadzone, active_profile_.stick_exponent);
    out.c_stick_x = apply_stick_curve(raw_input.c_stick_x, active_profile_.stick_deadzone, active_profile_.stick_exponent);
    out.c_stick_y = apply_stick_curve(raw_input.c_stick_y, active_profile_.stick_deadzone, active_profile_.stick_exponent);

    const bool raw_slow = (raw_input.trigger_l >= active_profile_.trigger_threshold) ||
                          ((raw_input.buttons & kMacroBindBtnL) != 0u);
    const bool raw_mach = (raw_input.trigger_r >= active_profile_.trigger_threshold) ||
                          ((raw_input.buttons & kMacroBindBtnR) != 0u);
    const bool raw_zoom = (raw_input.buttons & kMacroBindBtnZ) != 0u;

    const bool slow_rise = raw_slow && !latch_.prev_slow_raw;
    const bool mach_rise = raw_mach && !latch_.prev_mach_raw;
    const bool zoom_rise = raw_zoom && !latch_.prev_zoom_raw;

    latch_.prev_slow_raw = raw_slow;
    latch_.prev_mach_raw = raw_mach;
    latch_.prev_zoom_raw = raw_zoom;

    // Update toggle latches on rising edge
    if (active_profile_.slow_mode == MacroBindTriggerMode::Toggle && slow_rise) {
        latch_.slow_latched = !latch_.slow_latched;
        if (latch_.slow_latched) {
            latch_.mach_latched = false; // Slow & Mach are mutually exclusive
        }
    }
    if (active_profile_.mach_mode == MacroBindTriggerMode::Toggle && mach_rise) {
        latch_.mach_latched = !latch_.mach_latched;
        if (latch_.mach_latched) {
            latch_.slow_latched = false;
        }
    }
    if (active_profile_.zoom_mode == MacroBindTriggerMode::Toggle && zoom_rise) {
        latch_.zoom_latched = !latch_.zoom_latched;
    }

    const bool eff_slow = (active_profile_.slow_mode == MacroBindTriggerMode::Toggle) ? latch_.slow_latched : raw_slow;
    const bool eff_mach = (active_profile_.mach_mode == MacroBindTriggerMode::Toggle) ? latch_.mach_latched : raw_mach;
    const bool eff_zoom = (active_profile_.zoom_mode == MacroBindTriggerMode::Toggle) ? latch_.zoom_latched : raw_zoom;

    const bool macro_active = active_profile_.enable_zoom_slow_macro && raw_input.macro_zoom_slow;
    const bool final_slow = eff_slow || macro_active;
    const bool final_zoom = eff_zoom || macro_active;
    const bool final_mach = eff_mach && !macro_active;

    if (final_slow) {
        out.buttons = static_cast<uint16_t>(out.buttons | kMacroBindBtnL);
        if (out.trigger_l < 220u) out.trigger_l = 220u;
    } else {
        out.buttons = static_cast<uint16_t>(out.buttons & ~kMacroBindBtnL);
        if (active_profile_.slow_mode == MacroBindTriggerMode::Toggle) {
            out.trigger_l = 0u;
        }
    }

    if (final_mach) {
        out.buttons = static_cast<uint16_t>(out.buttons | kMacroBindBtnR);
        if (out.trigger_r < 220u) out.trigger_r = 220u;
    } else {
        out.buttons = static_cast<uint16_t>(out.buttons & ~kMacroBindBtnR);
        if (active_profile_.mach_mode == MacroBindTriggerMode::Toggle || macro_active) {
            out.trigger_r = 0u;
        }
    }

    if (final_zoom) {
        out.buttons = static_cast<uint16_t>(out.buttons | kMacroBindBtnZ);
    } else {
        out.buttons = static_cast<uint16_t>(out.buttons & ~kMacroBindBtnZ);
    }

    return out;
}

std::string VjInputMacroComboBinder::serialize_profile(const MacroBindProfile& p) {
    char buf[256]{};
    std::snprintf(
        buf,
        sizeof(buf),
        "name=%s\nslow_mode=%u\nmach_mode=%u\nzoom_mode=%u\nzoom_slow_macro=%u\ndeadzone=%.4f\nexponent=%.4f\nthreshold=%u\n",
        p.name.c_str(),
        static_cast<unsigned>(p.slow_mode),
        static_cast<unsigned>(p.mach_mode),
        static_cast<unsigned>(p.zoom_mode),
        p.enable_zoom_slow_macro ? 1u : 0u,
        static_cast<double>(p.stick_deadzone),
        static_cast<double>(p.stick_exponent),
        static_cast<unsigned>(p.trigger_threshold)
    );
    return std::string(buf);
}

bool VjInputMacroComboBinder::deserialize_profile(const std::string& text, MacroBindProfile& out_profile) {
    MacroBindProfile p{};
    bool saw_name = false;
    std::istringstream iss(text);
    std::string line;
    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        const size_t eq = line.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        const std::string key = line.substr(0u, eq);
        const std::string val = line.substr(eq + 1u);
        int iv = 0;
        float fv = 0.0f;
        if (key == "name" && !val.empty()) {
            p.name = val;
            saw_name = true;
        } else if (key == "slow_mode" && parse_int_strict(val, iv)) {
            p.slow_mode = (iv != 0) ? MacroBindTriggerMode::Toggle : MacroBindTriggerMode::Hold;
        } else if (key == "mach_mode" && parse_int_strict(val, iv)) {
            p.mach_mode = (iv != 0) ? MacroBindTriggerMode::Toggle : MacroBindTriggerMode::Hold;
        } else if (key == "zoom_mode" && parse_int_strict(val, iv)) {
            p.zoom_mode = (iv != 0) ? MacroBindTriggerMode::Toggle : MacroBindTriggerMode::Hold;
        } else if (key == "zoom_slow_macro" && parse_int_strict(val, iv)) {
            p.enable_zoom_slow_macro = (iv != 0);
        } else if (key == "deadzone" && parse_float_safe(val, fv)) {
            p.stick_deadzone = std::clamp<float>(fv, 0.0f, 0.45f);
        } else if (key == "exponent" && parse_float_safe(val, fv)) {
            p.stick_exponent = std::clamp<float>(fv, 0.5f, 4.0f);
        } else if (key == "threshold" && parse_int_strict(val, iv)) {
            p.trigger_threshold = static_cast<uint8_t>(std::clamp<int>(iv, 1, 255));
        }
    }
    if (!saw_name) {
        return false;
    }
    out_profile = std::move(p);
    return true;
}

} // namespace vj::runtime

#include "vj_controller_remap_model.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace vj::launcher {

namespace {

inline float apply_axis_deadzone(float raw, float inner, float outer, float exp_val) noexcept {
    const float mag = std::abs(raw);
    if (mag <= inner) {
        return 0.0f;
    }
    const float span = std::max(0.05f, outer - inner);
    const float norm = std::clamp((mag - inner) / span, 0.0f, 1.0f);
    const float curved = std::pow(norm, exp_val);
    return (raw >= 0.0f) ? curved : -curved;
}

std::string trim_sv(std::string_view sv) {
    size_t b = 0u;
    while (b < sv.size() && (sv[b] == ' ' || sv[b] == '\t' || sv[b] == '\r')) { ++b; }
    size_t e = sv.size();
    while (e > b && (sv[e - 1u] == ' ' || sv[e - 1u] == '\t' || sv[e - 1u] == '\r')) { --e; }
    return std::string(sv.substr(b, e - b));
}

} // namespace

ControllerRemapModel::ControllerRemapModel() noexcept {
    apply_preset(InputPresetKind::TypeA_Classic);
}

const char* ControllerRemapModel::action_name(GcAction action) noexcept {
    switch (action) {
        case GcAction::JumpA:     return "JumpA";
        case GcAction::BombB:     return "BombB";
        case GcAction::KickX:     return "KickX";
        case GcAction::PunchY:    return "PunchY";
        case GcAction::ZoomZ:     return "ZoomZ";
        case GcAction::SlowL:     return "SlowL";
        case GcAction::MachR:     return "MachR";
        case GcAction::Start:     return "Start";
        case GcAction::DPadUp:    return "DPadUp";
        case GcAction::DPadDown:  return "DPadDown";
        case GcAction::DPadLeft:  return "DPadLeft";
        case GcAction::DPadRight: return "DPadRight";
        case GcAction::Count:     return "Unknown";
    }
    return "Unknown";
}

const char* ControllerRemapModel::preset_name(InputPresetKind preset) noexcept {
    switch (preset) {
        case InputPresetKind::TypeA_Classic: return "TypeA";
        case InputPresetKind::TypeB_Swapped: return "TypeB";
        case InputPresetKind::TypeC_Modern:  return "TypeC";
        case InputPresetKind::Custom:        return "Custom";
    }
    return "TypeA";
}

void ControllerRemapModel::apply_preset(InputPresetKind preset) noexcept {
    preset_ = preset;
    // Standard clean-room keycode & XInput button IDs (non-overlapping per preset)
    auto set_pair = [&](GcAction act, uint32_t vk, uint32_t xi) {
        bindings_[static_cast<size_t>(act)] = ActionBinding{ act, vk, xi };
    };

    // Base common mappings
    set_pair(GcAction::JumpA,     0x20u, 0x1000u); // Space / XINPUT_A
    set_pair(GcAction::BombB,     0x4Bu, 0x2000u); // K     / XINPUT_B
    set_pair(GcAction::KickX,     0x4Cu, 0x4000u); // L     / XINPUT_X
    set_pair(GcAction::PunchY,    0x4Au, 0x8000u); // J     / XINPUT_Y
    set_pair(GcAction::ZoomZ,     0x49u, 0x0200u); // I     / XINPUT_RB
    set_pair(GcAction::SlowL,     0x51u, 0x1001u); // Q     / XINPUT_LT
    set_pair(GcAction::MachR,     0x45u, 0x1002u); // E     / XINPUT_RT
    set_pair(GcAction::Start,     0x0Du, 0x0010u); // Enter / XINPUT_START
    set_pair(GcAction::DPadUp,    0x26u, 0x0001u);
    set_pair(GcAction::DPadDown,  0x28u, 0x0002u);
    set_pair(GcAction::DPadLeft,  0x25u, 0x0004u);
    set_pair(GcAction::DPadRight, 0x27u, 0x0008u);

    if (preset == InputPresetKind::TypeB_Swapped) {
        // Swaps Punch (Y) and Kick (X)
        set_pair(GcAction::KickX,  0x4Au, 0x8000u);
        set_pair(GcAction::PunchY, 0x4Cu, 0x4000u);
    } else if (preset == InputPresetKind::TypeC_Modern) {
        // Modern shoulder layout: LB = Zoom, LT = Slow, RT = Mach Speed
        set_pair(GcAction::ZoomZ, 0x55u, 0x0100u); // U / XINPUT_LB
        set_pair(GcAction::SlowL, 0xA0u, 0x1001u); // LShift / XINPUT_LT
        set_pair(GcAction::MachR, 0xA2u, 0x1002u); // LCtrl  / XINPUT_RT
    }
}

bool ControllerRemapModel::set_keyboard_bind(GcAction action, uint32_t vk_code) noexcept {
    const size_t idx = static_cast<size_t>(action);
    if (idx >= kActionCount) {
        return false;
    }
    bindings_[idx].keyboard_vk = vk_code;
    preset_                    = InputPresetKind::Custom;
    return true;
}

bool ControllerRemapModel::set_xinput_bind(GcAction action, uint32_t xinput_code) noexcept {
    const size_t idx = static_cast<size_t>(action);
    if (idx >= kActionCount) {
        return false;
    }
    bindings_[idx].xinput_code = xinput_code;
    preset_                    = InputPresetKind::Custom;
    return true;
}

bool ControllerRemapModel::swap_bindings(GcAction a, GcAction b, bool is_xinput) noexcept {
    const size_t ia = static_cast<size_t>(a);
    const size_t ib = static_cast<size_t>(b);
    if (ia >= kActionCount || ib >= kActionCount) {
        return false;
    }
    if (is_xinput) {
        std::swap(bindings_[ia].xinput_code, bindings_[ib].xinput_code);
    } else {
        std::swap(bindings_[ia].keyboard_vk, bindings_[ib].keyboard_vk);
    }
    preset_ = InputPresetKind::Custom;
    return true;
}

ActionBinding ControllerRemapModel::binding_for(GcAction action) const noexcept {
    const size_t idx = static_cast<size_t>(action);
    if (idx >= kActionCount) {
        return ActionBinding{};
    }
    return bindings_[idx];
}

std::vector<BindConflict> ControllerRemapModel::detect_conflicts() const {
    std::vector<BindConflict> conflicts;
    for (size_t i = 0u; i < kActionCount; ++i) {
        for (size_t j = i + 1u; j < kActionCount; ++j) {
            if (bindings_[i].keyboard_vk != 0u && bindings_[i].keyboard_vk == bindings_[j].keyboard_vk) {
                conflicts.push_back(BindConflict{
                    false,
                    bindings_[i].keyboard_vk,
                    bindings_[i].action,
                    bindings_[j].action
                });
            }
            if (bindings_[i].xinput_code != 0u && bindings_[i].xinput_code == bindings_[j].xinput_code) {
                conflicts.push_back(BindConflict{
                    true,
                    bindings_[i].xinput_code,
                    bindings_[i].action,
                    bindings_[j].action
                });
            }
        }
    }
    return conflicts;
}

void ControllerRemapModel::set_stick_curve(const StickCurveConfig& cfg) noexcept {
    stick_cfg_.shape             = cfg.shape;
    stick_cfg_.inner_deadzone    = std::clamp(cfg.inner_deadzone, 0.0f, 0.5f);
    stick_cfg_.outer_deadzone    = std::clamp(cfg.outer_deadzone, std::max(0.6f, stick_cfg_.inner_deadzone + 0.1f), 1.0f);
    stick_cfg_.response_exponent = std::clamp(cfg.response_exponent, 0.5f, 3.0f);
}

void ControllerRemapModel::set_trigger_curve(const TriggerCurveConfig& cfg) noexcept {
    trigger_cfg_.actuation_threshold  = std::clamp(cfg.actuation_threshold, 0.05f, 0.9f);
    trigger_cfg_.full_press_threshold = std::clamp(cfg.full_press_threshold, std::max(0.5f, trigger_cfg_.actuation_threshold + 0.05f), 1.0f);
    trigger_cfg_.curve_gamma          = std::clamp(cfg.curve_gamma, 0.5f, 2.5f);
}

StickSample ControllerRemapModel::evaluate_stick(float raw_x, float raw_y, const StickCurveConfig& cfg) noexcept {
    const float rx    = std::clamp(raw_x, -1.0f, 1.0f);
    const float ry    = std::clamp(raw_y, -1.0f, 1.0f);
    const float inner = std::clamp(cfg.inner_deadzone, 0.0f, 0.5f);
    const float outer = std::clamp(cfg.outer_deadzone, std::max(0.6f, inner + 0.1f), 1.0f);
    const float expo  = std::clamp(cfg.response_exponent, 0.5f, 3.0f);

    if (cfg.shape == DeadzoneShape::Axial) {
        const float ox = apply_axis_deadzone(rx, inner, outer, expo);
        const float oy = apply_axis_deadzone(ry, inner, outer, expo);
        return StickSample{ ox, oy, (ox != 0.0f || oy != 0.0f) };
    }

    const float mag = std::hypot(rx, ry);
    if (mag <= inner || mag <= 1e-6f) {
        return StickSample{ 0.0f, 0.0f, false };
    }
    const float span   = std::max(0.05f, outer - inner);
    const float norm   = std::clamp((mag - inner) / span, 0.0f, 1.0f);
    const float curved = std::pow(norm, expo);
    const float scale  = curved / mag;
    return StickSample{
        std::clamp(rx * scale, -1.0f, 1.0f),
        std::clamp(ry * scale, -1.0f, 1.0f),
        true
    };
}

TriggerSample ControllerRemapModel::evaluate_trigger(float raw_value, const TriggerCurveConfig& cfg) noexcept {
    const float r      = std::clamp(raw_value, 0.0f, 1.0f);
    const float thresh = std::clamp(cfg.actuation_threshold, 0.05f, 0.9f);
    const float full   = std::clamp(cfg.full_press_threshold, std::max(0.5f, thresh + 0.05f), 1.0f);
    const float gamma  = std::clamp(cfg.curve_gamma, 0.5f, 2.5f);

    if (r < thresh) {
        return TriggerSample{ 0.0f, false };
    }
    const float norm = std::clamp((r - thresh) / std::max(0.05f, full - thresh), 0.0f, 1.0f);
    return TriggerSample{ std::pow(norm, gamma), true };
}

std::string ControllerRemapModel::serialize_text() const {
    std::ostringstream oss;
    oss << "preset=" << preset_name(preset_) << "\n";
    oss << "stick_shape=" << (stick_cfg_.shape == DeadzoneShape::Radial ? "radial" : "axial") << "\n";
    oss << "stick_inner=" << stick_cfg_.inner_deadzone << "\n";
    oss << "stick_outer=" << stick_cfg_.outer_deadzone << "\n";
    oss << "stick_exp=" << stick_cfg_.response_exponent << "\n";
    oss << "trig_thresh=" << trigger_cfg_.actuation_threshold << "\n";
    oss << "trig_full=" << trigger_cfg_.full_press_threshold << "\n";
    oss << "trig_gamma=" << trigger_cfg_.curve_gamma << "\n";

    char buf[96];
    for (size_t i = 0u; i < kActionCount; ++i) {
        const auto& b = bindings_[i];
        std::snprintf(buf, sizeof(buf), "bind.%s=0x%X,0x%X\n",
                      action_name(b.action), b.keyboard_vk, b.xinput_code);
        oss << buf;
    }
    return oss.str();
}

bool ControllerRemapModel::deserialize_text(std::string_view text) {
    ControllerRemapModel tmp{};
    size_t pos = 0u;
    bool saw_preset = false;

    while (pos < text.size()) {
        const size_t nl = text.find('\n', pos);
        const std::string line = trim_sv(nl == std::string_view::npos ? text.substr(pos) : text.substr(pos, nl - pos));
        pos = (nl == std::string_view::npos) ? text.size() : (nl + 1u);
        if (line.empty() || line[0] == '#') {
            continue;
        }
        const size_t eq = line.find('=');
        if (eq == std::string::npos) {
            return false;
        }
        const std::string key = line.substr(0u, eq);
        const std::string val = line.substr(eq + 1u);

        if (key == "preset") {
            saw_preset = true;
            if (val == "TypeA")       { tmp.apply_preset(InputPresetKind::TypeA_Classic); }
            else if (val == "TypeB")  { tmp.apply_preset(InputPresetKind::TypeB_Swapped); }
            else if (val == "TypeC")  { tmp.apply_preset(InputPresetKind::TypeC_Modern); }
            else if (val == "Custom") { tmp.preset_ = InputPresetKind::Custom; }
            else { return false; }
        } else if (key == "stick_shape") {
            auto sc = tmp.stick_cfg_;
            sc.shape = (val == "axial") ? DeadzoneShape::Axial : DeadzoneShape::Radial;
            tmp.set_stick_curve(sc);
        } else if (key == "stick_inner") {
            auto sc = tmp.stick_cfg_; sc.inner_deadzone = std::stof(val); tmp.set_stick_curve(sc);
        } else if (key == "stick_outer") {
            auto sc = tmp.stick_cfg_; sc.outer_deadzone = std::stof(val); tmp.set_stick_curve(sc);
        } else if (key == "stick_exp") {
            auto sc = tmp.stick_cfg_; sc.response_exponent = std::stof(val); tmp.set_stick_curve(sc);
        } else if (key == "trig_thresh") {
            auto tc = tmp.trigger_cfg_; tc.actuation_threshold = std::stof(val); tmp.set_trigger_curve(tc);
        } else if (key == "trig_full") {
            auto tc = tmp.trigger_cfg_; tc.full_press_threshold = std::stof(val); tmp.set_trigger_curve(tc);
        } else if (key == "trig_gamma") {
            auto tc = tmp.trigger_cfg_; tc.curve_gamma = std::stof(val); tmp.set_trigger_curve(tc);
        } else if (key.rfind("bind.", 0u) == 0u) {
            const std::string act_str = key.substr(5u);
            const size_t comma = val.find(',');
            if (comma == std::string::npos) {
                return false;
            }
            const std::string left = val.substr(0u, comma);
            const std::string right = val.substr(comma + 1u);
            char* end1 = nullptr;
            char* end2 = nullptr;
            const unsigned long vk = std::strtoul(left.c_str(), &end1, 16);
            const unsigned long xi = std::strtoul(right.c_str(), &end2, 16);
            if (end1 == left.c_str() || *end1 != '\0' || end2 == right.c_str() || *end2 != '\0') {
                return false;
            }
            for (size_t i = 0u; i < kActionCount; ++i) {
                if (act_str == action_name(static_cast<GcAction>(i))) {
                    tmp.bindings_[i].keyboard_vk = static_cast<uint32_t>(vk);
                    tmp.bindings_[i].xinput_code = static_cast<uint32_t>(xi);
                    break;
                }
            }
        }
    }

    if (!saw_preset) {
        return false;
    }
    *this = tmp;
    return true;
}

} // namespace vj::launcher

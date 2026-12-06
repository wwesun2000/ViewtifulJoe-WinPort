#include "vj_v6_desktop_input_profiles.hpp"

#include <fstream>
#include <sstream>
#include <unordered_map>

namespace vj {

namespace {

std::string json_escape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 4u);
    for (char c : s) {
        if (c == '\\' || c == '"') {
            out.push_back('\\');
        }
        out.push_back(c);
    }
    return out;
}

bool extract_json_string_field(const std::string& src, const std::string& key, std::string& out_val) {
    const std::string needle = "\"" + key + "\":\"";
    const size_t pos = src.find(needle);
    if (pos == std::string::npos) return false;
    size_t i = pos + needle.size();
    std::string val;
    while (i < src.size()) {
        if (src[i] == '\\' && i + 1u < src.size()) {
            val.push_back(src[i + 1u]);
            i += 2u;
        } else if (src[i] == '"') {
            out_val = val;
            return true;
        } else {
            val.push_back(src[i]);
            ++i;
        }
    }
    return false;
}

} // namespace

const char* VjV6DesktopInputProfiles::action_name(VjV6GameAction action) noexcept {
    switch (action) {
        case VjV6GameAction::Punch:         return "Punch";
        case VjV6GameAction::Kick:          return "Kick";
        case VjV6GameAction::Jump:          return "Jump";
        case VjV6GameAction::DodgeUp:       return "DodgeUp";
        case VjV6GameAction::DodgeDown:     return "DodgeDown";
        case VjV6GameAction::MoveLeft:      return "MoveLeft";
        case VjV6GameAction::MoveRight:     return "MoveRight";
        case VjV6GameAction::SlowL:         return "SlowL";
        case VjV6GameAction::MachR:         return "MachR";
        case VjV6GameAction::ZoomZ:         return "ZoomZ";
        case VjV6GameAction::CutsceneSkipZ: return "CutsceneSkipZ";
        case VjV6GameAction::StartPause:    return "StartPause";
        case VjV6GameAction::Count:         return "Count";
    }
    return "Unknown";
}

const char* VjV6DesktopInputProfiles::preset_name(VjV6InputPresetKind kind) noexcept {
    switch (kind) {
        case VjV6InputPresetKind::GameCubeClassicGamepad: return "GameCubeClassicGamepad";
        case VjV6InputPresetKind::ModernActionGamepad:    return "ModernActionGamepad";
        case VjV6InputPresetKind::KeyboardActionWASD:     return "KeyboardActionWASD";
        case VjV6InputPresetKind::KeyboardArrowClassic:   return "KeyboardArrowClassic";
    }
    return "Unknown";
}

VjV6InputProfile VjV6DesktopInputProfiles::make_preset(VjV6InputPresetKind kind) {
    VjV6InputProfile p{};
    p.preset_kind = kind;
    p.profile_name = preset_name(kind);

    auto set_b = [&](VjV6GameAction act, const char* pri, const char* sec) {
        const size_t idx = static_cast<size_t>(act);
        p.bindings[idx] = VjV6ActionBinding{act, pri, sec};
    };

    switch (kind) {
        case VjV6InputPresetKind::GameCubeClassicGamepad:
            p.is_gamepad = true;
            set_b(VjV6GameAction::Punch,         "PAD_Y",          "");
            set_b(VjV6GameAction::Kick,          "PAD_X",          "");
            set_b(VjV6GameAction::Jump,          "PAD_A",          "");
            set_b(VjV6GameAction::DodgeUp,       "PAD_LS_UP",      "PAD_DPAD_UP");
            set_b(VjV6GameAction::DodgeDown,     "PAD_LS_DOWN",    "PAD_DPAD_DOWN");
            set_b(VjV6GameAction::MoveLeft,      "PAD_LS_LEFT",    "PAD_DPAD_LEFT");
            set_b(VjV6GameAction::MoveRight,     "PAD_LS_RIGHT",   "PAD_DPAD_RIGHT");
            set_b(VjV6GameAction::SlowL,         "PAD_LT",         "");
            set_b(VjV6GameAction::MachR,         "PAD_RT",         "");
            set_b(VjV6GameAction::ZoomZ,         "PAD_RB",         "");
            set_b(VjV6GameAction::CutsceneSkipZ, "PAD_RB",         "");
            set_b(VjV6GameAction::StartPause,    "PAD_START",      "");
            break;

        case VjV6InputPresetKind::ModernActionGamepad:
            p.is_gamepad = true;
            set_b(VjV6GameAction::Punch,         "PAD_X",          "");
            set_b(VjV6GameAction::Kick,          "PAD_Y",          "");
            set_b(VjV6GameAction::Jump,          "PAD_A",          "");
            set_b(VjV6GameAction::DodgeUp,       "PAD_LS_UP",      "PAD_DPAD_UP");
            set_b(VjV6GameAction::DodgeDown,     "PAD_LS_DOWN",    "PAD_DPAD_DOWN");
            set_b(VjV6GameAction::MoveLeft,      "PAD_LS_LEFT",    "PAD_DPAD_LEFT");
            set_b(VjV6GameAction::MoveRight,     "PAD_LS_RIGHT",   "PAD_DPAD_RIGHT");
            set_b(VjV6GameAction::SlowL,         "PAD_LT",         "PAD_LB");
            set_b(VjV6GameAction::MachR,         "PAD_RT",         "");
            set_b(VjV6GameAction::ZoomZ,         "PAD_RB",         "PAD_B");
            set_b(VjV6GameAction::CutsceneSkipZ, "PAD_RB",         "");
            set_b(VjV6GameAction::StartPause,    "PAD_START",      "");
            break;

        case VjV6InputPresetKind::KeyboardActionWASD:
            p.is_gamepad = false;
            set_b(VjV6GameAction::Punch,         "KEY_J",          "");
            set_b(VjV6GameAction::Kick,          "KEY_K",          "");
            set_b(VjV6GameAction::Jump,          "KEY_SPACE",      "");
            set_b(VjV6GameAction::DodgeUp,       "KEY_W",          "");
            set_b(VjV6GameAction::DodgeDown,     "KEY_S",          "");
            set_b(VjV6GameAction::MoveLeft,      "KEY_A",          "");
            set_b(VjV6GameAction::MoveRight,     "KEY_D",          "");
            set_b(VjV6GameAction::SlowL,         "KEY_LSHIFT",     "KEY_U");
            set_b(VjV6GameAction::MachR,         "KEY_L",          "KEY_I");
            set_b(VjV6GameAction::ZoomZ,         "KEY_O",          "KEY_Q");
            set_b(VjV6GameAction::CutsceneSkipZ, "KEY_O",          "KEY_Z");
            set_b(VjV6GameAction::StartPause,    "KEY_ENTER",      "KEY_ESCAPE");
            break;

        case VjV6InputPresetKind::KeyboardArrowClassic:
            p.is_gamepad = false;
            set_b(VjV6GameAction::Punch,         "KEY_Z",          "");
            set_b(VjV6GameAction::Kick,          "KEY_X",          "");
            set_b(VjV6GameAction::Jump,          "KEY_C",          "");
            set_b(VjV6GameAction::DodgeUp,       "KEY_UP",         "");
            set_b(VjV6GameAction::DodgeDown,     "KEY_DOWN",       "");
            set_b(VjV6GameAction::MoveLeft,      "KEY_LEFT",       "");
            set_b(VjV6GameAction::MoveRight,     "KEY_RIGHT",      "");
            set_b(VjV6GameAction::SlowL,         "KEY_A",          "");
            set_b(VjV6GameAction::MachR,         "KEY_S",          "");
            set_b(VjV6GameAction::ZoomZ,         "KEY_D",          "");
            set_b(VjV6GameAction::CutsceneSkipZ, "KEY_D",          "");
            set_b(VjV6GameAction::StartPause,    "KEY_ENTER",      "");
            break;
    }
    return p;
}

bool VjV6DesktopInputProfiles::actions_may_share_binding(VjV6GameAction a, VjV6GameAction b) noexcept {
    // GVFJ08 natively uses Z (0x0010) for both Zoom-In during combat and Cutscene Skip during 3D cutscenes.
    return (a == VjV6GameAction::ZoomZ && b == VjV6GameAction::CutsceneSkipZ) ||
           (a == VjV6GameAction::CutsceneSkipZ && b == VjV6GameAction::ZoomZ);
}

VjV6ProfileValidationReport VjV6DesktopInputProfiles::validate_profile(const VjV6InputProfile& profile) {
    VjV6ProfileValidationReport rep{};
    std::unordered_map<std::string, VjV6GameAction> code_owner;

    for (size_t i = 0u; i < static_cast<size_t>(VjV6GameAction::Count); ++i) {
        const auto act = static_cast<VjV6GameAction>(i);
        const auto& b = profile.bindings[i];
        if (b.primary_code.empty()) {
            rep.valid = false;
            rep.missing_actions.push_back(action_name(act));
            continue;
        }
        auto check_code = [&](const std::string& code) {
            if (code.empty()) return;
            const auto it = code_owner.find(code);
            if (it != code_owner.end() && it->second != act && !actions_may_share_binding(it->second, act)) {
                rep.valid = false;
                rep.conflict_messages.push_back(
                    std::string("Collision on ") + code + ": " + action_name(it->second) + " vs " + action_name(act)
                );
            } else {
                code_owner.emplace(code, act);
            }
        };
        check_code(b.primary_code);
        check_code(b.secondary_code);
    }
    return rep;
}

std::string VjV6DesktopInputProfiles::serialize_profile_json(const VjV6InputProfile& profile) {
    std::ostringstream os;
    os << "{"
       << "\"profile_name\":\"" << json_escape(profile.profile_name) << "\","
       << "\"preset_kind\":\"" << preset_name(profile.preset_kind) << "\","
       << "\"is_gamepad\":" << (profile.is_gamepad ? "true" : "false") << ","
       << "\"bindings\":{";
    for (size_t i = 0u; i < static_cast<size_t>(VjV6GameAction::Count); ++i) {
        if (i > 0u) os << ",";
        const auto act = static_cast<VjV6GameAction>(i);
        os << "\"" << action_name(act) << "\":\"" << json_escape(profile.bindings[i].primary_code) << "\"";
        if (!profile.bindings[i].secondary_code.empty()) {
            os << ",\"" << action_name(act) << "_alt\":\"" << json_escape(profile.bindings[i].secondary_code) << "\"";
        }
    }
    os << "}}";
    return os.str();
}

bool VjV6DesktopInputProfiles::deserialize_profile_json(const std::string& json_text, VjV6InputProfile& out_profile) {
    VjV6InputProfile parsed{};
    if (!extract_json_string_field(json_text, "profile_name", parsed.profile_name)) {
        return false;
    }
    std::string preset_str;
    if (extract_json_string_field(json_text, "preset_kind", preset_str)) {
        if (preset_str == "GameCubeClassicGamepad") parsed.preset_kind = VjV6InputPresetKind::GameCubeClassicGamepad;
        else if (preset_str == "ModernActionGamepad") parsed.preset_kind = VjV6InputPresetKind::ModernActionGamepad;
        else if (preset_str == "KeyboardArrowClassic") parsed.preset_kind = VjV6InputPresetKind::KeyboardArrowClassic;
        else parsed.preset_kind = VjV6InputPresetKind::KeyboardActionWASD;
    }
    parsed.is_gamepad = (json_text.find("\"is_gamepad\":true") != std::string::npos);

    for (size_t i = 0u; i < static_cast<size_t>(VjV6GameAction::Count); ++i) {
        const auto act = static_cast<VjV6GameAction>(i);
        parsed.bindings[i].action = act;
        std::string pri;
        if (!extract_json_string_field(json_text, action_name(act), pri)) {
            return false;
        }
        parsed.bindings[i].primary_code = pri;
        std::string sec;
        if (extract_json_string_field(json_text, std::string(action_name(act)) + "_alt", sec)) {
            parsed.bindings[i].secondary_code = sec;
        }
    }
    out_profile = parsed;
    return true;
}

bool VjV6DesktopInputProfiles::save_profile_file(const std::string& file_path, const VjV6InputProfile& profile) {
    const std::string payload = serialize_profile_json(profile);
    std::ofstream ofs(file_path, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) return false;
    ofs.write(payload.data(), static_cast<std::streamsize>(payload.size()));
    return ofs.good();
}

bool VjV6DesktopInputProfiles::load_profile_file(const std::string& file_path, VjV6InputProfile& out_profile) {
    std::string content;
    {
        std::ifstream ifs(file_path, std::ios::binary);
        if (!ifs.is_open()) return false;
        std::ostringstream ss;
        ss << ifs.rdbuf();
        content = ss.str();
    }
    return deserialize_profile_json(content, out_profile);
}

} // namespace vj

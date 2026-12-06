#include "vj_launcher_subpanels_bridge.hpp"

#include <cstdio>
#include <utility>

namespace vj::launcher {

VjLauncherSubpanelsBridge::VjLauncherSubpanelsBridge(std::string config_path)
    : launcher_(std::move(config_path)) {
    sync_runtime_config_to_subpanels();
}

void VjLauncherSubpanelsBridge::set_active_tab(LauncherSubpanelTab tab) noexcept {
    active_tab_ = tab;
    const size_t count = current_tab_item_count();
    if (active_tab_ == LauncherSubpanelTab::InputRemap && remap_focus_idx_ >= count) {
        remap_focus_idx_ = 0u;
    } else if (active_tab_ == LauncherSubpanelTab::CheatsAndUnlocks && cheat_focus_idx_ >= count) {
        cheat_focus_idx_ = 0u;
    }
}

LauncherSubpanelTab VjLauncherSubpanelsBridge::cycle_tab(int delta) noexcept {
    const int cur = static_cast<int>(active_tab_);
    const int total = static_cast<int>(kTabCount);
    int next = (cur + delta) % total;
    if (next < 0) {
        next += total;
    }
    set_active_tab(static_cast<LauncherSubpanelTab>(next));
    return active_tab_;
}

const char* VjLauncherSubpanelsBridge::tab_name(LauncherSubpanelTab tab) noexcept {
    switch (tab) {
        case LauncherSubpanelTab::InputRemap:       return "InputRemap";
        case LauncherSubpanelTab::CheatsAndUnlocks: return "CheatsAndUnlocks";
        case LauncherSubpanelTab::General:
        default:                                    return "General";
    }
}

LauncherSubpanelTab VjLauncherSubpanelsBridge::parse_tab_name(std::string_view name) noexcept {
    if (name == "InputRemap") {
        return LauncherSubpanelTab::InputRemap;
    }
    if (name == "CheatsAndUnlocks") {
        return LauncherSubpanelTab::CheatsAndUnlocks;
    }
    return LauncherSubpanelTab::General;
}

size_t VjLauncherSubpanelsBridge::current_tab_item_count() const noexcept {
    switch (active_tab_) {
        case LauncherSubpanelTab::InputRemap:
            return kRemapBaseFocusItems;
        case LauncherSubpanelTab::CheatsAndUnlocks:
            return kCheatBaseToggleItems + cheats_.cheats().size();
        case LauncherSubpanelTab::General:
        default:
            return 1u;
    }
}

size_t VjLauncherSubpanelsBridge::focused_item_index() const noexcept {
    switch (active_tab_) {
        case LauncherSubpanelTab::InputRemap:
            return remap_focus_idx_;
        case LauncherSubpanelTab::CheatsAndUnlocks:
            return cheat_focus_idx_;
        case LauncherSubpanelTab::General:
        default:
            return static_cast<size_t>(launcher_.focused_control());
    }
}

void VjLauncherSubpanelsBridge::set_focused_item_index(size_t index) noexcept {
    if (active_tab_ == LauncherSubpanelTab::General) {
        launcher_.set_focused_control(static_cast<ControlId>(index));
        return;
    }
    const size_t count = current_tab_item_count();
    const size_t clamped = (count == 0u) ? 0u : (index % count);
    if (active_tab_ == LauncherSubpanelTab::InputRemap) {
        remap_focus_idx_ = clamped;
    } else {
        cheat_focus_idx_ = clamped;
    }
}

size_t VjLauncherSubpanelsBridge::navigate_focus(FocusNavDirection dir) noexcept {
    if (active_tab_ == LauncherSubpanelTab::General) {
        return static_cast<size_t>(launcher_.navigate_focus(dir));
    }

    const size_t count = current_tab_item_count();
    if (count == 0u) {
        return 0u;
    }

    size_t& cur = (active_tab_ == LauncherSubpanelTab::InputRemap) ? remap_focus_idx_ : cheat_focus_idx_;
    if (cur >= count) {
        cur = 0u;
    }

    switch (dir) {
        case FocusNavDirection::First:
            cur = 0u;
            break;
        case FocusNavDirection::Last:
            cur = count - 1u;
            break;
        case FocusNavDirection::Prev:
        case FocusNavDirection::Up:
        case FocusNavDirection::Left:
            cur = (cur == 0u) ? (count - 1u) : (cur - 1u);
            break;
        case FocusNavDirection::Next:
        case FocusNavDirection::Down:
        case FocusNavDirection::Right:
        default:
            cur = (cur + 1u) % count;
            break;
    }
    return cur;
}

void VjLauncherSubpanelsBridge::sync_subpanels_to_runtime_config() noexcept {
    RuntimeConfig& cfg = launcher_.mutable_config();
    const StickCurveConfig& stick = remap_.stick_curve();
    const TriggerCurveConfig& trig = remap_.trigger_curve();

    cfg.control_scheme_preset = static_cast<int>(remap_.active_preset());
    cfg.left_stick_deadzone = stick.inner_deadzone;
    cfg.right_stick_deadzone = stick.inner_deadzone;
    cfg.trigger_threshold = trig.actuation_threshold;

    const TrainerToggleState& tr = cheats_.toggles();
    cfg.cheat_god_mode = tr.god_mode;
    cfg.cheat_infinite_energy = tr.infinite_vfx;
    cfg.cheat_unlock_all = tr.unlock_all_characters;
}

void VjLauncherSubpanelsBridge::sync_runtime_config_to_subpanels() noexcept {
    const RuntimeConfig& cfg = launcher_.config();

    if (cfg.control_scheme_preset >= 0 &&
        cfg.control_scheme_preset <= static_cast<int>(InputPresetKind::Custom)) {
        const auto preset = static_cast<InputPresetKind>(cfg.control_scheme_preset);
        if (preset != InputPresetKind::Custom) {
            remap_.apply_preset(preset);
        }
    }

    StickCurveConfig stick = remap_.stick_curve();
    stick.inner_deadzone = cfg.left_stick_deadzone;
    remap_.set_stick_curve(stick);

    TriggerCurveConfig trig = remap_.trigger_curve();
    trig.actuation_threshold = cfg.trigger_threshold;
    remap_.set_trigger_curve(trig);

    TrainerToggleState tr = cheats_.toggles();
    tr.god_mode = cfg.cheat_god_mode;
    tr.infinite_vfx = cfg.cheat_infinite_energy;
    tr.unlock_all_characters = cfg.cheat_unlock_all;
    cheats_.set_toggles(tr);
}

std::string VjLauncherSubpanelsBridge::escape_json_string(std::string_view raw) {
    std::string out;
    out.reserve(raw.size() + 8u);
    for (char c : raw) {
        switch (c) {
            case '\\': out.append("\\\\"); break;
            case '"':  out.append("\\\""); break;
            case '\n': out.append("\\n");  break;
            case '\r': out.append("\\r");  break;
            case '\t': out.append("\\t");  break;
            default:   out.push_back(c);   break;
        }
    }
    return out;
}

bool VjLauncherSubpanelsBridge::extract_json_string_field(
    std::string_view json_text,
    std::string_view field_name,
    std::string& out_value
) {
    const std::string key = "\"" + std::string(field_name) + "\"";
    const size_t key_pos = json_text.find(key);
    if (key_pos == std::string_view::npos) {
        return false;
    }
    const size_t colon = json_text.find(':', key_pos + key.size());
    if (colon == std::string_view::npos) {
        return false;
    }
    const size_t q_start = json_text.find('"', colon + 1u);
    if (q_start == std::string_view::npos) {
        return false;
    }

    std::string decoded;
    size_t i = q_start + 1u;
    while (i < json_text.size()) {
        const char c = json_text[i];
        if (c == '"') {
            out_value = std::move(decoded);
            return true;
        }
        if (c == '\\' && i + 1u < json_text.size()) {
            const char esc = json_text[i + 1u];
            switch (esc) {
                case '\\': decoded.push_back('\\'); break;
                case '"':  decoded.push_back('"');  break;
                case 'n':  decoded.push_back('\n'); break;
                case 'r':  decoded.push_back('\r'); break;
                case 't':  decoded.push_back('\t'); break;
                default:   decoded.push_back(esc);  break;
            }
            i += 2u;
            continue;
        }
        decoded.push_back(c);
        ++i;
    }
    return false;
}

SubpanelSyncResult VjLauncherSubpanelsBridge::validate_and_serialize_json() const {
    SubpanelSyncResult res{};
    res.conflicts = remap_.detect_conflicts();
    if (!res.conflicts.empty()) {
        res.has_input_conflicts = true;
        res.ok = false;
        res.error = "Input remap bindings contain duplicate host key/button conflicts.";
        return res;
    }

    const std::string remap_text = remap_.serialize_text();
    const std::string cheats_text = cheats_.serialize_config_text();
    const size_t active_writes = cheats_.collect_active_writes().size();

    char num_buf[128]{};
    std::snprintf(
        num_buf,
        sizeof(num_buf),
        "%zu",
        active_writes
    );

    std::string json;
    json.reserve(remap_text.size() + cheats_text.size() + 256u);
    json += "{\n";
    json += "  \"active_tab\": \"" + escape_json_string(tab_name(active_tab_)) + "\",\n";
    json += "  \"input_preset\": \"" + escape_json_string(ControllerRemapModel::preset_name(remap_.active_preset())) + "\",\n";
    json += "  \"active_gecko_writes\": " + std::string(num_buf) + ",\n";
    json += "  \"remap_config\": \"" + escape_json_string(remap_text) + "\",\n";
    json += "  \"cheats_config\": \"" + escape_json_string(cheats_text) + "\"\n";
    json += "}\n";

    res.ok = true;
    res.serialized_json = std::move(json);
    return res;
}

bool VjLauncherSubpanelsBridge::deserialize_json(std::string_view json_text, std::string& err_msg) {
    std::string tab_str;
    std::string remap_str;
    std::string cheats_str;

    if (!extract_json_string_field(json_text, "active_tab", tab_str) ||
        !extract_json_string_field(json_text, "remap_config", remap_str) ||
        !extract_json_string_field(json_text, "cheats_config", cheats_str)) {
        err_msg = "Missing required subpanel JSON fields.";
        return false;
    }

    ControllerRemapModel next_remap{};
    if (!next_remap.deserialize_text(remap_str)) {
        err_msg = "Failed to deserialize remap_config payload.";
        return false;
    }
    if (next_remap.has_conflicts()) {
        err_msg = "Deserialized remap_config contains binding conflicts.";
        return false;
    }

    VjCheatAndUnlockModel next_cheats{};
    std::string cheat_err;
    if (!next_cheats.deserialize_config_text(cheats_str, cheat_err)) {
        err_msg = cheat_err.empty() ? std::string("Failed to deserialize cheats_config payload.") : cheat_err;
        return false;
    }

    remap_ = std::move(next_remap);
    cheats_ = std::move(next_cheats);
    set_active_tab(parse_tab_name(tab_str));
    sync_subpanels_to_runtime_config();
    err_msg.clear();
    return true;
}

SubpanelSyncResult VjLauncherSubpanelsBridge::save_all_to_disk() {
    SubpanelSyncResult res = validate_and_serialize_json();
    if (!res.ok) {
        return res;
    }
    sync_subpanels_to_runtime_config();
    if (!launcher_.save_to_disk()) {
        res.ok = false;
        res.error = "LauncherModel::save_to_disk failed.";
    }
    return res;
}

void VjLauncherSubpanelsBridge::reset_all() {
    launcher_.reset_to_defaults();
    remap_.apply_preset(InputPresetKind::TypeA_Classic);
    cheats_.reset();
    active_tab_ = LauncherSubpanelTab::General;
    remap_focus_idx_ = 0u;
    cheat_focus_idx_ = 0u;
    sync_subpanels_to_runtime_config();
}

} // namespace vj::launcher

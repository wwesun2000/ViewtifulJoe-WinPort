#include "vj_v7_live_runtime_wiring_pack.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace vj {

namespace {

std::string to_lower_ascii(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char ch : s) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    }
    return out;
}

} // namespace

VjV7LiveRuntimeWiringPack::VjV7LiveRuntimeWiringPack(const VjV7WiringConfig& config)
    : config_(config),
      active_profile_(VjV6DesktopInputProfiles::make_preset(config.input_preset)),
      bridge_(config.bridge_cfg),
      watchdog_(config.watchdog_cfg) {
    configure(config);
}

bool VjV7LiveRuntimeWiringPack::parse_preset_name(const std::string& name, VjV6InputPresetKind& out_kind) noexcept {
    const std::string low = to_lower_ascii(name);
    if (low == "gamecube" || low == "gc" || low == "gamecubeclassicgamepad") {
        out_kind = VjV6InputPresetKind::GameCubeClassicGamepad;
        return true;
    }
    if (low == "modern" || low == "gamepad" || low == "modernactiongamepad") {
        out_kind = VjV6InputPresetKind::ModernActionGamepad;
        return true;
    }
    if (low == "wasd" || low == "keyboard" || low == "keyboardactionwasd") {
        out_kind = VjV6InputPresetKind::KeyboardActionWASD;
        return true;
    }
    if (low == "arrows" || low == "arrow" || low == "keyboardarrowclassic") {
        out_kind = VjV6InputPresetKind::KeyboardArrowClassic;
        return true;
    }
    return false;
}

VjV7CliParseResult VjV7LiveRuntimeWiringPack::parse_cli_args(const std::vector<std::string>& args) {
    VjV7CliParseResult res{};
    for (size_t i = 0u; i < args.size(); ++i) {
        const std::string& tok = args[i];
        if (tok == "--playability-guard") {
            res.playability_guard_enabled = true;
            res.explicit_shadow_override_off = true;
        } else if (tok == "--watchdog-strict") {
            res.watchdog_strict_enabled = true;
        } else if (tok == "--input-profile") {
            if (i + 1u >= args.size()) {
                res.valid = false;
                res.error_message = "Missing value for --input-profile";
                return res;
            }
            const std::string& val = args[++i];
            VjV6InputPresetKind kind = VjV6InputPresetKind::KeyboardActionWASD;
            if (!parse_preset_name(val, kind)) {
                res.valid = false;
                res.error_message = "Unknown --input-profile preset: " + val;
                return res;
            }
            res.input_preset = kind;
            res.input_profile_name = VjV6DesktopInputProfiles::preset_name(kind);
        } else {
            res.unrecognized_args.push_back(tok);
        }
    }
    return res;
}

VjV7WiringConfig VjV7LiveRuntimeWiringPack::build_config_from_cli(const VjV7CliParseResult& cli) {
    VjV7WiringConfig cfg{};
    cfg.input_preset = cli.input_preset;
    cfg.playability_guard_enabled = cli.playability_guard_enabled;
    cfg.watchdog_strict_enabled = cli.watchdog_strict_enabled;
    // Enforce Read-Only Shadow Mode by default unless --playability-guard explicitly opts in.
    cfg.shadow_mode = !cli.explicit_shadow_override_off;
    cfg.bridge_cfg.shadow_mode = cfg.shadow_mode;
    cfg.bridge_cfg.enable_dodge_axis_filter = cli.playability_guard_enabled;
    cfg.bridge_cfg.enable_vfx_trigger_curve = cli.playability_guard_enabled;
    cfg.bridge_cfg.enable_audio_soft_limiter = cli.playability_guard_enabled;
    cfg.bridge_cfg.enable_live_combat_l10n = true;
    cfg.bridge_cfg.enable_film_grain_audit = true;
    // Watchdog always remains Read-Only Shadow observer of Guest MEM1.
    cfg.watchdog_cfg.shadow_mode = true;
    if (cli.watchdog_strict_enabled) {
        cfg.watchdog_cfg.os_recv_spin_warn_threshold = 128u;
        cfg.watchdog_cfg.dvd_async_max_pending_frames = 120u;
        cfg.watchdog_cfg.ax_underrun_spike_threshold = 2u;
    }
    return cfg;
}

VjV6InputFrameRequest VjV7LiveRuntimeWiringPack::map_profile_input(
    const VjV6InputProfile& profile,
    const VjV7DesktopRawInputSample& raw
) noexcept {
    VjV6InputFrameRequest req{};
    if (profile.is_gamepad) {
        req.raw_stick_x = raw.axis_x;
        req.raw_stick_y = raw.axis_y;
        req.raw_trigger_l = raw.trigger_l;
        req.raw_trigger_r = raw.trigger_r;
        req.key_slow_l = raw.key_slow_l;
        req.key_mach_r = raw.key_mach_r;
    } else {
        int32_t kx = (raw.key_right ? 32767 : 0) - (raw.key_left ? 32767 : 0);
        int32_t ky = (raw.key_up ? 32767 : 0) - (raw.key_down ? 32767 : 0);
        req.raw_stick_x = (kx != 0) ? static_cast<int16_t>(kx) : raw.axis_x;
        req.raw_stick_y = (ky != 0) ? static_cast<int16_t>(ky) : raw.axis_y;
        req.raw_trigger_l = raw.key_slow_l ? 255u : raw.trigger_l;
        req.raw_trigger_r = raw.key_mach_r ? 255u : raw.trigger_r;
        req.key_slow_l = raw.key_slow_l;
        req.key_mach_r = raw.key_mach_r;
    }
    return req;
}

void VjV7LiveRuntimeWiringPack::configure(const VjV7WiringConfig& config) {
    config_ = config;
    config_.bridge_cfg.shadow_mode = config_.shadow_mode;
    config_.watchdog_cfg.shadow_mode = true;
    active_profile_ = VjV6DesktopInputProfiles::make_preset(config_.input_preset);
    bridge_.configure(config_.bridge_cfg);
    watchdog_ = VjV6FiberDvdWatchdog(config_.watchdog_cfg);
    strict_fault_latched_ = false;
}

void VjV7LiveRuntimeWiringPack::reset() noexcept {
    bridge_.reset();
    watchdog_.reset();
    last_frame_index_ = 0ull;
    strict_fault_latched_ = false;
}

void VjV7LiveRuntimeWiringPack::begin_frame(uint64_t frame_index, VjV3RenderBackend backend) {
    last_frame_index_ = frame_index;
    bridge_.begin_frame(frame_index, backend);
    watchdog_.advance_frame(frame_index);
}

VjV7WiringFrameReport VjV7LiveRuntimeWiringPack::step_frame(
    uint64_t frame_index,
    const VjV7DesktopRawInputSample& raw_input,
    int16_t* stereo_pcm,
    size_t stereo_frame_count,
    bool audio_underrun,
    uint32_t indirect_branch_pc,
    uint32_t os_recv_spin_depth,
    uint32_t active_ax_voices,
    uint32_t ax_underrun_events,
    VjV3RenderBackend backend
) {
    begin_frame(frame_index, backend);

    VjV7WiringFrameReport report{};
    report.frame_index = frame_index;
    report.shadow_mode_active = config_.shadow_mode;

    const VjV6InputFrameRequest mapped = map_profile_input(active_profile_, raw_input);
    report.input_result = bridge_.process_input(mapped);
    report.audio_result = bridge_.process_audio_block(stereo_pcm, stereo_frame_count, audio_underrun);

    if (indirect_branch_pc != 0u) {
        report.last_branch_anomaly = watchdog_.check_indirect_branch_target(indirect_branch_pc);
    }
    report.last_spin_anomaly = watchdog_.record_os_receive_msg_spin(os_recv_spin_depth);
    report.last_ax_anomaly = watchdog_.record_ax_frame(active_ax_voices, ax_underrun_events);
    report.pending_dvd_reads = watchdog_.pending_dvd_count();
    report.watchdog_healthy = watchdog_.is_healthy();

    if (config_.watchdog_strict_enabled && !report.watchdog_healthy) {
        strict_fault_latched_ = true;
    }
    report.strict_fault_triggered = strict_fault_latched_;
    return report;
}

void VjV7LiveRuntimeWiringPack::record_dvd_enqueue(uint32_t request_id, uint32_t byte_length) {
    watchdog_.record_dvd_async_enqueue(request_id, byte_length);
}

void VjV7LiveRuntimeWiringPack::record_dvd_complete(uint32_t request_id) {
    watchdog_.record_dvd_async_complete(request_id);
}

void VjV7LiveRuntimeWiringPack::register_fiber(uint32_t fiber_id, uint32_t entry_pc) {
    watchdog_.register_fiber(fiber_id, entry_pc);
}

void VjV7LiveRuntimeWiringPack::record_fiber_tick(uint32_t fiber_id) {
    watchdog_.record_fiber_tick(fiber_id);
}

std::string VjV7LiveRuntimeWiringPack::export_mcp_diag_json() const {
    std::ostringstream os;
    os << "{\"schema\":\"vj_v7_live_runtime_wiring_v1\""
       << ",\"shadow_mode\":" << (config_.shadow_mode ? "true" : "false")
       << ",\"playability_guard\":" << (config_.playability_guard_enabled ? "true" : "false")
       << ",\"watchdog_strict\":" << (config_.watchdog_strict_enabled ? "true" : "false")
       << ",\"strict_fault_latched\":" << (strict_fault_latched_ ? "true" : "false")
       << ",\"input_profile\":\"" << active_profile_.profile_name << "\""
       << ",\"last_frame_index\":" << last_frame_index_
       << ",\"bridge\":" << bridge_.export_mcp_diag_json()
       << ",\"watchdog\":" << watchdog_.export_mcp_diag_json()
       << "}";
    return os.str();
}

} // namespace vj

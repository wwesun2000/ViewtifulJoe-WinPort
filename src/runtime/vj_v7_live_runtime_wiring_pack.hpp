#pragma once

#include "vj_v6_live_host_bridge.hpp"
#include "vj_v6_fiber_dvd_watchdog.hpp"
#include "../launcher/vj_v6_desktop_input_profiles.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace vj {

struct VjV7CliParseResult {
    bool valid = true;
    bool playability_guard_enabled = false;
    bool watchdog_strict_enabled = false;
    bool explicit_shadow_override_off = false;
    VjV6InputPresetKind input_preset = VjV6InputPresetKind::KeyboardActionWASD;
    std::string input_profile_name = "KeyboardActionWASD";
    std::vector<std::string> unrecognized_args;
    std::string error_message;
};

struct VjV7WiringConfig {
    // Default Read-Only Shadow Mode per HOST_RUNTIME_SAFETY.
    bool shadow_mode = true;
    bool playability_guard_enabled = false;
    bool watchdog_strict_enabled = false;
    VjV6InputPresetKind input_preset = VjV6InputPresetKind::KeyboardActionWASD;
    VjV6HostBridgeConfig bridge_cfg{};
    VjV6WatchdogConfig watchdog_cfg{};
};

struct VjV7DesktopRawInputSample {
    int16_t axis_x = 0;
    int16_t axis_y = 0;
    uint8_t trigger_l = 0u;
    uint8_t trigger_r = 0u;
    bool key_up = false;
    bool key_down = false;
    bool key_left = false;
    bool key_right = false;
    bool key_slow_l = false;
    bool key_mach_r = false;
    bool key_zoom_z = false;
    bool key_start = false;
};

struct VjV7WiringFrameReport {
    uint64_t frame_index = 0ull;
    bool shadow_mode_active = true;
    bool watchdog_healthy = true;
    bool strict_fault_triggered = false;
    VjV6InputFrameResult input_result{};
    VjV6AudioBlockResult audio_result{};
    VjV6WatchdogAnomaly last_branch_anomaly = VjV6WatchdogAnomaly::None;
    VjV6WatchdogAnomaly last_spin_anomaly = VjV6WatchdogAnomaly::None;
    VjV6WatchdogAnomaly last_ax_anomaly = VjV6WatchdogAnomaly::None;
    size_t pending_dvd_reads = 0u;
};

class VjV7LiveRuntimeWiringPack {
public:
    explicit VjV7LiveRuntimeWiringPack(const VjV7WiringConfig& config = VjV7WiringConfig{});

    // Parses CLI flags cleanly without mutating global state.
    [[nodiscard]] static VjV7CliParseResult parse_cli_args(const std::vector<std::string>& args);
    [[nodiscard]] static VjV7WiringConfig build_config_from_cli(const VjV7CliParseResult& cli);
    [[nodiscard]] static bool parse_preset_name(const std::string& name, VjV6InputPresetKind& out_kind) noexcept;

    // Maps a desktop raw input sample + active VjV6InputProfile into a VjV6InputFrameRequest.
    [[nodiscard]] static VjV6InputFrameRequest map_profile_input(
        const VjV6InputProfile& profile,
        const VjV7DesktopRawInputSample& raw
    ) noexcept;

    [[nodiscard]] const VjV7WiringConfig& config() const noexcept { return config_; }
    [[nodiscard]] const VjV6InputProfile& active_profile() const noexcept { return active_profile_; }
    [[nodiscard]] bool is_shadow_mode() const noexcept { return config_.shadow_mode; }
    [[nodiscard]] bool is_healthy() const noexcept { return watchdog_.is_healthy() && !strict_fault_latched_; }

    void configure(const VjV7WiringConfig& config);
    void reset() noexcept;

    void begin_frame(uint64_t frame_index, VjV3RenderBackend backend = VjV3RenderBackend::Vulkan13);

    [[nodiscard]] VjV7WiringFrameReport step_frame(
        uint64_t frame_index,
        const VjV7DesktopRawInputSample& raw_input,
        int16_t* stereo_pcm,
        size_t stereo_frame_count,
        bool audio_underrun,
        uint32_t indirect_branch_pc,
        uint32_t os_recv_spin_depth,
        uint32_t active_ax_voices,
        uint32_t ax_underrun_events,
        VjV3RenderBackend backend = VjV3RenderBackend::Vulkan13
    );

    void record_dvd_enqueue(uint32_t request_id, uint32_t byte_length);
    void record_dvd_complete(uint32_t request_id);
    void register_fiber(uint32_t fiber_id, uint32_t entry_pc);
    void record_fiber_tick(uint32_t fiber_id);

    [[nodiscard]] VjV6LiveHostBridge& bridge() noexcept { return bridge_; }
    [[nodiscard]] const VjV6LiveHostBridge& bridge() const noexcept { return bridge_; }
    [[nodiscard]] VjV6FiberDvdWatchdog& watchdog() noexcept { return watchdog_; }
    [[nodiscard]] const VjV6FiberDvdWatchdog& watchdog() const noexcept { return watchdog_; }

    // Exports unified JSON diagnostic object for --mcp-stdio runtime_diag.
    [[nodiscard]] std::string export_mcp_diag_json() const;

private:
    VjV7WiringConfig config_{};
    VjV6InputProfile active_profile_{};
    VjV6LiveHostBridge bridge_{};
    VjV6FiberDvdWatchdog watchdog_{};
    uint64_t last_frame_index_ = 0ull;
    bool strict_fault_latched_ = false;
};

} // namespace vj

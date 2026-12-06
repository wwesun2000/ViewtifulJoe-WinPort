#pragma once

#include <array>
#include <cstdint>
#include <string>

namespace vj {

// Top-Level Desktop Playability Controller (VjV9).
// Default Read-Only Shadow Mode; requires explicit --desktop-playable opt-in for active host interventions.
// Strictly zero <windows.h> in header.

enum class VjV9SessionMode : uint8_t {
    ReadOnlyShadow = 0u,
    DesktopPlayableOptIn = 1u
};

enum class VjV9RegionProfile : uint8_t {
    Unknown = 0u,
    NtscJ_GVFJ08 = 1u,
    NtscU_GVFE08 = 2u,
    Pal_GVFP08 = 3u
};

struct VjV9ControllerConfig {
    VjV9SessionMode mode = VjV9SessionMode::ReadOnlyShadow;
    bool vulkan_backend = true;
    std::string aspect = "16:9";
    std::string locale = "zh-CN";
    uint32_t target_fps = 60u;
    uint32_t audio_target_fill_frames = 1600u;
    std::string iso_path; // Rule 1: empty by default
};

struct VjV9FrameTickInput {
    uint64_t frame_index = 0ull;
    uint32_t g_sys_vfx_bitmask = 0u;
    float camera_fovy_deg = 50.0f;
    uint32_t current_audio_fill_frames = 1600u;
    bool quick_save_pressed = false;
    bool quick_load_pressed = false;
    uint8_t quick_slot_index = 0u;
};

struct VjV9FrameTickOutput {
    uint64_t frame_index = 0ull;
    bool shadow_mode_active = true;
    bool mem1_writes_permitted = false;
    double pacer_audio_rate_ratio = 1.0;
    bool quick_save_handled = false;
    bool quick_load_handled = false;
    uint8_t active_quick_slot = 0u;
    VjV9RegionProfile active_region = VjV9RegionProfile::Unknown;
    std::string status_line;
};

class VjV9DesktopPlayabilityController {
public:
    explicit VjV9DesktopPlayabilityController(const VjV9ControllerConfig& cfg = VjV9ControllerConfig{});

    // Parses CLI flag --desktop-playable cleanly without touching Guest MEM1 by default.
    [[nodiscard]] static VjV9ControllerConfig parse_cli_flags(int argc, const char* const* argv);

    // Identifies region profile from 64-byte GameCube disc header fingerprint.
    [[nodiscard]] bool bind_disc_header_fingerprint(const uint8_t* header64, size_t len) noexcept;

    // Executes one deterministic desktop session tick (wiring + frame pacer + audio drift + savestate).
    [[nodiscard]] VjV9FrameTickOutput step_desktop_frame(const VjV9FrameTickInput& input);

    [[nodiscard]] bool is_shadow_mode() const noexcept { return cfg_.mode == VjV9SessionMode::ReadOnlyShadow; }
    [[nodiscard]] VjV9RegionProfile region() const noexcept { return region_; }
    [[nodiscard]] uint64_t ticks_executed() const noexcept { return ticks_; }
    [[nodiscard]] bool has_saved_slot(uint8_t slot) const noexcept;

    void reset() noexcept;

private:
    VjV9ControllerConfig cfg_{};
    VjV9RegionProfile region_ = VjV9RegionProfile::Unknown;
    uint64_t ticks_ = 0ull;
    double pi_integral_ = 0.0;
    std::array<bool, 10> quick_slots_occupied_{};
};

} // namespace vj

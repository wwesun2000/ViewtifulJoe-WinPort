#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "launcher/vj_v13_cleanroom_launcher_settings.hpp"
#include "runtime/vj_v13_cleanroom_savestate_base.hpp"
#include "runtime/vj_v13_vulkan_host_wiring.hpp"

namespace vj {

// VjV14 Vulkan 1.3 Desktop Runtime Integrator (DEC-051 / DEC-004).
// Composes VjV13VulkanHostWiring, ngc::NgcCleanroomSavestateBase, and
// ngc::NgcCleanroomLauncherSettings into a single static desktop session coordinator.
// Strictly zero <windows.h> includes, zero animations/timers, zero hardcoded game IDs.

struct VjV14SessionConfig {
    ngc::NgcGameProfile game_profile{};
    std::vector<std::string> supported_game_ids;
    std::string savestate_directory;
    std::string settings_file_path;
    uint32_t ring_slot_count = ngc::kNgcCleanroomDefaultSlotCount;
    uint64_t quick_save_cooldown_frames = kVjV13DefaultQuickSaveCooldownFrames;
    bool enforce_vulkan_primary = true;  // Normalize the stored preference to Vulkan.
};

struct VjV14SessionFrameInput {
    VjV13HostFrameInput host_input{};
    const ngc::NgcSavestateSnapshot* live_snapshot = nullptr;
    std::vector<uint8_t>* target_live_mem1 = nullptr;
    bool apply_live_restore = false;
    const float* audio_samples = nullptr;
    std::size_t audio_sample_count = 0u;
    bool soft_limiter_engaged = true;
};

struct VjV14SavestateOpSummary {
    bool quick_save_attempted = false;
    bool quick_save_succeeded = false;
    bool quick_save_cooldown_blocked = false;
    ngc::NgcSavestateError save_error = ngc::NgcSavestateError::Ok;
    uint32_t saved_slot = 0u;
    uint64_t saved_fnv1a64 = 0ull;

    bool quick_load_attempted = false;
    bool quick_load_succeeded = false;
    ngc::NgcSavestateError load_error = ngc::NgcSavestateError::Ok;
    uint32_t loaded_slot = 0u;
    uint64_t loaded_fnv1a64 = 0ull;
    bool live_mem1_mutated = false;
};

struct VjV14RuntimeSessionSnapshot {
    uint64_t frame_index = 0ull;
    VjV13RenderBackend active_backend = VjV13RenderBackend::Vulkan13;
    VjV13AspectPreset active_aspect = VjV13AspectPreset::Widescreen16x9;
    bool borderless_fullscreen = false;
    bool diag_strip_visible = false;
    bool settings_loaded_from_disk = false;
    bool settings_valid = true;

    ngc::NgcLauncherSettingsData launcher_settings{};
    VjV13HotkeyFrameEvents hotkey_events{};
    VjV13VfxExpansionParams vfx_expansion{};
    VjV13PacerDiag pacer_diag{};
    double next_wait_us = 0.0;
    VjV13AudioDiagSummary audio_diag{};
    VjV14SavestateOpSummary savestate_op{};
    std::string static_diag_strip;
};

class VjV14VulkanRuntimeIntegrator {
public:
    explicit VjV14VulkanRuntimeIntegrator(VjV14SessionConfig config);

    [[nodiscard]] static ngc::NgcAspectMode to_launcher_aspect(VjV13AspectPreset preset) noexcept;
    [[nodiscard]] static VjV13AspectPreset to_host_aspect(ngc::NgcAspectMode mode) noexcept;

    // Starts from validated settings or clean defaults. Returns false if a
    // settings file exists but could not be read or validated.
    [[nodiscard]] bool initialize_session();

    // Persists current static launcher settings to config.settings_file_path.
    [[nodiscard]] bool persist_settings() const;

    // Advances one desktop session frame:
    // - Accumulates AX soft-limiter audio telemetry
    // - Polls F5/F9/F10/F11/F12 hotkeys and computes VFX widescreen expansion + 59.94 Hz pacer wait
    // - Routes F5 quick-save and F9 quick-load directly through NgcCleanroomSavestateBase
    // - Synchronizes F10 aspect changes into launcher settings and formats F12 static HUD strip
    [[nodiscard]] VjV14RuntimeSessionSnapshot step_session_frame(const VjV14SessionFrameInput& input);

    [[nodiscard]] const VjV14RuntimeSessionSnapshot& last_snapshot() const noexcept {
        return last_snapshot_;
    }

    [[nodiscard]] const ngc::NgcLauncherSettingsData& settings() const noexcept {
        return active_settings_;
    }

    [[nodiscard]] const VjV13VulkanHostWiring& host_wiring() const noexcept {
        return host_wiring_;
    }

    [[nodiscard]] const ngc::NgcCleanroomSavestateBase& savestate_base() const noexcept {
        return savestate_base_;
    }

    [[nodiscard]] bool is_initialized() const noexcept { return initialized_; }

    void reset_session() noexcept;

private:
    VjV14SessionConfig config_;
    ngc::NgcCleanroomSavestateBase savestate_base_;
    VjV13VulkanHostWiring host_wiring_;
    ngc::NgcCleanroomLauncherSettings settings_validator_;
    ngc::NgcLauncherSettingsData active_settings_{};
    VjV14RuntimeSessionSnapshot last_snapshot_{};
    bool initialized_ = false;
    bool settings_loaded_from_disk_ = false;
    bool settings_valid_ = true;
};

}  // namespace vj

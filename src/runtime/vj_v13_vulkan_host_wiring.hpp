#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace vj {

// VjV13 Vulkan 1.3 Host Wiring Bridge (DEC-051).
// Unifies V-Watch VFX widescreen guard, zero-motion desktop HUD hotkeys (DEC-004),
// NTSC 59.94 Hz drift-compensating frame pacer, and AX soft-limiter audio telemetry.
// Strictly zero <windows.h> includes. Strictly zero animations or timers.

inline constexpr uint32_t kVjV13BitVfxSlow = 0x00000001u;
inline constexpr uint32_t kVjV13BitVfxMach = 0x00000002u;
inline constexpr uint32_t kVjV13BitVfxZoom = 0x00000004u;
inline constexpr uint32_t kVjV13GxTexFmtIA8 = 3u;
inline constexpr float kVjV13BaseAspect43 = 4.0f / 3.0f;

inline constexpr uint8_t kVjV13QuickSlotCount = 4u;
inline constexpr uint64_t kVjV13DefaultQuickSaveCooldownFrames = 30ull;

// Exact NTSC 59.94 Hz field period: 1,000,000 * 1001 / 60000 us = 16683.333333... us
inline constexpr double kVjV13NtscFieldPeriodUs = 1001000.0 / 60.0;
inline constexpr double kVjV13MaxOvershootClampUs = 4000.0;

enum class VjV13RenderBackend : uint8_t {
    Vulkan13 = 0u,
    Direct3D11Frozen = 1u
};

enum class VjV13AspectPreset : uint8_t {
    Widescreen16x9 = 0u,
    Ultrawide21x9 = 1u,
    Standard4x3 = 2u
};

enum class VjV13VWatchMode : uint8_t {
    None = 0u,
    Slow = 1u,
    MachSpeed = 2u,
    ZoomIn = 3u
};

struct VjV13DrawPassDesc {
    bool is_ortho = true;
    bool blended = true;
    bool subtractive_blend = false;
    bool depth_test_enabled = false;
    bool is_hud_element = false;
    uint32_t vfx_bitmask = 0u;
    uint32_t gx_tex_format = 0u;
    uint16_t texture_width = 0u;
    uint16_t texture_height = 0u;
    float min_nx = -1.0f;
    float max_nx = 1.0f;
    float min_ny = -1.0f;
    float max_ny = 1.0f;
    float avg_alpha = 1.0f;
};

struct VjV13VfxExpansionParams {
    VjV13VWatchMode mode = VjV13VWatchMode::None;
    VjV13RenderBackend backend = VjV13RenderBackend::Vulkan13;
    float target_aspect = 16.0f / 9.0f;
    float aspect_scale_x = 1.0f;
    bool expand_to_full_width = false;
    bool preserve_43_hud_scale = true;
    bool preserve_cel_outline = true;
    bool is_zoom_ia8_spotlight = false;
    float expanded_min_nx = -1.0f;
    float expanded_max_nx = 1.0f;
    float expanded_min_ny = -1.0f;
    float expanded_max_ny = 1.0f;
};

struct VjV13HotkeyInputState {
    uint64_t frame_index = 0ull;
    bool key_f5_down = false;
    bool key_f9_down = false;
    bool key_f10_down = false;
    bool key_f11_down = false;
    bool key_f12_down = false;
    uint8_t selected_slot = 0u;
    bool gc_pad_passthrough_intact = true;
};

struct VjV13HotkeyFrameEvents {
    bool quick_save_requested = false;
    bool quick_save_cooldown_blocked = false;
    bool quick_load_requested = false;
    bool aspect_cycled = false;
    bool fullscreen_toggled = false;
    bool diag_strip_toggled = false;
    uint8_t active_slot = 0u;
    VjV13AspectPreset active_aspect = VjV13AspectPreset::Widescreen16x9;
    bool borderless_fullscreen = false;
    bool diag_strip_visible = false;
};

struct VjV13AudioDiagSummary {
    uint64_t total_samples = 0ull;
    uint64_t nonzero_samples = 0ull;
    uint64_t clipped_samples = 0ull;
    uint64_t non_finite_samples = 0ull;
    float peak_abs = 0.0f;
    bool soft_limiter_active = false;
    bool soft_limiter_verified = false;
};

struct VjV13PacerDiag {
    double target_period_us = kVjV13NtscFieldPeriodUs;
    double ewma_overshoot_us = 0.0;
    double phase_error_us = 0.0;
    double last_wait_us = 0.0;
    uint64_t paced_frames = 0ull;
};

struct VjV13HostFrameInput {
    VjV13HotkeyInputState hotkeys{};
    VjV13DrawPassDesc active_vfx_pass{};
    float current_fps = 59.94f;
    double frame_work_us = 0.0;
    double last_sleep_requested_us = 0.0;
    double last_sleep_actual_us = 0.0;
    bool utf8_hud_labels = false;
};

struct VjV13HostFrameOutput {
    VjV13RenderBackend backend = VjV13RenderBackend::Vulkan13;
    VjV13HotkeyFrameEvents hotkey_events{};
    VjV13VfxExpansionParams vfx_expansion{};
    double next_wait_us = 0.0;
    std::string static_diag_strip;
};

class VjV13VulkanHostWiring {
public:
    explicit VjV13VulkanHostWiring(
        uint64_t quick_save_cooldown_frames = kVjV13DefaultQuickSaveCooldownFrames,
        uint8_t quick_slot_count = kVjV13QuickSlotCount) noexcept;

    void set_aspect_preset(VjV13AspectPreset preset) noexcept { aspect_preset_ = preset; }

    [[nodiscard]] static constexpr float resolve_aspect_ratio(VjV13AspectPreset preset) noexcept {
        switch (preset) {
            case VjV13AspectPreset::Widescreen16x9: return 16.0f / 9.0f;
            case VjV13AspectPreset::Ultrawide21x9: return 21.0f / 9.0f;
            case VjV13AspectPreset::Standard4x3: return 4.0f / 3.0f;
            default: return 16.0f / 9.0f;
        }
    }

    [[nodiscard]] static const char* aspect_label(VjV13AspectPreset preset) noexcept;
    [[nodiscard]] static const char* vwatch_label(VjV13VWatchMode mode) noexcept;
    [[nodiscard]] static VjV13VWatchMode classify_vwatch_mode(const VjV13DrawPassDesc& desc) noexcept;
    [[nodiscard]] static VjV13VfxExpansionParams compute_vfx_expansion(
        const VjV13DrawPassDesc& desc,
        VjV13AspectPreset aspect_preset) noexcept;

    [[nodiscard]] VjV13HotkeyFrameEvents poll_hotkeys(const VjV13HotkeyInputState& input) noexcept;

    // NTSC 59.94 Hz drift-compensating frame pacer: subtracts measured OS sleep overshoot
    // so steady Vulkan FIFO pacing converges cleanly below 16.75 ms.
    [[nodiscard]] double compute_next_wait_us(
        double frame_work_us,
        double last_sleep_requested_us = 0.0,
        double last_sleep_actual_us = 0.0) noexcept;

    // AX soft-limiter telemetry accumulator for MCP audio_diag reporting.
    VjV13AudioDiagSummary record_audio_block(
        const float* samples,
        std::size_t sample_count,
        bool soft_limiter_engaged = true) noexcept;

    [[nodiscard]] VjV13HostFrameOutput step_frame(const VjV13HostFrameInput& input);

    [[nodiscard]] std::string format_static_diag_strip(
        float fps,
        VjV13VWatchMode mode,
        bool utf8_labels = false) const;

    [[nodiscard]] VjV13AudioDiagSummary audio_diag() const noexcept { return audio_diag_; }
    [[nodiscard]] VjV13PacerDiag pacer_diag() const noexcept { return pacer_diag_; }
    [[nodiscard]] VjV13AspectPreset aspect_preset() const noexcept { return aspect_preset_; }
    [[nodiscard]] bool borderless_fullscreen() const noexcept { return borderless_fullscreen_; }
    [[nodiscard]] bool diag_strip_visible() const noexcept { return diag_strip_visible_; }
    [[nodiscard]] uint8_t active_slot() const noexcept { return active_slot_; }

    void reset_audio_diag() noexcept;
    void reset_pacer() noexcept;
    void reset_all() noexcept;

private:
    uint64_t quick_save_cooldown_frames_ = kVjV13DefaultQuickSaveCooldownFrames;
    uint8_t quick_slot_count_ = kVjV13QuickSlotCount;
    uint64_t last_quick_save_frame_ = 0ull;
    bool has_saved_once_ = false;

    bool prev_f5_ = false;
    bool prev_f9_ = false;
    bool prev_f10_ = false;
    bool prev_f11_ = false;
    bool prev_f12_ = false;

    uint8_t active_slot_ = 0u;
    VjV13AspectPreset aspect_preset_ = VjV13AspectPreset::Widescreen16x9;
    bool borderless_fullscreen_ = false;
    bool diag_strip_visible_ = false;

    VjV13PacerDiag pacer_diag_{};
    bool has_overshoot_sample_ = false;

    VjV13AudioDiagSummary audio_diag_{};
};

}  // namespace vj

#pragma once

#include <cstdint>
#include <string>

namespace vj {

// VjV12 Desktop Playability Static HUD Bar & Quick-Hotkey State Machine.
// Strictly zero Win32 platform headers. Strictly zero animations/timers (DEC-004).

inline constexpr uint8_t kVjV12QuickSlotCount = 4u;
inline constexpr uint64_t kVjV12DefaultQuickSaveCooldownFrames = 30ull;

enum class VjV12AspectMode : uint8_t {
    Aspect16x9 = 0u,
    Aspect21x9 = 1u,
    Aspect4x3 = 2u
};

enum class VjV12BackendKind : uint8_t {
    Vulkan13 = 0u,
    Direct3D11 = 1u
};

enum class VjV12VWatchStatus : uint8_t {
    Standby = 0u,
    Slow = 1u,
    MachSpeed = 2u,
    ZoomIn = 3u
};

struct VjV12HotkeyInputState {
    uint64_t frame_index = 0ull;
    bool key_f5_down = false;
    bool key_f9_down = false;
    bool key_f10_down = false;
    bool key_f11_down = false;
    bool key_f12_down = false;
    uint8_t selected_slot = 0u;
    bool gc_pad_passthrough_intact = true;
};

struct VjV12HudTelemetrySnapshot {
    VjV12BackendKind backend = VjV12BackendKind::Vulkan13;
    float fps = 59.94f;
    VjV12VWatchStatus vwatch_status = VjV12VWatchStatus::Standby;
};

struct VjV12HudSafeBox {
    uint32_t x = 0u;
    uint32_t y = 0u;
    uint32_t width = 0u;
    uint32_t height = 0u;
    bool clamped = false;
};

struct VjV12HotkeyFrameEvents {
    bool quick_save_requested = false;
    bool quick_save_cooldown_blocked = false;
    bool quick_load_requested = false;
    bool aspect_cycled = false;
    bool fullscreen_toggled = false;
    bool diag_strip_toggled = false;
    uint8_t active_slot = 0u;
    VjV12AspectMode active_aspect = VjV12AspectMode::Aspect16x9;
    bool borderless_fullscreen = false;
    bool diag_strip_visible = false;
};

class VjV12DesktopHudHotkeys {
public:
    explicit VjV12DesktopHudHotkeys(
        uint64_t quick_save_cooldown_frames = kVjV12DefaultQuickSaveCooldownFrames) noexcept;

    [[nodiscard]] VjV12HotkeyFrameEvents poll_hotkeys(const VjV12HotkeyInputState& input) noexcept;

    [[nodiscard]] std::string format_static_diag_strip(
        const VjV12HudTelemetrySnapshot& telemetry,
        bool utf8_labels = false) const;

    [[nodiscard]] static VjV12HudSafeBox compute_static_strip_safe_box(
        uint32_t viewport_width,
        uint32_t viewport_height,
        uint32_t desired_width,
        uint32_t desired_height,
        uint32_t margin_px = 12u) noexcept;

    [[nodiscard]] static const char* aspect_mode_label(VjV12AspectMode mode) noexcept;
    [[nodiscard]] static const char* backend_label(VjV12BackendKind backend) noexcept;
    [[nodiscard]] static const char* vwatch_label(VjV12VWatchStatus status) noexcept;

    [[nodiscard]] VjV12AspectMode aspect_mode() const noexcept { return aspect_mode_; }
    [[nodiscard]] bool borderless_fullscreen() const noexcept { return borderless_fullscreen_; }
    [[nodiscard]] bool diag_strip_visible() const noexcept { return diag_strip_visible_; }
    [[nodiscard]] uint8_t active_slot() const noexcept { return active_slot_; }
    void reset() noexcept;

private:
    uint64_t quick_save_cooldown_frames_ = kVjV12DefaultQuickSaveCooldownFrames;
    uint64_t last_quick_save_frame_ = 0ull;
    bool has_saved_once_ = false;

    bool prev_f5_ = false;
    bool prev_f9_ = false;
    bool prev_f10_ = false;
    bool prev_f11_ = false;
    bool prev_f12_ = false;

    uint8_t active_slot_ = 0u;
    VjV12AspectMode aspect_mode_ = VjV12AspectMode::Aspect16x9;
    bool borderless_fullscreen_ = false;
    bool diag_strip_visible_ = false;
};

} // namespace vj

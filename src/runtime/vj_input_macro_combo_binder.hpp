#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room PC Accessibility Input Macro,
// Hold-vs-Toggle VFX Latch, Stick Sensitivity Curve & Multi-Profile Binder
// Standalone C++20; uses distinct MacroBind* identifiers.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>

namespace vj::runtime {

// Standard GameCube PAD button bitmasks
inline constexpr uint16_t kMacroBindBtnZ = 0x0010u;
inline constexpr uint16_t kMacroBindBtnR = 0x0020u;
inline constexpr uint16_t kMacroBindBtnL = 0x0040u;

enum class MacroBindTriggerMode : uint8_t {
    Hold = 0u,
    Toggle = 1u
};

struct MacroBindPadState {
    uint16_t buttons = 0u;
    float stick_x = 0.0f;    // [-1.0, 1.0]
    float stick_y = 0.0f;    // [-1.0, 1.0]
    float c_stick_x = 0.0f;  // [-1.0, 1.0]
    float c_stick_y = 0.0f;  // [-1.0, 1.0]
    uint8_t trigger_l = 0u;  // [0..255] (Slow VFX)
    uint8_t trigger_r = 0u;  // [0..255] (Mach Speed VFX)
    bool macro_zoom_slow = false;
};

struct MacroBindProfile {
    std::string name = "default";
    MacroBindTriggerMode slow_mode = MacroBindTriggerMode::Hold;
    MacroBindTriggerMode mach_mode = MacroBindTriggerMode::Hold;
    MacroBindTriggerMode zoom_mode = MacroBindTriggerMode::Hold;
    bool enable_zoom_slow_macro = true;
    float stick_deadzone = 0.12f;
    float stick_exponent = 1.6f; // 1.0 = linear, >1.0 = finer center control
    uint8_t trigger_threshold = 128u;
};

struct MacroBindLatchState {
    bool slow_latched = false;
    bool mach_latched = false;
    bool zoom_latched = false;
    bool prev_slow_raw = false;
    bool prev_mach_raw = false;
    bool prev_zoom_raw = false;
};

class VjInputMacroComboBinder {
public:
    VjInputMacroComboBinder();

    void reset_latches() noexcept;

    // ---- Profile Management & Hot-Swap ----
    void add_or_update_profile(const MacroBindProfile& profile);
    bool select_profile(const std::string& name);
    [[nodiscard]] const MacroBindProfile& active_profile() const noexcept { return active_profile_; }
    [[nodiscard]] size_t profile_count() const noexcept { return profiles_.size(); }

    // ---- Stick Curve & Frame Transformation ----
    [[nodiscard]] static float apply_stick_curve(
        float raw_axis,
        float deadzone,
        float exponent
    ) noexcept;

    [[nodiscard]] MacroBindPadState process_frame(const MacroBindPadState& raw_input) noexcept;

    [[nodiscard]] const MacroBindLatchState& latch_state() const noexcept { return latch_; }

    // ---- Safe INI Profile Serialization ----
    [[nodiscard]] static std::string serialize_profile(const MacroBindProfile& profile);
    [[nodiscard]] static bool deserialize_profile(const std::string& text, MacroBindProfile& out_profile);

private:
    MacroBindProfile active_profile_{};
    MacroBindLatchState latch_{};
    std::unordered_map<std::string, MacroBindProfile> profiles_;
};

} // namespace vj::runtime

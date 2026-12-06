#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vj::launcher {

// Strictly static input remap & curve calibration model (DEC-004 compliant: zero timers/animations)

enum class GcAction : uint8_t {
    JumpA         = 0u,
    BombB         = 1u,
    KickX         = 2u,
    PunchY        = 3u,
    ZoomZ         = 4u,
    SlowL         = 5u,
    MachR         = 6u,
    Start         = 7u,
    DPadUp        = 8u,
    DPadDown      = 9u,
    DPadLeft      = 10u,
    DPadRight     = 11u,
    Count         = 12u
};

enum class InputPresetKind : uint8_t {
    TypeA_Classic = 0u,
    TypeB_Swapped = 1u,
    TypeC_Modern  = 2u,
    Custom        = 3u
};

enum class DeadzoneShape : uint8_t {
    Radial = 0u,
    Axial  = 1u
};

struct StickCurveConfig {
    DeadzoneShape shape             = DeadzoneShape::Radial;
    float         inner_deadzone    = 0.15f; // [0.0, 0.5]
    float         outer_deadzone    = 0.95f; // [0.6, 1.0]
    float         response_exponent = 1.0f;  // [0.5, 3.0]
};

struct TriggerCurveConfig {
    float actuation_threshold  = 0.18f; // VFX Slow / Mach digital onset threshold [0.05, 0.9]
    float full_press_threshold = 0.92f; // [0.5, 1.0]
    float curve_gamma          = 1.0f;  // [0.5, 2.5]
};

struct StickSample {
    float x      = 0.0f;
    float y      = 0.0f;
    bool  active = false;
};

struct TriggerSample {
    float analog          = 0.0f;
    bool  digital_pressed = false;
};

struct ActionBinding {
    GcAction action      = GcAction::JumpA;
    uint32_t keyboard_vk = 0u;
    uint32_t xinput_code = 0u;
};

struct BindConflict {
    bool     is_xinput = false;
    uint32_t host_code = 0u;
    GcAction action_a  = GcAction::JumpA;
    GcAction action_b  = GcAction::JumpA;
};

class ControllerRemapModel {
public:
    ControllerRemapModel() noexcept;

    void apply_preset(InputPresetKind preset) noexcept;
    [[nodiscard]] InputPresetKind active_preset() const noexcept { return preset_; }

    bool set_keyboard_bind(GcAction action, uint32_t vk_code) noexcept;
    bool set_xinput_bind(GcAction action, uint32_t xinput_code) noexcept;
    bool swap_bindings(GcAction a, GcAction b, bool is_xinput) noexcept;
    [[nodiscard]] ActionBinding binding_for(GcAction action) const noexcept;

    [[nodiscard]] std::vector<BindConflict> detect_conflicts() const;
    [[nodiscard]] bool has_conflicts() const { return !detect_conflicts().empty(); }

    void set_stick_curve(const StickCurveConfig& cfg) noexcept;
    void set_trigger_curve(const TriggerCurveConfig& cfg) noexcept;
    [[nodiscard]] const StickCurveConfig& stick_curve() const noexcept { return stick_cfg_; }
    [[nodiscard]] const TriggerCurveConfig& trigger_curve() const noexcept { return trigger_cfg_; }

    // Pure math stick & VFX trigger evaluators
    [[nodiscard]] static StickSample evaluate_stick(float raw_x, float raw_y, const StickCurveConfig& cfg) noexcept;
    [[nodiscard]] static TriggerSample evaluate_trigger(float raw_value, const TriggerCurveConfig& cfg) noexcept;

    // Deterministic text preset serialization & deserialization
    [[nodiscard]] std::string serialize_text() const;
    bool deserialize_text(std::string_view text);

    [[nodiscard]] static const char* action_name(GcAction action) noexcept;
    [[nodiscard]] static const char* preset_name(InputPresetKind preset) noexcept;

private:
    static constexpr size_t kActionCount = static_cast<size_t>(GcAction::Count);

    InputPresetKind                      preset_ = InputPresetKind::TypeA_Classic;
    std::array<ActionBinding, kActionCount> bindings_{};
    StickCurveConfig                     stick_cfg_{};
    TriggerCurveConfig                   trigger_cfg_{};
};

} // namespace vj::launcher

#pragma once

#include <cstdint>
#include <string_view>

namespace vj::decompiled {

// Verified PAD button bits from re_anchors_phase4_gameplay.json
inline constexpr uint16_t kPadButtonZoom  = 0x0010u; // Z
inline constexpr uint16_t kPadButtonMach  = 0x0020u; // R
inline constexpr uint16_t kPadButtonSlow  = 0x0040u; // L
inline constexpr uint16_t kPadButtonPunch = 0x0100u; // A
inline constexpr uint16_t kPadButtonKick  = 0x0200u; // B

// Screen VFX bitmask flags corresponding to g_sys+0xAB8
inline constexpr uint32_t kVfxMaskNone      = 0x00u;
inline constexpr uint32_t kVfxMaskSlow      = 0x01u;
inline constexpr uint32_t kVfxMaskMachSpeed = 0x02u;
inline constexpr uint32_t kVfxMaskZoomIn    = 0x04u;
inline constexpr uint32_t kVfxMaskFilmFrame = 0x08u;

enum class VfxMode : uint8_t {
    Normal    = 0u,
    Slow      = 1u,
    MachSpeed = 2u,
    ZoomIn    = 3u,
    SlowZoom  = 4u,
    MachZoom  = 5u
};

enum class DodgeDirection : uint8_t {
    None = 0u,
    High = 1u,
    Low  = 2u
};

enum class AttackHeight : uint8_t {
    None = 0u,
    High = 1u,
    Low  = 2u
};

struct VfxCombatConfig {
    float gauge_capacity = 100.0f;
    float drain_slow_per_frame = 0.45f;
    float drain_mach_per_frame = 0.40f;
    float drain_zoom_per_frame = 0.35f;
    float drain_combo_extra_per_frame = 0.20f;
    float regen_normal_per_frame = 0.55f;
    float regen_burnout_per_frame = 0.30f;
    float burnout_recovery_ratio = 0.35f;
    float burnout_damage_multiplier = 1.50f;
    float dodge_gauge_refill = 8.0f;
    uint32_t burnout_lockout_frames = 45u;
    uint32_t counter_window_frames = 24u;
    float fixed_dt_seconds = 1.0f / 60.0f;
};

struct CombatFrameInput {
    uint16_t pad_held = 0u;
    uint16_t pad_trig = 0u;
    DodgeDirection dodge_input = DodgeDirection::None;
    AttackHeight incoming_attack = AttackHeight::None;
    float incoming_base_damage = 10.0f;
};

struct CombatFrameResult {
    uint64_t frame_index = 0u;
    VfxMode active_mode = VfxMode::Normal;
    uint32_t vfx_bitmask = kVfxMaskNone;
    float time_dilation = 1.0f;
    float gauge_remaining = 0.0f;
    bool burned_out = false;
    bool burnout_triggered_this_frame = false;
    bool burnout_recovered_this_frame = false;
    bool dodge_succeeded = false;
    bool counter_window_active = false;
    bool counter_hit_triggered = false;
    uint32_t consecutive_dodges = 0u;
    float damage_taken_this_frame = 0.0f;
    float strike_damage_dealt = 0.0f;
    uint32_t v_points_awarded = 0u;
};

[[nodiscard]] std::string_view vfx_mode_to_string(VfxMode mode) noexcept;
[[nodiscard]] float vfx_time_dilation_scalar(VfxMode mode) noexcept;
[[nodiscard]] uint32_t vfx_mode_to_bitmask(VfxMode mode) noexcept;
[[nodiscard]] float vfx_strike_damage_multiplier(VfxMode mode) noexcept;
[[nodiscard]] bool is_valid_dodge(AttackHeight incoming, DodgeDirection dodge) noexcept;

class VfxCombatSim {
public:
    VfxCombatSim() noexcept;
    explicit VfxCombatSim(const VfxCombatConfig& config) noexcept;

    void reset() noexcept;
    void set_gauge_level(uint8_t level) noexcept;
    void force_gauge(float value) noexcept;

    [[nodiscard]] CombatFrameResult step_frame(const CombatFrameInput& input) noexcept;

    [[nodiscard]] const VfxCombatConfig& config() const noexcept { return config_; }
    [[nodiscard]] VfxMode active_mode() const noexcept { return active_mode_; }
    [[nodiscard]] float gauge() const noexcept { return gauge_; }
    [[nodiscard]] float gauge_capacity() const noexcept { return config_.gauge_capacity; }
    [[nodiscard]] bool is_burned_out() const noexcept { return burned_out_; }
    [[nodiscard]] uint32_t burnout_frames_remaining() const noexcept { return burnout_frames_remaining_; }
    [[nodiscard]] uint32_t counter_frames_remaining() const noexcept { return counter_frames_remaining_; }
    [[nodiscard]] uint32_t consecutive_dodges() const noexcept { return consecutive_dodges_; }
    [[nodiscard]] uint64_t total_frames() const noexcept { return total_frames_; }
    [[nodiscard]] double world_sim_time_seconds() const noexcept { return world_sim_time_seconds_; }
    [[nodiscard]] uint64_t total_v_points() const noexcept { return total_v_points_; }

private:
    [[nodiscard]] VfxMode resolve_requested_mode(uint16_t pad_held) const noexcept;
    [[nodiscard]] float drain_rate_for_mode(VfxMode mode) const noexcept;
    void clamp_gauge() noexcept;

    VfxCombatConfig config_{};
    float base_capacity_ = 100.0f;
    float gauge_ = 100.0f;
    VfxMode active_mode_ = VfxMode::Normal;
    bool burned_out_ = false;
    uint32_t burnout_frames_remaining_ = 0u;
    uint32_t counter_frames_remaining_ = 0u;
    uint32_t consecutive_dodges_ = 0u;
    uint64_t total_frames_ = 0u;
    double world_sim_time_seconds_ = 0.0;
    uint64_t total_v_points_ = 0u;
};

} // namespace vj::decompiled

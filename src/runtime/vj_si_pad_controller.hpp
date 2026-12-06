#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Dolphin SI 4-Port Controller Polling,
// Octagonal PADClamp, Button Edge State Machine & Rumble Motor Queue
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct SiPadCtrl* identifiers so it coexists cleanly with
// vj_dolphin_vi_exi_si.hpp, vj_input_mapper.hpp, and vj_decomp_abi_types.hpp.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <span>

namespace vj::runtime {

inline constexpr uint8_t  kSiPadCtrlPortCount       = 4u;
inline constexpr size_t   kSiPadCtrlPadStatusBytes  = 12u;
inline constexpr size_t   kSiPadCtrlPort0MirrorSize = 16u; // held, trig, release, repeat (4 x BE u32)

enum class SiPadCtrlError : int8_t {
    None         = 0,
    NoController = -1,
    NotReady     = -2,
    Transfer     = -3
};

enum class SiPadCtrlMotorCmd : uint8_t {
    Stop     = 0u,
    Rumble   = 1u,
    StopHard = 2u
};

struct SiPadCtrlClampRegion {
    uint8_t min_trigger  = 30u;
    uint8_t max_trigger  = 180u;
    int8_t  min_stick    = 15;
    int8_t  max_stick    = 72;
    int8_t  xy_stick     = 40;
    int8_t  min_substick = 15;
    int8_t  max_substick = 59;
    int8_t  xy_substick  = 31;
};

struct SiPadCtrlRepeatConfig {
    uint16_t initial_delay_frames = 20u;
    uint16_t repeat_period_frames = 4u;
};

struct SiPadCtrlRawInput {
    uint16_t buttons    = 0u;
    uint8_t  stick_x    = 128u;
    uint8_t  stick_y    = 128u;
    uint8_t  substick_x = 128u;
    uint8_t  substick_y = 128u;
    uint8_t  trigger_l  = 0u;
    uint8_t  trigger_r  = 0u;
    uint8_t  analog_a   = 0u;
    uint8_t  analog_b   = 0u;
};

struct SiPadCtrlOrigin {
    uint8_t stick_x    = 128u;
    uint8_t stick_y    = 128u;
    uint8_t substick_x = 128u;
    uint8_t substick_y = 128u;
    uint8_t trigger_l  = 0u;
    uint8_t trigger_r  = 0u;
    bool    calibrated = false;
};

struct SiPadCtrlStatus {
    uint16_t       buttons       = 0u;
    int8_t         stick_x       = 0;
    int8_t         stick_y       = 0;
    int8_t         substick_x    = 0;
    int8_t         substick_y    = 0;
    uint8_t        trigger_left  = 0u;
    uint8_t        trigger_right = 0u;
    uint8_t        analog_a      = 0u;
    uint8_t        analog_b      = 0u;
    SiPadCtrlError err           = SiPadCtrlError::NoController;
    uint8_t        reserved      = 0u;
};

struct SiPadCtrlEdgeState {
    uint32_t held    = 0u;
    uint32_t trig    = 0u;
    uint32_t release = 0u;
    uint32_t repeat  = 0u;
};

struct SiPadCtrlMotorRequest {
    SiPadCtrlMotorCmd command         = SiPadCtrlMotorCmd::Stop;
    uint16_t          duration_frames = 0u; // 0 = indefinite until Stop/StopHard
};

struct SiPadCtrlMotorState {
    SiPadCtrlMotorCmd active_command   = SiPadCtrlMotorCmd::Stop;
    bool              motor_spinning   = false;
    uint16_t          remaining_frames = 0u;
    float             intensity        = 0.0f; // [0.0f .. 1.0f]
    uint64_t          commands_applied = 0ull;
    uint64_t          hard_stops       = 0ull;
};

struct SiPadCtrlPortSnapshot {
    bool                 connected     = false;
    uint64_t             poll_count    = 0ull;
    SiPadCtrlOrigin      origin{};
    SiPadCtrlStatus      raw_status{};
    SiPadCtrlStatus      clamped_status{};
    SiPadCtrlEdgeState   edges{};
    SiPadCtrlMotorState  motor{};
    size_t               queued_motors = 0u;
};

class VjSiPadController {
public:
    VjSiPadController() noexcept;

    void reset() noexcept;

    void set_clamp_region(const SiPadCtrlClampRegion& region) noexcept { clamp_region_ = region; }
    [[nodiscard]] const SiPadCtrlClampRegion& clamp_region() const noexcept { return clamp_region_; }

    void set_repeat_config(const SiPadCtrlRepeatConfig& cfg) noexcept { repeat_cfg_ = cfg; }
    [[nodiscard]] const SiPadCtrlRepeatConfig& repeat_config() const noexcept { return repeat_cfg_; }

    void set_rumble_decay_step(float decay_per_frame) noexcept;
    [[nodiscard]] float rumble_decay_step() const noexcept { return rumble_decay_step_; }

    // ---- Static Octagonal PADClamp & Big-Endian Serialization ----
    static void clamp_stick_octagonal(
        int8_t& px,
        int8_t& py,
        int8_t max_axis,
        int8_t xy_diag,
        int8_t min_deadzone
    ) noexcept;

    static uint8_t clamp_trigger_deadzone(
        uint8_t raw_value,
        uint8_t min_trigger,
        uint8_t max_trigger
    ) noexcept;

    static SiPadCtrlStatus apply_pad_clamp(
        const SiPadCtrlStatus& raw,
        const SiPadCtrlClampRegion& region
    ) noexcept;

    [[nodiscard]] static std::array<uint8_t, kSiPadCtrlPadStatusBytes> serialize_status_be(
        const SiPadCtrlStatus& st
    ) noexcept;

    // ---- 4-Port Connection, Origin Calibration & Input Feeding ----
    bool connect_port(uint8_t port) noexcept;
    bool disconnect_port(uint8_t port) noexcept;
    [[nodiscard]] bool is_connected(uint8_t port) const noexcept;

    bool set_raw_input(uint8_t port, const SiPadCtrlRawInput& input) noexcept;
    bool calibrate_origin(uint8_t port) noexcept;
    void calibrate_all_origins() noexcept;

    // ---- Polling & Edge State Machine ----
    bool poll_port(uint8_t port) noexcept;
    uint8_t poll_all() noexcept;

    // ---- Big-Endian MEM1 Mirroring Compatible with Port0PadView (GcPadStateView) ----
    // Writes 16 bytes (held, trig, release, repeat as 4 big-endian u32 words).
    bool mirror_edges_be(uint8_t port, std::span<uint8_t> out_16_bytes) const noexcept;
    bool mirror_edges_to_mem1(uint8_t port, std::span<uint8_t> mem1_buffer, size_t byte_offset) const noexcept;

    // ---- PADControlMotor Queue & Frame Decay Tracking ----
    bool enqueue_motor_command(uint8_t port, SiPadCtrlMotorCmd cmd, uint16_t duration_frames = 0u);
    bool control_motor_immediate(uint8_t port, SiPadCtrlMotorCmd cmd, uint16_t duration_frames = 0u);
    SiPadCtrlMotorState step_motor_frame(uint8_t port);
    void step_all_motors();

    // ---- Inspection ----
    [[nodiscard]] SiPadCtrlPortSnapshot port_snapshot(uint8_t port) const noexcept;
    [[nodiscard]] SiPadCtrlStatus clamped_status(uint8_t port) const noexcept;
    [[nodiscard]] SiPadCtrlEdgeState edge_state(uint8_t port) const noexcept;
    [[nodiscard]] uint64_t total_polls() const noexcept { return total_polls_; }

private:
    struct InternalPort {
        bool                              connected = false;
        uint64_t                          poll_count = 0ull;
        SiPadCtrlOrigin                   origin{};
        SiPadCtrlRawInput                 raw_input{};
        SiPadCtrlStatus                   raw_status{};
        SiPadCtrlStatus                   clamped_status{};
        SiPadCtrlEdgeState                edges{};
        std::array<uint16_t, 16u>         hold_frames{};
        SiPadCtrlMotorState               motor{};
        std::deque<SiPadCtrlMotorRequest> motor_queue{};
    };

    static int8_t clamp_signed_axis(int32_t delta) noexcept;
    static void write_be32(uint8_t* dst, uint32_t val) noexcept;
    void apply_motor_request(InternalPort& p, const SiPadCtrlMotorRequest& req) noexcept;

    SiPadCtrlClampRegion                            clamp_region_{};
    SiPadCtrlRepeatConfig                           repeat_cfg_{};
    float                                           rumble_decay_step_ = 0.25f;
    std::array<InternalPort, kSiPadCtrlPortCount>   ports_{};
    uint64_t                                        total_polls_       = 0ull;
};

} // namespace vj::runtime

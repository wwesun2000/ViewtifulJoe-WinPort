#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Runtime Host Lifecycle State Machine,
// Stalled-Frame Watchdog Supervisor & Ordered Shutdown Coordinator
// Standalone C++20; uses distinct HostLife* identifiers.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace vj::runtime {

enum class HostLifeState : uint8_t {
    Unloaded = 0u,
    Probing,
    Booted,
    Running,
    Paused,
    Resetting,
    Shutdown
};

struct HostLifeWatchdogEvent {
    uint64_t stalled_ms = 0ull;
    uint64_t last_frame_index = 0ull;
    uint64_t trip_count = 0ull;
};

struct HostLifeStats {
    HostLifeState state = HostLifeState::Unloaded;
    uint64_t valid_transitions = 0ull;
    uint64_t rejected_transitions = 0ull;
    uint64_t frame_heartbeats = 0ull;
    uint64_t stalled_ms = 0ull;
    uint64_t watchdog_trips = 0ull;
    uint64_t reset_count = 0ull;
    uint64_t shutdown_stages_run = 0ull;
};

using HostLifeWatchdogCb = std::function<void(const HostLifeWatchdogEvent&)>;
using HostLifeShutdownFn = std::function<void()>;

class VjHostLifecycleSupervisor {
public:
    explicit VjHostLifecycleSupervisor(uint64_t watchdog_timeout_ms = 3000ull) noexcept;

    [[nodiscard]] static bool is_valid_transition(HostLifeState from, HostLifeState to) noexcept;
    [[nodiscard]] static const char* state_name(HostLifeState st) noexcept;

    bool transition_to(HostLifeState next_state);
    bool pause() { return transition_to(HostLifeState::Paused); }
    bool resume() { return transition_to(HostLifeState::Running); }
    bool begin_reset();
    bool complete_reset_to_booted();
    bool shutdown();

    void set_watchdog_timeout_ms(uint64_t timeout_ms) noexcept;
    void set_watchdog_callback(HostLifeWatchdogCb cb) { watchdog_cb_ = std::move(cb); }

    // Records a completed frame while Running; resets stall timer. Returns false if not Running.
    bool record_frame_heartbeat(uint64_t frame_index) noexcept;

    // Advances watchdog clock by dt_ms while Running (frozen while Paused or non-Running).
    // Returns true if this tick tripped the watchdog.
    bool step_watchdog_ms(uint64_t dt_ms);

    // Registers a deterministic teardown stage (lower priority value runs first).
    void register_shutdown_stage(uint32_t priority, std::string name, HostLifeShutdownFn fn);

    [[nodiscard]] HostLifeState state() const noexcept { return state_; }
    [[nodiscard]] bool is_running() const noexcept { return state_ == HostLifeState::Running; }
    [[nodiscard]] bool is_paused() const noexcept { return state_ == HostLifeState::Paused; }
    [[nodiscard]] bool is_watchdog_tripped() const noexcept { return watchdog_tripped_; }
    [[nodiscard]] const std::vector<std::string>& executed_shutdown_order() const noexcept {
        return executed_shutdown_order_;
    }
    [[nodiscard]] HostLifeStats stats() const noexcept;

private:
    struct ShutdownStage {
        uint32_t priority = 0u;
        uint64_t seq = 0ull;
        std::string name;
        HostLifeShutdownFn fn;
    };

    HostLifeState state_ = HostLifeState::Unloaded;
    uint64_t watchdog_timeout_ms_ = 3000ull;
    uint64_t stalled_ms_ = 0ull;
    uint64_t last_frame_index_ = 0ull;
    bool watchdog_tripped_ = false;

    uint64_t valid_transitions_ = 0ull;
    uint64_t rejected_transitions_ = 0ull;
    uint64_t frame_heartbeats_ = 0ull;
    uint64_t watchdog_trips_ = 0ull;
    uint64_t reset_count_ = 0ull;
    uint64_t shutdown_seq_ = 0ull;

    HostLifeWatchdogCb watchdog_cb_{};
    std::vector<ShutdownStage> shutdown_stages_;
    std::vector<std::string> executed_shutdown_order_;
};

} // namespace vj::runtime

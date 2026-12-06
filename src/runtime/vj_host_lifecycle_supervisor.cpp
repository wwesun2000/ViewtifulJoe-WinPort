#include "runtime/vj_host_lifecycle_supervisor.hpp"

#include <algorithm>

namespace vj::runtime {

VjHostLifecycleSupervisor::VjHostLifecycleSupervisor(uint64_t watchdog_timeout_ms) noexcept
    : watchdog_timeout_ms_(watchdog_timeout_ms > 0ull ? watchdog_timeout_ms : 1000ull) {}

const char* VjHostLifecycleSupervisor::state_name(HostLifeState st) noexcept {
    switch (st) {
        case HostLifeState::Unloaded:  return "Unloaded";
        case HostLifeState::Probing:   return "Probing";
        case HostLifeState::Booted:    return "Booted";
        case HostLifeState::Running:   return "Running";
        case HostLifeState::Paused:    return "Paused";
        case HostLifeState::Resetting: return "Resetting";
        case HostLifeState::Shutdown:  return "Shutdown";
    }
    return "Unknown";
}

bool VjHostLifecycleSupervisor::is_valid_transition(HostLifeState from, HostLifeState to) noexcept {
    if (from == to) {
        return false;
    }
    switch (from) {
        case HostLifeState::Unloaded:
            return to == HostLifeState::Probing || to == HostLifeState::Shutdown;
        case HostLifeState::Probing:
            return to == HostLifeState::Booted || to == HostLifeState::Unloaded || to == HostLifeState::Shutdown;
        case HostLifeState::Booted:
            return to == HostLifeState::Running || to == HostLifeState::Resetting || to == HostLifeState::Shutdown;
        case HostLifeState::Running:
            return to == HostLifeState::Paused || to == HostLifeState::Resetting || to == HostLifeState::Shutdown;
        case HostLifeState::Paused:
            return to == HostLifeState::Running || to == HostLifeState::Resetting || to == HostLifeState::Shutdown;
        case HostLifeState::Resetting:
            return to == HostLifeState::Booted || to == HostLifeState::Shutdown;
        case HostLifeState::Shutdown:
            return false; // Terminal state
    }
    return false;
}

bool VjHostLifecycleSupervisor::transition_to(HostLifeState next_state) {
    if (!is_valid_transition(state_, next_state)) {
        rejected_transitions_ += 1ull;
        return false;
    }

    state_ = next_state;
    valid_transitions_ += 1ull;

    if (next_state == HostLifeState::Running) {
        stalled_ms_ = 0ull;
        watchdog_tripped_ = false;
    } else if (next_state == HostLifeState::Resetting) {
        stalled_ms_ = 0ull;
        watchdog_tripped_ = false;
        reset_count_ += 1ull;
    } else if (next_state == HostLifeState::Shutdown) {
        std::sort(
            shutdown_stages_.begin(),
            shutdown_stages_.end(),
            [](const ShutdownStage& a, const ShutdownStage& b) {
                if (a.priority != b.priority) return a.priority < b.priority;
                return a.seq < b.seq;
            }
        );
        executed_shutdown_order_.clear();
        for (const auto& stage : shutdown_stages_) {
            if (stage.fn) {
                stage.fn();
            }
            executed_shutdown_order_.push_back(stage.name);
        }
    }
    return true;
}

bool VjHostLifecycleSupervisor::begin_reset() {
    return transition_to(HostLifeState::Resetting);
}

bool VjHostLifecycleSupervisor::complete_reset_to_booted() {
    if (state_ != HostLifeState::Resetting) {
        rejected_transitions_ += 1ull;
        return false;
    }
    return transition_to(HostLifeState::Booted);
}

bool VjHostLifecycleSupervisor::shutdown() {
    return transition_to(HostLifeState::Shutdown);
}

void VjHostLifecycleSupervisor::set_watchdog_timeout_ms(uint64_t timeout_ms) noexcept {
    if (timeout_ms > 0ull) {
        watchdog_timeout_ms_ = timeout_ms;
    }
}

bool VjHostLifecycleSupervisor::record_frame_heartbeat(uint64_t frame_index) noexcept {
    if (state_ != HostLifeState::Running) {
        return false;
    }
    last_frame_index_ = frame_index;
    frame_heartbeats_ += 1ull;
    stalled_ms_ = 0ull;
    watchdog_tripped_ = false;
    return true;
}

bool VjHostLifecycleSupervisor::step_watchdog_ms(uint64_t dt_ms) {
    if (state_ != HostLifeState::Running || dt_ms == 0ull) {
        return false;
    }
    stalled_ms_ += dt_ms;
    if (!watchdog_tripped_ && stalled_ms_ >= watchdog_timeout_ms_) {
        watchdog_tripped_ = true;
        watchdog_trips_ += 1ull;
        if (watchdog_cb_) {
            watchdog_cb_(HostLifeWatchdogEvent{stalled_ms_, last_frame_index_, watchdog_trips_});
        }
        return true;
    }
    return false;
}

void VjHostLifecycleSupervisor::register_shutdown_stage(
    uint32_t priority,
    std::string name,
    HostLifeShutdownFn fn
) {
    shutdown_stages_.push_back(ShutdownStage{priority, shutdown_seq_++, std::move(name), std::move(fn)});
}

HostLifeStats VjHostLifecycleSupervisor::stats() const noexcept {
    return HostLifeStats{
        state_,
        valid_transitions_,
        rejected_transitions_,
        frame_heartbeats_,
        stalled_ms_,
        watchdog_trips_,
        reset_count_,
        executed_shutdown_order_.size()
    };
}

} // namespace vj::runtime

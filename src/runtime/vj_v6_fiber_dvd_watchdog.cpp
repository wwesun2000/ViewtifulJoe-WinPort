#include "vj_v6_fiber_dvd_watchdog.hpp"

#include <algorithm>
#include <sstream>

namespace vj {

VjV6FiberDvdWatchdog::VjV6FiberDvdWatchdog(const VjV6WatchdogConfig& config) noexcept
    : config_(config) {}

void VjV6FiberDvdWatchdog::reset() noexcept {
    current_frame_ = 0ull;
    peak_os_recv_spin_ = 0u;
    total_ax_underruns_ = 0ull;
    consecutive_ax_underrun_frames_ = 0u;
    peak_dvd_latency_frames_ = 0u;
    fibers_.clear();
    dvd_reads_.clear();
    events_.clear();
}

void VjV6FiberDvdWatchdog::push_event(VjV6WatchdogAnomaly code, uint32_t detail_u32, const std::string& msg) {
    events_.push_back(VjV6WatchdogEvent{current_frame_, code, detail_u32, msg});
}

void VjV6FiberDvdWatchdog::advance_frame(uint64_t frame_index) {
    current_frame_ = frame_index;

    // Check pending DVD async reads for callback stall
    for (const auto& kv : dvd_reads_) {
        const auto& req = kv.second;
        if (!req.completed && current_frame_ >= req.enqueue_frame) {
            const uint32_t age = static_cast<uint32_t>(current_frame_ - req.enqueue_frame);
            if (age > peak_dvd_latency_frames_) {
                peak_dvd_latency_frames_ = age;
            }
            if (age == config_.dvd_async_max_pending_frames) {
                push_event(VjV6WatchdogAnomaly::DvdAsyncCallbackStall, req.request_id, "DVDReadAsyncPrio callback latency exceeded threshold");
            }
        }
    }

    // Check active cooperative fibers for starvation
    for (const auto& kv : fibers_) {
        const auto& fib = kv.second;
        if (fib.active && current_frame_ >= fib.last_tick_frame) {
            const uint32_t idle = static_cast<uint32_t>(current_frame_ - fib.last_tick_frame);
            if (idle == config_.fiber_starvation_max_idle_frames) {
                push_event(VjV6WatchdogAnomaly::FiberStarvation, fib.fiber_id, "Cooperative guest fiber starved");
            }
        }
    }
}

VjV6WatchdogAnomaly VjV6FiberDvdWatchdog::check_indirect_branch_target(uint32_t target_pc, uint32_t caller_pc) {
    if (target_pc == 0u) {
        push_event(VjV6WatchdogAnomaly::NullVtableBranch, caller_pc, "Null vtable indirect blrl target blocked");
        return VjV6WatchdogAnomaly::NullVtableBranch;
    }
    if ((target_pc & 0x3u) != 0u) {
        push_event(VjV6WatchdogAnomaly::MisalignedBranchPc, target_pc, "Misaligned PowerPC indirect branch target");
        return VjV6WatchdogAnomaly::MisalignedBranchPc;
    }
    if (target_pc < config_.text_start || target_pc >= config_.text_end) {
        push_event(VjV6WatchdogAnomaly::OutOfRangeBranchPc, target_pc, "Indirect branch PC outside GVFJ08 .text bounds");
        return VjV6WatchdogAnomaly::OutOfRangeBranchPc;
    }
    return VjV6WatchdogAnomaly::None;
}

void VjV6FiberDvdWatchdog::register_fiber(uint32_t fiber_id, uint32_t entry_pc) {
    VjV6FiberRecord rec{};
    rec.fiber_id = fiber_id;
    rec.entry_pc = entry_pc;
    rec.last_tick_frame = current_frame_;
    rec.total_ticks = 0ull;
    rec.active = true;
    fibers_[fiber_id] = rec;
}

void VjV6FiberDvdWatchdog::record_fiber_tick(uint32_t fiber_id) {
    auto it = fibers_.find(fiber_id);
    if (it != fibers_.end()) {
        it->second.last_tick_frame = current_frame_;
        ++it->second.total_ticks;
    }
}

void VjV6FiberDvdWatchdog::deactivate_fiber(uint32_t fiber_id) {
    auto it = fibers_.find(fiber_id);
    if (it != fibers_.end()) {
        it->second.active = false;
    }
}

VjV6WatchdogAnomaly VjV6FiberDvdWatchdog::record_os_receive_msg_spin(uint32_t spin_depth) {
    if (spin_depth > peak_os_recv_spin_) {
        peak_os_recv_spin_ = spin_depth;
    }
    if (spin_depth >= config_.os_recv_spin_ceiling) {
        push_event(VjV6WatchdogAnomaly::OsReceiveMsgSpinCeiling, spin_depth, "OSReceiveMessage hit 256-round blocking ceiling");
        return VjV6WatchdogAnomaly::OsReceiveMsgSpinCeiling;
    }
    if (spin_depth >= config_.os_recv_spin_warn_threshold) {
        push_event(VjV6WatchdogAnomaly::OsReceiveMsgSpinWarning, spin_depth, "OSReceiveMessage spin depth approaching ceiling");
        return VjV6WatchdogAnomaly::OsReceiveMsgSpinWarning;
    }
    return VjV6WatchdogAnomaly::None;
}

void VjV6FiberDvdWatchdog::record_dvd_async_enqueue(uint32_t request_id, uint32_t byte_length) {
    dvd_reads_[request_id] = VjV6DvdPendingRead{request_id, current_frame_, byte_length, false};
}

void VjV6FiberDvdWatchdog::record_dvd_async_complete(uint32_t request_id) {
    auto it = dvd_reads_.find(request_id);
    if (it != dvd_reads_.end()) {
        if (current_frame_ >= it->second.enqueue_frame) {
            const uint32_t age = static_cast<uint32_t>(current_frame_ - it->second.enqueue_frame);
            if (age > peak_dvd_latency_frames_) {
                peak_dvd_latency_frames_ = age;
            }
        }
        it->second.completed = true;
    }
}

size_t VjV6FiberDvdWatchdog::pending_dvd_count() const noexcept {
    size_t count = 0u;
    for (const auto& kv : dvd_reads_) {
        if (!kv.second.completed) ++count;
    }
    return count;
}

VjV6WatchdogAnomaly VjV6FiberDvdWatchdog::record_ax_frame(uint32_t active_voices, uint32_t underrun_events) {
    (void)active_voices;
    if (underrun_events > 0u) {
        total_ax_underruns_ += underrun_events;
        ++consecutive_ax_underrun_frames_;
        if (consecutive_ax_underrun_frames_ >= config_.ax_underrun_spike_threshold ||
            underrun_events >= config_.ax_underrun_spike_threshold) {
            push_event(VjV6WatchdogAnomaly::AxVoiceUnderrunSpike, underrun_events, "AX voice underrun spike detected");
            return VjV6WatchdogAnomaly::AxVoiceUnderrunSpike;
        }
    } else {
        consecutive_ax_underrun_frames_ = 0u;
    }
    return VjV6WatchdogAnomaly::None;
}

const char* VjV6FiberDvdWatchdog::anomaly_name(VjV6WatchdogAnomaly code) noexcept {
    switch (code) {
        case VjV6WatchdogAnomaly::None:                    return "None";
        case VjV6WatchdogAnomaly::NullVtableBranch:        return "NullVtableBranch";
        case VjV6WatchdogAnomaly::OutOfRangeBranchPc:      return "OutOfRangeBranchPc";
        case VjV6WatchdogAnomaly::MisalignedBranchPc:      return "MisalignedBranchPc";
        case VjV6WatchdogAnomaly::OsReceiveMsgSpinWarning: return "OsReceiveMsgSpinWarning";
        case VjV6WatchdogAnomaly::OsReceiveMsgSpinCeiling: return "OsReceiveMsgSpinCeiling";
        case VjV6WatchdogAnomaly::DvdAsyncCallbackStall:   return "DvdAsyncCallbackStall";
        case VjV6WatchdogAnomaly::AxVoiceUnderrunSpike:    return "AxVoiceUnderrunSpike";
        case VjV6WatchdogAnomaly::FiberStarvation:         return "FiberStarvation";
    }
    return "Unknown";
}

std::string VjV6FiberDvdWatchdog::export_mcp_diag_json() const {
    const VjV6WatchdogAnomaly last_code = events_.empty() ? VjV6WatchdogAnomaly::None : events_.back().code;
    std::ostringstream os;
    os << "{"
       << "\"component\":\"VjV6FiberDvdWatchdog\","
       << "\"shadow_mode\":" << (config_.shadow_mode ? "true" : "false") << ","
       << "\"current_frame\":" << current_frame_ << ","
       << "\"healthy\":" << (events_.empty() ? "true" : "false") << ","
       << "\"anomaly_count\":" << events_.size() << ","
       << "\"last_anomaly\":\"" << anomaly_name(last_code) << "\","
       << "\"peak_os_recv_spin\":" << peak_os_recv_spin_ << ","
       << "\"pending_dvd_reads\":" << pending_dvd_count() << ","
       << "\"peak_dvd_latency_frames\":" << peak_dvd_latency_frames_ << ","
       << "\"total_ax_underruns\":" << total_ax_underruns_ << ","
       << "\"registered_fibers\":" << fibers_.size()
       << "}";
    return os.str();
}

} // namespace vj

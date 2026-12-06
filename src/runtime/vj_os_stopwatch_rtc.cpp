#include "runtime/vj_os_stopwatch_rtc.hpp"

namespace vj::runtime {

void VjOsStopwatchRtc::reset(uint64_t initial_timebase) {
    timebase_ = initial_timebase;
    stopwatches_.clear();
}

void VjOsStopwatchRtc::init_stopwatch(const std::string& name) {
    OsRtcStopwatch sw{};
    sw.name = name;
    stopwatches_[name] = std::move(sw);
}

bool VjOsStopwatchRtc::start_stopwatch(const std::string& name) {
    auto it = stopwatches_.find(name);
    if (it == stopwatches_.end()) {
        init_stopwatch(name);
        it = stopwatches_.find(name);
    }
    if (it->second.running) {
        return false;
    }
    it->second.running = true;
    it->second.start_tick = timebase_;
    return true;
}

bool VjOsStopwatchRtc::stop_stopwatch(const std::string& name) {
    auto it = stopwatches_.find(name);
    if (it == stopwatches_.end() || !it->second.running) {
        return false;
    }
    auto& sw = it->second;
    const uint64_t elapsed = diff_ticks_u64(timebase_, sw.start_tick);
    sw.running = false;
    sw.total_ticks += elapsed;
    if (sw.hits == 0ull || elapsed < sw.min_lap_ticks) {
        sw.min_lap_ticks = elapsed;
    }
    if (sw.hits == 0ull || elapsed > sw.max_lap_ticks) {
        sw.max_lap_ticks = elapsed;
    }
    sw.hits += 1ull;
    return true;
}

bool VjOsStopwatchRtc::reset_stopwatch(const std::string& name) {
    auto it = stopwatches_.find(name);
    if (it == stopwatches_.end()) {
        return false;
    }
    auto& sw = it->second;
    sw.running = false;
    sw.start_tick = 0ull;
    sw.total_ticks = 0ull;
    sw.min_lap_ticks = 0ull;
    sw.max_lap_ticks = 0ull;
    sw.hits = 0ull;
    return true;
}

uint64_t VjOsStopwatchRtc::check_stopwatch(const std::string& name) const noexcept {
    const auto it = stopwatches_.find(name);
    if (it == stopwatches_.end()) {
        return 0ull;
    }
    const auto& sw = it->second;
    if (sw.running) {
        return sw.total_ticks + diff_ticks_u64(timebase_, sw.start_tick);
    }
    return sw.total_ticks;
}

const OsRtcStopwatch* VjOsStopwatchRtc::find_stopwatch(const std::string& name) const noexcept {
    const auto it = stopwatches_.find(name);
    if (it == stopwatches_.end()) {
        return nullptr;
    }
    return &it->second;
}

} // namespace vj::runtime

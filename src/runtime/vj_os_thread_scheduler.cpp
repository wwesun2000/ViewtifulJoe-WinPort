#include "vj_os_thread_scheduler.hpp"

#include <algorithm>
#include <limits>
#include <utility>

namespace vj::runtime {

namespace {

void erase_thread_from_deque(std::deque<uint32_t>& dq, uint32_t thread_id) {
    dq.erase(std::remove(dq.begin(), dq.end(), thread_id), dq.end());
}

} // namespace

void VjOsThreadScheduler::reset() {
    threads_.clear();
    for (auto& rq : ready_queues_) {
        rq.clear();
    }
    thread_queues_.clear();
    msg_queues_.clear();
    alarms_.clear();
    dispatch_history_.clear();

    current_thread_id_  = 0u;
    current_tick_       = 0ull;
    vi_retrace_count_   = 0ull;
    decrementer_events_ = 0ull;
    context_switches_   = 0ull;
    preemptions_        = 0ull;
    yields_             = 0ull;
    alarms_fired_       = 0ull;
}

bool VjOsThreadScheduler::os_create_thread(
    uint32_t thread_id,
    uint32_t entry_token,
    uint32_t arg_token,
    uint32_t stack_base_token,
    uint32_t stack_size,
    int32_t priority,
    bool detached,
    std::string debug_name
) {
    if (thread_id == 0u || !is_valid_priority(priority) || stack_size == 0u) {
        return false;
    }
    if (threads_.find(thread_id) != threads_.end()) {
        return false;
    }

    OsSchedThread thread{};
    thread.thread_id        = thread_id;
    thread.entry_token      = entry_token;
    thread.arg_token        = arg_token;
    thread.stack_base_token = stack_base_token;
    thread.stack_size       = stack_size;
    thread.base_priority    = priority;
    thread.priority         = priority;
    thread.suspend_count    = 1;
    thread.detached         = detached;
    thread.state            = OsSchedThreadState::Suspended;
    thread.debug_name       = std::move(debug_name);

    threads_.emplace(thread_id, std::move(thread));
    return true;
}

int32_t VjOsThreadScheduler::os_resume_thread(uint32_t thread_id) {
    auto it = threads_.find(thread_id);
    if (it == threads_.end() || it->second.state == OsSchedThreadState::Moribund) {
        return -1;
    }

    OsSchedThread& t = it->second;
    const int32_t prev_count = t.suspend_count;
    if (t.suspend_count > 0) {
        --t.suspend_count;
    }

    if (t.suspend_count == 0 && t.state == OsSchedThreadState::Suspended) {
        if (t.wait_kind != OsSchedWaitKind::None) {
            t.state = OsSchedThreadState::Waiting;
        } else {
            t.state = OsSchedThreadState::Ready;
            enqueue_ready_back(thread_id);
            reschedule(true);
        }
    }

    return prev_count;
}

int32_t VjOsThreadScheduler::os_suspend_thread(uint32_t thread_id) {
    auto it = threads_.find(thread_id);
    if (it == threads_.end() || it->second.state == OsSchedThreadState::Moribund) {
        return -1;
    }

    OsSchedThread& t = it->second;
    const int32_t prev_count = t.suspend_count;
    ++t.suspend_count;

    if (t.state == OsSchedThreadState::Ready) {
        remove_from_ready_queues(thread_id);
        t.state = OsSchedThreadState::Suspended;
    } else if (t.state == OsSchedThreadState::Running) {
        t.state = OsSchedThreadState::Suspended;
        const uint32_t prev_running = current_thread_id_;
        current_thread_id_ = 0u;
        const auto next_opt = pop_highest_ready_thread();
        if (next_opt.has_value()) {
            const uint32_t next_id = *next_opt;
            OsSchedThread& next_t = threads_.at(next_id);
            next_t.state = OsSchedThreadState::Running;
            ++next_t.dispatch_count;
            current_thread_id_ = next_id;
            record_dispatch(prev_running, next_id, false);
        } else {
            record_dispatch(prev_running, 0u, false);
        }
    } else if (t.state == OsSchedThreadState::Waiting) {
        t.state = OsSchedThreadState::Suspended;
    }

    return prev_count;
}

bool VjOsThreadScheduler::os_set_thread_priority(uint32_t thread_id, int32_t new_priority) {
    if (!is_valid_priority(new_priority)) {
        return false;
    }
    auto it = threads_.find(thread_id);
    if (it == threads_.end() || it->second.state == OsSchedThreadState::Moribund) {
        return false;
    }

    OsSchedThread& t = it->second;
    if (t.priority == new_priority) {
        return true;
    }

    if (t.state == OsSchedThreadState::Ready) {
        remove_from_ready_queues(thread_id);
        t.base_priority = new_priority;
        t.priority      = new_priority;
        enqueue_ready_back(thread_id);
    } else {
        t.base_priority = new_priority;
        t.priority      = new_priority;
    }

    reschedule(true);
    return true;
}

int32_t VjOsThreadScheduler::os_get_thread_priority(uint32_t thread_id) const noexcept {
    const auto it = threads_.find(thread_id);
    if (it == threads_.end()) {
        return -1;
    }
    return it->second.priority;
}

uint32_t VjOsThreadScheduler::os_yield_thread() {
    if (current_thread_id_ == 0u) {
        reschedule(true);
        return current_thread_id_;
    }

    const uint32_t prev_id = current_thread_id_;
    auto it = threads_.find(prev_id);
    if (it == threads_.end() || it->second.state != OsSchedThreadState::Running) {
        current_thread_id_ = 0u;
        reschedule(true);
        return current_thread_id_;
    }

    ++yields_;
    it->second.state = OsSchedThreadState::Ready;
    enqueue_ready_back(prev_id);
    current_thread_id_ = 0u;

    const auto next_opt = pop_highest_ready_thread();
    if (next_opt.has_value()) {
        const uint32_t next_id = *next_opt;
        OsSchedThread& next_t = threads_.at(next_id);
        next_t.state = OsSchedThreadState::Running;
        ++next_t.dispatch_count;
        current_thread_id_ = next_id;
        if (next_id != prev_id) {
            record_dispatch(prev_id, next_id, false);
        }
    }
    return current_thread_id_;
}

bool VjOsThreadScheduler::os_exit_thread(uint32_t exit_value) {
    if (current_thread_id_ == 0u) {
        return false;
    }
    const uint32_t exiting_id = current_thread_id_;
    auto it = threads_.find(exiting_id);
    if (it == threads_.end()) {
        return false;
    }

    it->second.exit_value = exit_value;
    it->second.state      = OsSchedThreadState::Moribund;
    it->second.wait_kind  = OsSchedWaitKind::None;
    it->second.wait_target_id = 0u;
    remove_from_all_wait_queues(exiting_id);

    current_thread_id_ = 0u;
    const auto next_opt = pop_highest_ready_thread();
    if (next_opt.has_value()) {
        const uint32_t next_id = *next_opt;
        OsSchedThread& next_t = threads_.at(next_id);
        next_t.state = OsSchedThreadState::Running;
        ++next_t.dispatch_count;
        current_thread_id_ = next_id;
        record_dispatch(exiting_id, next_id, false);
    } else {
        record_dispatch(exiting_id, 0u, false);
    }
    return true;
}

bool VjOsThreadScheduler::os_cancel_thread(uint32_t thread_id) {
    auto it = threads_.find(thread_id);
    if (it == threads_.end() || it->second.state == OsSchedThreadState::Moribund) {
        return false;
    }

    if (thread_id == current_thread_id_) {
        return os_exit_thread(0u);
    }

    remove_from_ready_queues(thread_id);
    remove_from_all_wait_queues(thread_id);
    it->second.wait_kind      = OsSchedWaitKind::None;
    it->second.wait_target_id = 0u;
    it->second.state          = OsSchedThreadState::Moribund;
    return true;
}

bool VjOsThreadScheduler::os_init_thread_queue(uint32_t queue_id) {
    if (queue_id == 0u) {
        return false;
    }
    OsSchedThreadQueue q{};
    q.queue_id = queue_id;
    thread_queues_[queue_id] = std::move(q);
    return true;
}

bool VjOsThreadScheduler::os_sleep_thread(uint32_t queue_id) {
    if (queue_id == 0u || current_thread_id_ == 0u) {
        return false;
    }
    auto q_it = thread_queues_.find(queue_id);
    if (q_it == thread_queues_.end()) {
        OsSchedThreadQueue q{};
        q.queue_id = queue_id;
        q_it = thread_queues_.emplace(queue_id, std::move(q)).first;
    }

    const uint32_t sleeper_id = current_thread_id_;
    OsSchedThread& t = threads_.at(sleeper_id);
    t.state          = OsSchedThreadState::Waiting;
    t.wait_kind      = OsSchedWaitKind::ThreadQueue;
    t.wait_target_id = queue_id;
    q_it->second.waiters.push_back(sleeper_id);

    current_thread_id_ = 0u;
    const auto next_opt = pop_highest_ready_thread();
    if (next_opt.has_value()) {
        const uint32_t next_id = *next_opt;
        OsSchedThread& next_t = threads_.at(next_id);
        next_t.state = OsSchedThreadState::Running;
        ++next_t.dispatch_count;
        current_thread_id_ = next_id;
        record_dispatch(sleeper_id, next_id, false);
    } else {
        record_dispatch(sleeper_id, 0u, false);
    }
    return true;
}

uint32_t VjOsThreadScheduler::os_wakeup_thread(uint32_t queue_id) {
    auto q_it = thread_queues_.find(queue_id);
    if (q_it == thread_queues_.end() || q_it->second.waiters.empty()) {
        return 0u;
    }

    std::deque<uint32_t> waiters = std::move(q_it->second.waiters);
    q_it->second.waiters.clear();

    uint32_t woken = 0u;
    for (uint32_t tid : waiters) {
        auto t_it = threads_.find(tid);
        if (t_it == threads_.end() || t_it->second.state == OsSchedThreadState::Moribund) {
            continue;
        }
        wake_thread_from_wait(tid);
        ++woken;
    }

    if (woken > 0u) {
        reschedule(true);
    }
    return woken;
}

bool VjOsThreadScheduler::os_init_message_queue(uint32_t queue_id, uint32_t capacity) {
    if (queue_id == 0u || capacity == 0u) {
        return false;
    }
    OsSchedMsgQueue mq{};
    mq.queue_id = queue_id;
    mq.capacity = capacity;
    msg_queues_[queue_id] = std::move(mq);
    return true;
}

OsSchedMsgStatus VjOsThreadScheduler::os_send_message(uint32_t queue_id, uint32_t msg, OsSchedMsgFlags flags) {
    return enqueue_message_impl(queue_id, msg, flags, false);
}

OsSchedMsgStatus VjOsThreadScheduler::os_jam_message(uint32_t queue_id, uint32_t msg, OsSchedMsgFlags flags) {
    return enqueue_message_impl(queue_id, msg, flags, true);
}

OsSchedMsgStatus VjOsThreadScheduler::enqueue_message_impl(
    uint32_t queue_id,
    uint32_t msg,
    OsSchedMsgFlags flags,
    bool jam_front
) {
    auto mq_it = msg_queues_.find(queue_id);
    if (mq_it == msg_queues_.end()) {
        return OsSchedMsgStatus::InvalidQueue;
    }
    OsSchedMsgQueue& mq = mq_it->second;

    // Direct handoff to a waiting receiver if the queue is empty and someone is blocked on receive.
    while (mq.messages.empty() && !mq.recv_waiters.empty()) {
        const uint32_t waiter_id = mq.recv_waiters.front();
        mq.recv_waiters.pop_front();
        auto t_it = threads_.find(waiter_id);
        if (t_it == threads_.end() || t_it->second.state == OsSchedThreadState::Moribund) {
            continue;
        }
        t_it->second.has_received_msg = true;
        t_it->second.received_msg     = msg;
        if (jam_front) {
            ++mq.total_jammed;
        } else {
            ++mq.total_sent;
        }
        ++mq.total_recvd;
        wake_thread_from_wait(waiter_id);
        reschedule(true);
        return OsSchedMsgStatus::Delivered;
    }

    if (mq.messages.size() < mq.capacity) {
        if (jam_front) {
            mq.messages.push_front(msg);
            ++mq.total_jammed;
        } else {
            mq.messages.push_back(msg);
            ++mq.total_sent;
        }
        return OsSchedMsgStatus::Delivered;
    }

    // Queue is full.
    if (flags == OsSchedMsgFlags::NoBlock) {
        return OsSchedMsgStatus::QueueFull;
    }
    if (current_thread_id_ == 0u) {
        return OsSchedMsgStatus::NoActiveThread;
    }

    const uint32_t sender_id = current_thread_id_;
    OsSchedThread& t = threads_.at(sender_id);
    t.state          = OsSchedThreadState::Waiting;
    t.wait_kind      = OsSchedWaitKind::MsgQueueSend;
    t.wait_target_id = queue_id;
    t.pending_msg    = msg;
    t.pending_jam    = jam_front;
    mq.send_waiters.push_back(sender_id);

    current_thread_id_ = 0u;
    const auto next_opt = pop_highest_ready_thread();
    if (next_opt.has_value()) {
        const uint32_t next_id = *next_opt;
        OsSchedThread& next_t = threads_.at(next_id);
        next_t.state = OsSchedThreadState::Running;
        ++next_t.dispatch_count;
        current_thread_id_ = next_id;
        record_dispatch(sender_id, next_id, false);
    } else {
        record_dispatch(sender_id, 0u, false);
    }
    return OsSchedMsgStatus::Blocked;
}

OsSchedMsgStatus VjOsThreadScheduler::os_receive_message(
    uint32_t queue_id,
    uint32_t& out_msg,
    OsSchedMsgFlags flags
) {
    auto mq_it = msg_queues_.find(queue_id);
    if (mq_it == msg_queues_.end()) {
        return OsSchedMsgStatus::InvalidQueue;
    }
    OsSchedMsgQueue& mq = mq_it->second;

    if (!mq.messages.empty()) {
        out_msg = mq.messages.front();
        mq.messages.pop_front();
        ++mq.total_recvd;

        // Unblock one waiting sender now that a slot opened up.
        while (!mq.send_waiters.empty() && mq.messages.size() < mq.capacity) {
            const uint32_t sender_id = mq.send_waiters.front();
            mq.send_waiters.pop_front();
            auto s_it = threads_.find(sender_id);
            if (s_it == threads_.end() || s_it->second.state == OsSchedThreadState::Moribund) {
                continue;
            }
            if (s_it->second.pending_jam) {
                mq.messages.push_front(s_it->second.pending_msg);
                ++mq.total_jammed;
            } else {
                mq.messages.push_back(s_it->second.pending_msg);
                ++mq.total_sent;
            }
            s_it->second.pending_msg = 0u;
            s_it->second.pending_jam = false;
            wake_thread_from_wait(sender_id);
            reschedule(true);
            break;
        }
        return OsSchedMsgStatus::Delivered;
    }

    // Queue is empty.
    if (flags == OsSchedMsgFlags::NoBlock) {
        return OsSchedMsgStatus::QueueEmpty;
    }
    if (current_thread_id_ == 0u) {
        return OsSchedMsgStatus::NoActiveThread;
    }

    const uint32_t receiver_id = current_thread_id_;
    OsSchedThread& t = threads_.at(receiver_id);
    t.state            = OsSchedThreadState::Waiting;
    t.wait_kind        = OsSchedWaitKind::MsgQueueRecv;
    t.wait_target_id   = queue_id;
    t.has_received_msg = false;
    t.received_msg     = 0u;
    mq.recv_waiters.push_back(receiver_id);

    current_thread_id_ = 0u;
    const auto next_opt = pop_highest_ready_thread();
    if (next_opt.has_value()) {
        const uint32_t next_id = *next_opt;
        OsSchedThread& next_t = threads_.at(next_id);
        next_t.state = OsSchedThreadState::Running;
        ++next_t.dispatch_count;
        current_thread_id_ = next_id;
        record_dispatch(receiver_id, next_id, false);
    } else {
        record_dispatch(receiver_id, 0u, false);
    }
    return OsSchedMsgStatus::Blocked;
}

bool VjOsThreadScheduler::os_create_alarm(uint32_t alarm_id) {
    if (alarm_id == 0u) {
        return false;
    }
    OsSchedAlarm alarm{};
    alarm.alarm_id = alarm_id;
    alarms_[alarm_id] = std::move(alarm);
    return true;
}

bool VjOsThreadScheduler::os_set_alarm(
    uint32_t alarm_id,
    uint64_t delay_ticks,
    OsSchedAlarmCallback cb,
    uint32_t user_tag
) {
    if (alarm_id == 0u || !cb) {
        return false;
    }
    auto it = alarms_.find(alarm_id);
    if (it == alarms_.end()) {
        OsSchedAlarm created{};
        created.alarm_id = alarm_id;
        it = alarms_.emplace(alarm_id, std::move(created)).first;
    }

    OsSchedAlarm& a = it->second;
    const uint64_t limit = std::numeric_limits<uint64_t>::max();
    a.fire_tick    = (delay_ticks > limit - current_tick_) ? limit : (current_tick_ + delay_ticks);
    a.period_ticks = 0ull;
    a.user_tag     = user_tag;
    a.active       = true;
    a.callback     = std::move(cb);
    return true;
}

bool VjOsThreadScheduler::os_set_periodic_alarm(
    uint32_t alarm_id,
    uint64_t start_tick,
    uint64_t period_ticks,
    OsSchedAlarmCallback cb,
    uint32_t user_tag
) {
    if (alarm_id == 0u || period_ticks == 0ull || !cb) {
        return false;
    }
    auto it = alarms_.find(alarm_id);
    if (it == alarms_.end()) {
        OsSchedAlarm created{};
        created.alarm_id = alarm_id;
        it = alarms_.emplace(alarm_id, std::move(created)).first;
    }

    OsSchedAlarm& a = it->second;
    a.fire_tick    = (start_tick < current_tick_) ? current_tick_ : start_tick;
    a.period_ticks = period_ticks;
    a.user_tag     = user_tag;
    a.active       = true;
    a.callback     = std::move(cb);
    return true;
}

bool VjOsThreadScheduler::os_cancel_alarm(uint32_t alarm_id) {
    auto it = alarms_.find(alarm_id);
    if (it == alarms_.end() || !it->second.active) {
        return false;
    }
    it->second.active = false;
    return true;
}

uint32_t VjOsThreadScheduler::advance_ticks(uint64_t delta_ticks) {
    const uint64_t limit = std::numeric_limits<uint64_t>::max();
    if (delta_ticks > limit - current_tick_) {
        current_tick_ = limit;
    } else {
        current_tick_ += delta_ticks;
    }
    return fire_due_alarms();
}

uint32_t VjOsThreadScheduler::on_vi_retrace(uint64_t ticks_per_retrace) {
    ++vi_retrace_count_;
    return advance_ticks(ticks_per_retrace);
}

uint32_t VjOsThreadScheduler::on_decrementer_tick(uint64_t dec_ticks) {
    ++decrementer_events_;
    return advance_ticks(dec_ticks);
}

const OsSchedThread* VjOsThreadScheduler::find_thread(uint32_t thread_id) const noexcept {
    const auto it = threads_.find(thread_id);
    return (it == threads_.end()) ? nullptr : &it->second;
}

const OsSchedMsgQueue* VjOsThreadScheduler::find_message_queue(uint32_t queue_id) const noexcept {
    const auto it = msg_queues_.find(queue_id);
    return (it == msg_queues_.end()) ? nullptr : &it->second;
}

const OsSchedAlarm* VjOsThreadScheduler::find_alarm(uint32_t alarm_id) const noexcept {
    const auto it = alarms_.find(alarm_id);
    return (it == alarms_.end()) ? nullptr : &it->second;
}

OsSchedStats VjOsThreadScheduler::stats() const noexcept {
    OsSchedStats s{};
    s.current_tick       = current_tick_;
    s.vi_retrace_count   = vi_retrace_count_;
    s.decrementer_events = decrementer_events_;
    s.context_switches   = context_switches_;
    s.preemptions        = preemptions_;
    s.yields             = yields_;
    s.alarms_fired       = alarms_fired_;
    s.active_thread_id   = current_thread_id_;

    for (const auto& kv : threads_) {
        if (kv.second.state != OsSchedThreadState::Moribund &&
            kv.second.state != OsSchedThreadState::Inactive) {
            ++s.live_thread_count;
        }
    }
    for (const auto& rq : ready_queues_) {
        s.ready_thread_count += static_cast<uint32_t>(rq.size());
    }
    for (const auto& kv : alarms_) {
        if (kv.second.active) {
            ++s.active_alarm_count;
        }
    }
    return s;
}

void VjOsThreadScheduler::enqueue_ready_back(uint32_t thread_id) {
    auto it = threads_.find(thread_id);
    if (it == threads_.end() || !is_valid_priority(it->second.priority)) {
        return;
    }
    auto& rq = ready_queues_[static_cast<size_t>(it->second.priority)];
    if (std::find(rq.begin(), rq.end(), thread_id) == rq.end()) {
        rq.push_back(thread_id);
    }
}

void VjOsThreadScheduler::enqueue_ready_front(uint32_t thread_id) {
    auto it = threads_.find(thread_id);
    if (it == threads_.end() || !is_valid_priority(it->second.priority)) {
        return;
    }
    auto& rq = ready_queues_[static_cast<size_t>(it->second.priority)];
    if (std::find(rq.begin(), rq.end(), thread_id) == rq.end()) {
        rq.push_front(thread_id);
    }
}

void VjOsThreadScheduler::remove_from_ready_queues(uint32_t thread_id) {
    for (auto& rq : ready_queues_) {
        erase_thread_from_deque(rq, thread_id);
    }
}

void VjOsThreadScheduler::remove_from_all_wait_queues(uint32_t thread_id) {
    for (auto& kv : thread_queues_) {
        erase_thread_from_deque(kv.second.waiters, thread_id);
    }
    for (auto& kv : msg_queues_) {
        erase_thread_from_deque(kv.second.send_waiters, thread_id);
        erase_thread_from_deque(kv.second.recv_waiters, thread_id);
    }
}

std::optional<uint32_t> VjOsThreadScheduler::pop_highest_ready_thread() {
    for (size_t prio = 0u; prio < ready_queues_.size(); ++prio) {
        auto& rq = ready_queues_[prio];
        while (!rq.empty()) {
            const uint32_t tid = rq.front();
            rq.pop_front();
            auto it = threads_.find(tid);
            if (it != threads_.end() && it->second.state == OsSchedThreadState::Ready) {
                return tid;
            }
        }
    }
    return std::nullopt;
}

int32_t VjOsThreadScheduler::highest_ready_priority() const noexcept {
    for (size_t prio = 0u; prio < ready_queues_.size(); ++prio) {
        if (!ready_queues_[prio].empty()) {
            return static_cast<int32_t>(prio);
        }
    }
    return kOsSchedMaxPriority + 1;
}

void VjOsThreadScheduler::reschedule(bool allow_preempt) {
    if (current_thread_id_ == 0u) {
        const auto next_opt = pop_highest_ready_thread();
        if (next_opt.has_value()) {
            const uint32_t next_id = *next_opt;
            OsSchedThread& next_t = threads_.at(next_id);
            next_t.state = OsSchedThreadState::Running;
            ++next_t.dispatch_count;
            current_thread_id_ = next_id;
            record_dispatch(0u, next_id, false);
        }
        return;
    }

    if (!allow_preempt) {
        return;
    }

    auto curr_it = threads_.find(current_thread_id_);
    if (curr_it == threads_.end() || curr_it->second.state != OsSchedThreadState::Running) {
        current_thread_id_ = 0u;
        reschedule(true);
        return;
    }

    const int32_t best_ready = highest_ready_priority();
    if (best_ready < curr_it->second.priority) {
        const uint32_t prev_id = current_thread_id_;
        curr_it->second.state = OsSchedThreadState::Ready;
        // Preempted thread goes back to the front of its priority queue per Dolphin OS semantics.
        enqueue_ready_front(prev_id);

        const auto next_opt = pop_highest_ready_thread();
        if (next_opt.has_value()) {
            const uint32_t next_id = *next_opt;
            OsSchedThread& next_t = threads_.at(next_id);
            next_t.state = OsSchedThreadState::Running;
            ++next_t.dispatch_count;
            current_thread_id_ = next_id;
            ++preemptions_;
            record_dispatch(prev_id, next_id, true);
        }
    }
}

void VjOsThreadScheduler::record_dispatch(uint32_t prev_id, uint32_t next_id, bool preempted) {
    if (prev_id == next_id) {
        return;
    }
    ++context_switches_;
    OsSchedDispatchEvent ev{};
    ev.tick           = current_tick_;
    ev.prev_thread_id = prev_id;
    ev.next_thread_id = next_id;
    ev.preempted      = preempted;
    dispatch_history_.push_back(ev);
}

void VjOsThreadScheduler::wake_thread_from_wait(uint32_t thread_id) {
    auto it = threads_.find(thread_id);
    if (it == threads_.end() || it->second.state == OsSchedThreadState::Moribund) {
        return;
    }
    OsSchedThread& t = it->second;
    t.wait_kind      = OsSchedWaitKind::None;
    t.wait_target_id = 0u;
    if (t.suspend_count == 0) {
        t.state = OsSchedThreadState::Ready;
        enqueue_ready_back(thread_id);
    } else {
        t.state = OsSchedThreadState::Suspended;
    }
}

uint32_t VjOsThreadScheduler::fire_due_alarms() {
    uint32_t fired_this_step = 0u;
    constexpr uint32_t kMaxFiresPerStep = 4096u;

    while (fired_this_step < kMaxFiresPerStep) {
        uint32_t best_id   = 0u;
        uint64_t best_tick = std::numeric_limits<uint64_t>::max();

        for (const auto& kv : alarms_) {
            const OsSchedAlarm& a = kv.second;
            if (!a.active || a.fire_tick > current_tick_) {
                continue;
            }
            if (a.fire_tick < best_tick || (a.fire_tick == best_tick && a.alarm_id < best_id)) {
                best_tick = a.fire_tick;
                best_id   = a.alarm_id;
            }
        }

        if (best_id == 0u) {
            break;
        }

        auto it = alarms_.find(best_id);
        if (it == alarms_.end() || !it->second.active) {
            break;
        }

        OsSchedAlarm& alarm = it->second;
        const uint64_t fired_at = alarm.fire_tick;
        const uint32_t tag      = alarm.user_tag;
        OsSchedAlarmCallback cb = alarm.callback;

        ++alarm.fire_count;
        if (alarm.period_ticks > 0ull) {
            const uint64_t limit = std::numeric_limits<uint64_t>::max();
            alarm.fire_tick = (alarm.period_ticks > limit - fired_at) ? limit : (fired_at + alarm.period_ticks);
        } else {
            alarm.active = false;
        }

        ++alarms_fired_;
        ++fired_this_step;

        if (cb) {
            cb(best_id, fired_at, tag);
        }
    }

    return fired_this_step;
}

} // namespace vj::runtime

#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Dolphin OS Thread Priority Scheduler,
// Blocking Message Queues & Tick-Driven Alarm Engine
// Standalone C++20, zero <windows.h> dependency.
// All types use distinct OsSched* prefixes to avoid colliding with
// GuestThread / HleMsgQueue / HleAlarm in vj_dolphin_hle.hpp.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace vj::runtime {

inline constexpr int32_t  kOsSchedMinPriority       = 0;
inline constexpr int32_t  kOsSchedMaxPriority       = 31;
inline constexpr uint32_t kOsSchedPriorityLevels    = 32u;
inline constexpr int32_t  kOsSchedDefaultPriority   = 16;
inline constexpr uint64_t kOsSchedTicksPerViRetrace = 675000ull; // 40.5 MHz TimeBase / 60 Hz

enum class OsSchedThreadState : uint8_t {
    Inactive  = 0u,
    Ready     = 1u,
    Running   = 2u,
    Waiting   = 3u,
    Suspended = 4u,
    Moribund  = 5u
};

enum class OsSchedWaitKind : uint8_t {
    None         = 0u,
    ThreadQueue  = 1u,
    MsgQueueSend = 2u,
    MsgQueueRecv = 3u
};

enum class OsSchedMsgFlags : uint32_t {
    NoBlock = 0u,
    Block   = 1u
};

enum class OsSchedMsgStatus : uint8_t {
    Delivered     = 0u,
    Blocked       = 1u,
    QueueFull     = 2u,
    QueueEmpty    = 3u,
    InvalidQueue  = 4u,
    NoActiveThread = 5u
};

struct OsSchedThread {
    uint32_t           thread_id        = 0u;
    uint32_t           entry_token      = 0u;
    uint32_t           arg_token        = 0u;
    uint32_t           stack_base_token = 0u;
    uint32_t           stack_size       = 0u;
    int32_t            base_priority    = kOsSchedDefaultPriority;
    int32_t            priority         = kOsSchedDefaultPriority;
    int32_t            suspend_count    = 1;
    bool               detached         = false;
    OsSchedThreadState state            = OsSchedThreadState::Suspended;
    OsSchedWaitKind    wait_kind        = OsSchedWaitKind::None;
    uint32_t           wait_target_id   = 0u;
    uint32_t           pending_msg      = 0u;
    bool               pending_jam      = false;
    bool               has_received_msg = false;
    uint32_t           received_msg     = 0u;
    uint32_t           exit_value       = 0u;
    uint64_t           dispatch_count   = 0ull;
    std::string        debug_name{};
};

struct OsSchedThreadQueue {
    uint32_t             queue_id = 0u;
    std::deque<uint32_t> waiters{};
};

struct OsSchedMsgQueue {
    uint32_t             queue_id     = 0u;
    uint32_t             capacity     = 0u;
    std::deque<uint32_t> messages{};
    std::deque<uint32_t> send_waiters{};
    std::deque<uint32_t> recv_waiters{};
    uint64_t             total_sent   = 0ull;
    uint64_t             total_jammed = 0ull;
    uint64_t             total_recvd  = 0ull;
};

using OsSchedAlarmCallback = std::function<void(uint32_t alarm_id, uint64_t fire_tick, uint32_t user_tag)>;

struct OsSchedAlarm {
    uint32_t             alarm_id     = 0u;
    uint64_t             fire_tick    = 0ull;
    uint64_t             period_ticks = 0ull; // 0 = one-shot, >0 = periodic
    uint32_t             user_tag     = 0u;
    bool                 active       = false;
    uint64_t             fire_count   = 0ull;
    OsSchedAlarmCallback callback{};
};

struct OsSchedDispatchEvent {
    uint64_t tick           = 0ull;
    uint32_t prev_thread_id = 0u;
    uint32_t next_thread_id = 0u;
    bool     preempted      = false;
};

struct OsSchedStats {
    uint64_t current_tick       = 0ull;
    uint64_t vi_retrace_count   = 0ull;
    uint64_t decrementer_events = 0ull;
    uint64_t context_switches   = 0ull;
    uint64_t preemptions        = 0ull;
    uint64_t yields             = 0ull;
    uint64_t alarms_fired       = 0ull;
    uint32_t active_thread_id   = 0u;
    uint32_t live_thread_count  = 0u;
    uint32_t ready_thread_count = 0u;
    uint32_t active_alarm_count = 0u;
};

class VjOsThreadScheduler {
public:
    VjOsThreadScheduler() = default;

    void reset();

    // ---- Thread Lifecycle & Priority Scheduling (0 = highest, 31 = lowest) ----
    bool os_create_thread(
        uint32_t thread_id,
        uint32_t entry_token,
        uint32_t arg_token,
        uint32_t stack_base_token,
        uint32_t stack_size,
        int32_t priority,
        bool detached = false,
        std::string debug_name = {}
    );

    // Returns previous suspend count, or -1 if thread_id is invalid/moribund.
    int32_t os_resume_thread(uint32_t thread_id);
    int32_t os_suspend_thread(uint32_t thread_id);

    bool os_set_thread_priority(uint32_t thread_id, int32_t new_priority);
    [[nodiscard]] int32_t os_get_thread_priority(uint32_t thread_id) const noexcept;

    // Yields the running thread to the back of its same-priority ready queue.
    uint32_t os_yield_thread();

    // Exits the currently running thread (or specified thread via cancel).
    bool os_exit_thread(uint32_t exit_value = 0u);
    bool os_cancel_thread(uint32_t thread_id);

    // ---- Thread Wait Queues ----
    bool os_init_thread_queue(uint32_t queue_id);
    bool os_sleep_thread(uint32_t queue_id);
    uint32_t os_wakeup_thread(uint32_t queue_id);

    // ---- Blocking & Non-Blocking Message Queues ----
    bool os_init_message_queue(uint32_t queue_id, uint32_t capacity);
    OsSchedMsgStatus os_send_message(uint32_t queue_id, uint32_t msg, OsSchedMsgFlags flags);
    OsSchedMsgStatus os_jam_message(uint32_t queue_id, uint32_t msg, OsSchedMsgFlags flags);
    OsSchedMsgStatus os_receive_message(uint32_t queue_id, uint32_t& out_msg, OsSchedMsgFlags flags);

    // ---- Tick-Driven Alarms (VI Retrace & Decrementer Boundaries) ----
    bool os_create_alarm(uint32_t alarm_id);
    bool os_set_alarm(uint32_t alarm_id, uint64_t delay_ticks, OsSchedAlarmCallback cb, uint32_t user_tag = 0u);
    bool os_set_periodic_alarm(
        uint32_t alarm_id,
        uint64_t start_tick,
        uint64_t period_ticks,
        OsSchedAlarmCallback cb,
        uint32_t user_tag = 0u
    );
    bool os_cancel_alarm(uint32_t alarm_id);

    // Advances scheduler clock and fires all due alarms in ascending fire_tick order.
    uint32_t advance_ticks(uint64_t delta_ticks);
    uint32_t on_vi_retrace(uint64_t ticks_per_retrace = kOsSchedTicksPerViRetrace);
    uint32_t on_decrementer_tick(uint64_t dec_ticks);

    // ---- Inspection & Diagnostics ----
    [[nodiscard]] uint32_t os_get_current_thread() const noexcept { return current_thread_id_; }
    [[nodiscard]] const OsSchedThread* find_thread(uint32_t thread_id) const noexcept;
    [[nodiscard]] const OsSchedMsgQueue* find_message_queue(uint32_t queue_id) const noexcept;
    [[nodiscard]] const OsSchedAlarm* find_alarm(uint32_t alarm_id) const noexcept;
    [[nodiscard]] uint64_t current_tick() const noexcept { return current_tick_; }
    [[nodiscard]] OsSchedStats stats() const noexcept;
    [[nodiscard]] const std::vector<OsSchedDispatchEvent>& dispatch_history() const noexcept {
        return dispatch_history_;
    }

private:
    static bool is_valid_priority(int32_t priority) noexcept {
        return priority >= kOsSchedMinPriority && priority <= kOsSchedMaxPriority;
    }

    void enqueue_ready_back(uint32_t thread_id);
    void enqueue_ready_front(uint32_t thread_id);
    void remove_from_ready_queues(uint32_t thread_id);
    void remove_from_all_wait_queues(uint32_t thread_id);
    std::optional<uint32_t> pop_highest_ready_thread();
    int32_t highest_ready_priority() const noexcept;
    void reschedule(bool allow_preempt);
    void record_dispatch(uint32_t prev_id, uint32_t next_id, bool preempted);
    OsSchedMsgStatus enqueue_message_impl(uint32_t queue_id, uint32_t msg, OsSchedMsgFlags flags, bool jam_front);
    void wake_thread_from_wait(uint32_t thread_id);
    uint32_t fire_due_alarms();

    std::unordered_map<uint32_t, OsSchedThread>      threads_{};
    std::array<std::deque<uint32_t>, kOsSchedPriorityLevels> ready_queues_{};
    std::unordered_map<uint32_t, OsSchedThreadQueue> thread_queues_{};
    std::unordered_map<uint32_t, OsSchedMsgQueue>    msg_queues_{};
    std::unordered_map<uint32_t, OsSchedAlarm>       alarms_{};
    std::vector<OsSchedDispatchEvent>                dispatch_history_{};

    uint32_t current_thread_id_  = 0u;
    uint64_t current_tick_       = 0ull;
    uint64_t vi_retrace_count_   = 0ull;
    uint64_t decrementer_events_ = 0ull;
    uint64_t context_switches_   = 0ull;
    uint64_t preemptions_        = 0ull;
    uint64_t yields_             = 0ull;
    uint64_t alarms_fired_       = 0ull;
};

} // namespace vj::runtime

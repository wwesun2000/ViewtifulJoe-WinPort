#pragma once

// ============================================================================
// Viewtiful Joe WinPort — MCP Execution Breakpoint & Masked Data Watchpoint Engine
// Standalone C++20, zero external JSON deps, zero Win32 header dependency.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vj::mcp {

enum class McpBpWatchAccess : uint8_t {
    Read      = 1u,
    Write     = 2u,
    ReadWrite = 3u
};

enum class McpBpBreakReason : uint8_t {
    None            = 0u,
    ExecBreakpoint  = 1u,
    DataWatchpoint  = 2u,
    SingleStep      = 3u
};

struct McpExecBreakpoint {
    uint32_t    id              = 0u;
    uint32_t    pc              = 0u;
    uint64_t    required_hits   = 1ull; // Trigger when hit_count >= required_hits
    uint64_t    hit_count       = 0ull;
    bool        enabled         = true;
    bool        one_shot        = false;
    std::string label;
};

struct McpMaskedWatchpoint {
    uint32_t                id                    = 0u;
    uint32_t                addr                  = 0u;
    uint32_t                size_bytes            = 4u;
    uint32_t                value_mask            = 0xFFFFFFFFu;
    McpBpWatchAccess        access                = McpBpWatchAccess::Write;
    bool                    only_on_masked_change = true; // (old & mask) != (new & mask)
    std::optional<uint32_t> expected_masked_value;        // Optional (new & mask) == (expected & mask)
    uint64_t                required_hits         = 1ull; // Trigger when hit_count >= required_hits
    uint64_t                hit_count             = 0ull;
    bool                    enabled               = true;
    bool                    one_shot              = false;
    std::string             label;
};

struct McpBreakNotification {
    uint64_t         seq_id        = 0ull;
    McpBpBreakReason reason        = McpBpBreakReason::None;
    uint32_t         entry_id      = 0u; // 0 for SingleStep
    uint32_t         pc            = 0u;
    uint32_t         access_addr   = 0u;
    uint32_t         access_size   = 0u;
    McpBpWatchAccess access_kind   = McpBpWatchAccess::Write;
    uint32_t         old_value     = 0u;
    uint32_t         new_value     = 0u;
    uint32_t         applied_mask  = 0u;
    uint64_t         hit_count     = 0ull;
    uint32_t         frame_index   = 0u;
    std::string      label;
};

struct McpBpEngineStats {
    size_t   exec_breakpoint_count  = 0u;
    size_t   data_watchpoint_count  = 0u;
    size_t   notification_count     = 0u;
    uint64_t total_exec_breaks      = 0ull;
    uint64_t total_watch_breaks     = 0ull;
    uint64_t total_step_breaks      = 0ull;
    bool     single_step_armed      = false;
    uint32_t single_step_remaining  = 0u;
};

class VjMcpBreakpointEngine {
public:
    static constexpr size_t   kMaxExecBreakpoints = 256u;
    static constexpr size_t   kMaxDataWatchpoints = 256u;
    static constexpr size_t   kMaxNotifications   = 512u;
    static constexpr uint32_t kMaxWatchRangeBytes = 4096u;

    VjMcpBreakpointEngine() = default;

    // --- Execution Breakpoints ---
    [[nodiscard]] uint32_t add_exec_breakpoint(
        uint32_t pc,
        const std::string& label,
        std::string& out_err,
        uint64_t required_hits = 1ull,
        bool one_shot = false
    );
    bool remove_exec_breakpoint(uint32_t id);
    bool set_exec_breakpoint_enabled(uint32_t id, bool enabled);
    bool reset_exec_breakpoint_hits(uint32_t id);
    void clear_exec_breakpoints() noexcept;
    [[nodiscard]] const McpExecBreakpoint* find_exec_breakpoint(uint32_t id) const noexcept;
    [[nodiscard]] const std::vector<McpExecBreakpoint>& exec_breakpoints() const noexcept {
        return exec_breakpoints_;
    }

    // --- Masked Data Watchpoints ---
    [[nodiscard]] uint32_t add_data_watchpoint(
        uint32_t addr,
        uint32_t size_bytes,
        McpBpWatchAccess access,
        uint32_t value_mask,
        const std::string& label,
        std::string& out_err,
        bool only_on_masked_change = true,
        uint64_t required_hits = 1ull,
        std::optional<uint32_t> expected_masked_value = std::nullopt,
        bool one_shot = false
    );
    bool remove_data_watchpoint(uint32_t id);
    bool set_data_watchpoint_enabled(uint32_t id, bool enabled);
    bool reset_data_watchpoint_hits(uint32_t id);
    void clear_data_watchpoints() noexcept;
    [[nodiscard]] const McpMaskedWatchpoint* find_data_watchpoint(uint32_t id) const noexcept;
    [[nodiscard]] const std::vector<McpMaskedWatchpoint>& data_watchpoints() const noexcept {
        return data_watchpoints_;
    }

    // --- Single-Step Control ---
    bool arm_single_step(uint32_t step_count, std::string& out_err);
    void cancel_single_step() noexcept;
    [[nodiscard]] bool is_single_step_armed() const noexcept { return single_step_armed_; }
    [[nodiscard]] uint32_t single_step_remaining() const noexcept { return single_step_remaining_; }

    // --- Runtime Evaluation Hooks ---
    // Evaluates execution breakpoints and single-step counter at `pc`.
    // Returns the first triggered break notification (if any).
    [[nodiscard]] std::optional<McpBreakNotification> evaluate_exec(
        uint32_t pc,
        uint32_t frame_index
    );

    // Evaluates masked data watchpoints on a read/write memory access.
    // Returns all triggered break notifications for this access.
    [[nodiscard]] std::vector<McpBreakNotification> evaluate_memory_access(
        uint32_t access_addr,
        uint32_t access_size,
        McpBpWatchAccess access_kind,
        uint32_t old_value,
        uint32_t new_value,
        uint32_t pc,
        uint32_t frame_index
    );

    // --- Notifications & Diagnostics ---
    [[nodiscard]] const std::vector<McpBreakNotification>& notifications() const noexcept {
        return notifications_;
    }
    void clear_notifications() noexcept { notifications_.clear(); }
    void reset_all() noexcept;
    [[nodiscard]] McpBpEngineStats stats() const noexcept;

    // --- JSON Serialization ---
    [[nodiscard]] static std::string reason_to_string(McpBpBreakReason reason) noexcept;
    [[nodiscard]] static std::string access_to_string(McpBpWatchAccess access) noexcept;
    [[nodiscard]] static std::string serialize_notification_json(const McpBreakNotification& notif);
    [[nodiscard]] static std::string serialize_notifications_json(
        const std::vector<McpBreakNotification>& items,
        size_t max_entries = 64u
    );
    [[nodiscard]] std::string serialize_state_json() const;

private:
    static bool access_matches(McpBpWatchAccess watch_kind, McpBpWatchAccess event_kind) noexcept;
    static bool ranges_overlap(
        uint32_t a_addr,
        uint32_t a_size,
        uint32_t b_addr,
        uint32_t b_size
    ) noexcept;
    static std::string json_escape(std::string_view raw);
    static std::string format_hex_u32(uint32_t val);

    void record_notification(const McpBreakNotification& notif);

    uint32_t                          next_exec_id_          = 1u;
    uint32_t                          next_watch_id_         = 1u;
    uint64_t                          next_seq_id_           = 1ull;
    bool                              single_step_armed_     = false;
    uint32_t                          single_step_remaining_ = 0u;
    uint64_t                          total_exec_breaks_     = 0ull;
    uint64_t                          total_watch_breaks_    = 0ull;
    uint64_t                          total_step_breaks_     = 0ull;
    std::vector<McpExecBreakpoint>    exec_breakpoints_;
    std::vector<McpMaskedWatchpoint>  data_watchpoints_;
    std::vector<McpBreakNotification> notifications_;
};

} // namespace vj::mcp

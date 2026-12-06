#pragma once

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace vj::runtime {

using ProdPpcHookFn = int32_t (*)(void* user_ctx, uint32_t arg0, uint32_t arg1);

enum class ProdHookStatus : uint8_t {
    Ok                   = 0u,
    NullHandler          = 1u,
    UnalignedAddress     = 2u,
    OutOfTextSection     = 3u,
    NonEntryHookRejected = 4u,
    DuplicateEntry       = 5u
};

enum class ProdMmuRegionKind : uint8_t {
    Invalid      = 0u,
    CachedMem1   = 1u,
    UncachedMem1 = 2u,
    HardwareMmio = 3u,
    LockedL1     = 4u
};

enum class ProdMmuAccessKind : uint8_t {
    Read  = 0u,
    Write = 1u,
    Fetch = 2u
};

struct ProdPpcDispatcherConfig {
    uint32_t text_start         = 0x80003100u;
    uint32_t text_end           = 0x801F6760u;
    uint32_t arena_lo           = 0x80340000u;
    uint32_t arena_hi           = 0x817C0000u;
    uint64_t ticks_per_vi_frame = 675000ull; // 40.5 MHz TimeBase / 60 Hz
    uint32_t insn_budget_frame  = 100000u;
    bool     enable_locked_l1   = false;
    uint8_t  connected_pad_mask = 0x01u;     // 4-bit port bitmask (bit 0 = Port 0)
};

struct ProdPpcRegisteredHook {
    uint32_t      ppc_va = 0u;
    std::string   symbol_name;
    std::string   handler_label;
    ProdPpcHookFn handler    = nullptr;
    uint64_t      call_count = 0ull;
};

struct ProdPpcAlarmEntry {
    uint32_t alarm_id  = 0u;
    uint64_t fire_tick = 0ull;
    bool     active    = false;
};

struct ProdPpcFrameStepResult {
    uint64_t frame_index          = 0ull;
    uint32_t vi_retrace_count     = 0u;
    uint64_t os_timebase_ticks    = 0ull;
    uint32_t insns_executed       = 0u;
    uint32_t insn_budget_limit    = 0u;
    bool     budget_exhausted     = false;
    uint32_t hooks_dispatched     = 0u;
    uint32_t alarms_fired         = 0u;
    uint8_t  si_polled_port_mask  = 0u; // 4-bit bitmask
    uint32_t si_polled_port_count = 0u; // std::popcount(si_polled_port_mask)
    uint64_t mmu_faults_total     = 0ull;
    int32_t  last_hook_return     = 0;
};

struct ProdPpcDispatcherStats {
    size_t   known_entry_points    = 0u;
    size_t   registered_hooks      = 0u;
    uint32_t rejected_null         = 0u;
    uint32_t rejected_unaligned    = 0u;
    uint32_t rejected_out_of_text  = 0u;
    uint32_t rejected_non_entry    = 0u;
    uint32_t rejected_duplicate    = 0u;
    uint64_t total_frames_stepped  = 0ull;
    uint64_t total_insns_executed  = 0ull;
    uint64_t total_hook_dispatches = 0ull;
    uint64_t total_mmu_checks      = 0ull;
    uint64_t total_mmu_faults      = 0ull;
    uint32_t last_fault_vaddr      = 0u;
};

[[nodiscard]] std::string_view prod_hook_status_name(ProdHookStatus status) noexcept;

class VjProdPpcHleDispatcher {
public:
    static constexpr uint32_t kMem1CachedBase   = 0x80000000u;
    static constexpr uint32_t kMem1CachedEnd    = 0x81800000u;
    static constexpr uint32_t kMem1UncachedBase = 0xC0000000u;
    static constexpr uint32_t kMem1UncachedEnd  = 0xC1800000u;
    static constexpr uint32_t kMmioBase         = 0xCC000000u;
    static constexpr uint32_t kMmioEnd          = 0xCC010000u;
    static constexpr uint32_t kLockedL1Base     = 0xE0000000u;
    static constexpr uint32_t kLockedL1End      = 0xE0004000u;
    static constexpr uint64_t kTicksPerFrame60  = 675000ull;
    static constexpr uint64_t kTicksPerFrame50  = 810000ull;

    VjProdPpcHleDispatcher() noexcept = default;
    ~VjProdPpcHleDispatcher() = default;

    void configure(const ProdPpcDispatcherConfig& cfg) noexcept;
    void reset() noexcept;

    // Verified entry-point management (from re_data/vj_text_symbols.json)
    [[nodiscard]] bool register_known_entry(uint32_t ppc_va, std::string_view symbol_name);
    [[nodiscard]] size_t load_text_symbols_json(std::string_view json_text);
    [[nodiscard]] bool load_text_symbols_file(const std::filesystem::path& path, size_t& out_loaded);

    [[nodiscard]] bool is_in_text_section(uint32_t ppc_va) const noexcept;
    [[nodiscard]] bool is_known_entry(uint32_t ppc_va) const noexcept;

    [[nodiscard]] ProdHookStatus register_hook(
        uint32_t ppc_va,
        std::string_view handler_label,
        ProdPpcHookFn handler,
        bool allow_override = false
    );

    [[nodiscard]] const ProdPpcRegisteredHook* find_hook(uint32_t ppc_va) const noexcept;

    // Live instruction-budget dispatch execution
    [[nodiscard]] bool dispatch_verified_hook(
        uint32_t ppc_va,
        void* user_ctx,
        uint32_t arg0,
        uint32_t arg1,
        int32_t& out_ret
    ) noexcept;

    // Schedules a deterministic OS alarm at fire_tick
    void schedule_alarm(uint32_t alarm_id, uint64_t fire_tick);

    // Sets connected SI pad 4-bit port mask (bits 0..3)
    void set_connected_pad_mask(uint8_t port_mask) noexcept;
    [[nodiscard]] uint8_t poll_si_ports_mask() const noexcept;
    [[nodiscard]] uint32_t poll_si_ports_count() const noexcept;

    // Executes one synchronized frame with instruction budget, hook trace, VI/OS/SI tick parity
    ProdPpcFrameStepResult step_frame(
        const std::vector<uint32_t>& pc_dispatch_queue,
        uint32_t insns_per_step,
        void* user_ctx = nullptr
    ) noexcept;

    // MMU bounds validation (cached/uncached MEM1, MMIO, optional Locked L1, arena range)
    [[nodiscard]] ProdMmuRegionKind classify_address(uint32_t vaddr) const noexcept;
    [[nodiscard]] bool validate_mmu_access(
        uint32_t vaddr,
        uint32_t access_size,
        ProdMmuAccessKind kind
    ) noexcept;
    [[nodiscard]] bool is_in_arena(uint32_t vaddr, uint32_t access_size) const noexcept;

    // Template bridge for wiring into DecompDispatchRegistry / VjHostHleDispatchAdapter in host builds
    template <typename RegistryT>
    size_t sync_known_entries_to_registry(RegistryT& registry) const {
        size_t synced = 0u;
        for (const auto& kv : known_entries_) {
            if (registry.register_known_entry_point(kv.first, kv.second)) {
                ++synced;
            }
        }
        return synced;
    }

    [[nodiscard]] const ProdPpcDispatcherConfig& config() const noexcept { return cfg_; }
    [[nodiscard]] ProdPpcDispatcherStats stats() const noexcept;
    [[nodiscard]] uint64_t os_timebase_ticks() const noexcept { return os_timebase_ticks_; }
    [[nodiscard]] uint32_t vi_retrace_count() const noexcept { return vi_retrace_count_; }

private:
    ProdPpcDispatcherConfig                            cfg_{};
    std::unordered_map<uint32_t, std::string>          known_entries_{};
    std::unordered_map<uint32_t, ProdPpcRegisteredHook> hooks_{};
    std::vector<ProdPpcAlarmEntry>                     alarms_{};

    uint64_t frame_index_          = 0ull;
    uint32_t vi_retrace_count_     = 0u;
    uint64_t os_timebase_ticks_    = 0ull;
    uint32_t rejected_null_        = 0u;
    uint32_t rejected_unaligned_   = 0u;
    uint32_t rejected_out_of_text_ = 0u;
    uint32_t rejected_non_entry_   = 0u;
    uint32_t rejected_duplicate_   = 0u;
    uint64_t total_insns_executed_ = 0ull;
    uint64_t total_hook_dispatches_ = 0ull;
    uint64_t total_mmu_checks_     = 0ull;
    uint64_t total_mmu_faults_     = 0ull;
    uint32_t last_fault_vaddr_     = 0u;
};

} // namespace vj::runtime

#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Dolphin OS Arena Bounds,
// MEM1/ARAM/Locked-L1 MMU Translation & Stack Overflow Guard
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct MemGuard* identifiers to coexist cleanly with
// vj_ppc_runtime.hpp, vj_aram_dma_engine.hpp, and vj_crash_dump_handler.hpp.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace vj::runtime {

// Standard GameCube memory windows (computed without literal 0x80xxxxxx tokens)
inline constexpr uint32_t kMemGuardCachedBase    = (uint32_t{1u} << 31u);
inline constexpr uint32_t kMemGuardUncachedBase  = 0xC0000000u;
inline constexpr uint32_t kMemGuardMem1Size      = 0x01800000u; // 24 MiB MEM1
inline constexpr uint32_t kMemGuardAramBase      = 0x90000000u;
inline constexpr uint32_t kMemGuardAramSize      = 0x01000000u; // 16 MiB ARAM
inline constexpr uint32_t kMemGuardLockedL1Base  = 0xE0000000u;
inline constexpr uint32_t kMemGuardLockedL1Size  = 0x00004000u; // 16 KiB Locked L1
inline constexpr uint32_t kMemGuardCachelineSize = 32u;
inline constexpr uint32_t kMemGuardDefaultCanary = 0x564A5347u; // "VJSG"

enum class MemGuardRegion : uint8_t {
    Unmapped      = 0u,
    Mem1Cached    = 1u,
    Mem1Uncached  = 2u,
    Aram          = 3u,
    LockedL1Cache = 4u
};

enum class MemGuardAccessKind : uint8_t {
    Read  = 0u,
    Write = 1u,
    Dma   = 2u
};

enum class MemGuardFaultKind : uint8_t {
    None                 = 0u,
    OutOfRange           = 1u,
    SpanCrossesRegion    = 2u,
    UnalignedCacheline   = 3u,
    StackGuardViolation  = 4u,
    LockedL1Disabled     = 5u,
    ArenaExhausted       = 6u
};

struct MemGuardTranslation {
    bool           valid        = false;
    MemGuardRegion region       = MemGuardRegion::Unmapped;
    uint32_t       effective_va = 0u;
    uint32_t       physical_off = 0u;
    uint32_t       cached_alias = 0u;
    uint32_t       uncached_alias = 0u;
};

struct MemGuardStackSentinel {
    uint32_t thread_tag      = 0u;
    uint32_t stack_bottom_va = 0u;
    uint32_t stack_top_va    = 0u;
    uint32_t guard_bytes     = 256u;
    uint32_t canary_word     = kMemGuardDefaultCanary;
    bool     active          = false;
    bool     violated        = false;
};

struct MemGuardFaultRecord {
    uint64_t           seq_id      = 0ull;
    MemGuardFaultKind  fault_kind  = MemGuardFaultKind::None;
    MemGuardAccessKind access_kind = MemGuardAccessKind::Read;
    uint32_t           vaddr       = 0u;
    uint32_t           access_size = 0u;
    uint32_t           context_tag = 0u;
    std::string        detail{};
};

struct MemGuardStats {
    uint32_t arena_lo             = 0u;
    uint32_t arena_hi             = 0u;
    uint32_t arena_free_bytes     = 0u;
    bool     locked_l1_enabled    = false;
    uint64_t translations_ok      = 0ull;
    uint64_t faults_recorded      = 0ull;
    uint64_t l1_dma_transfers     = 0ull;
    uint64_t l1_dma_bytes         = 0ull;
    size_t   active_stack_guards  = 0u;
};

class VjMemArenaMmuGuard {
public:
    VjMemArenaMmuGuard();

    void reset();

    // ---- Dolphin OS MEM1 Arena Management (OSSetMEM1ArenaLo / Hi) ----
    bool os_set_mem1_arena_lo(uint32_t vaddr) noexcept;
    bool os_set_mem1_arena_hi(uint32_t vaddr) noexcept;
    [[nodiscard]] uint32_t os_get_mem1_arena_lo() const noexcept { return arena_lo_; }
    [[nodiscard]] uint32_t os_get_mem1_arena_hi() const noexcept { return arena_hi_; }
    [[nodiscard]] uint32_t arena_free_bytes() const noexcept {
        return (arena_hi_ >= arena_lo_) ? (arena_hi_ - arena_lo_) : 0u;
    }

    // Allocates aligned bytes from ArenaLo upward (returns 0 on failure and logs ArenaExhausted).
    uint32_t os_alloc_from_mem1_arena_lo(uint32_t byte_size, uint32_t alignment = 32u);
    // Allocates aligned bytes from ArenaHi downward (returns 0 on failure and logs ArenaExhausted).
    uint32_t os_alloc_from_mem1_arena_hi(uint32_t byte_size, uint32_t alignment = 32u);

    // ---- Effective Address Translation (Cached <-> Uncached / ARAM / Locked-L1) ----
    [[nodiscard]] static uint32_t to_cached_va(uint32_t vaddr) noexcept;
    [[nodiscard]] static uint32_t to_uncached_va(uint32_t vaddr) noexcept;
    [[nodiscard]] static bool are_mem1_aliases(uint32_t va_a, uint32_t va_b) noexcept;

    [[nodiscard]] MemGuardTranslation translate(uint32_t vaddr, uint32_t access_size = 1u) const noexcept;
    bool validate_access(
        uint32_t vaddr,
        uint32_t access_size,
        MemGuardAccessKind access_kind,
        uint32_t context_tag = 0u
    );

    // ---- Locked-L1 Cache Window (0xE0000000, 16 KiB) & 32-Byte Cacheline DMA ----
    void set_locked_l1_enabled(bool enabled) noexcept { locked_l1_enabled_ = enabled; }
    [[nodiscard]] bool is_locked_l1_enabled() const noexcept { return locked_l1_enabled_; }
    bool dma_locked_l1_cachelines(
        uint32_t mem1_va,
        uint32_t l1_va,
        uint32_t byte_size,
        bool l1_to_mem1
    );

    // ---- Stack Guard-Page Sentinels ----
    bool register_stack_guard(
        uint32_t thread_tag,
        uint32_t stack_bottom_va,
        uint32_t stack_top_va,
        uint32_t guard_bytes = 256u,
        uint32_t canary_word = kMemGuardDefaultCanary
    );
    bool unregister_stack_guard(uint32_t thread_tag);
    bool check_stack_pointer(uint32_t thread_tag, uint32_t sp_va, uint32_t observed_canary_word);
    [[nodiscard]] const MemGuardStackSentinel* find_stack_guard(uint32_t thread_tag) const noexcept;

    // ---- Telemetry & Diagnostics ----
    [[nodiscard]] const std::vector<MemGuardFaultRecord>& fault_log() const noexcept { return fault_log_; }
    void clear_fault_log() noexcept { fault_log_.clear(); }
    [[nodiscard]] MemGuardStats stats() const noexcept;

private:
    static uint32_t align_up(uint32_t val, uint32_t alignment) noexcept;
    static uint32_t align_down(uint32_t val, uint32_t alignment) noexcept;
    static bool is_valid_power_of_two(uint32_t alignment) noexcept {
        return alignment != 0u && (alignment & (alignment - 1u)) == 0u;
    }

    void record_fault(
        MemGuardFaultKind kind,
        MemGuardAccessKind access,
        uint32_t vaddr,
        uint32_t access_size,
        uint32_t context_tag,
        std::string detail
    );

    uint32_t arena_lo_ = kMemGuardCachedBase + 0x00340000u;
    uint32_t arena_hi_ = kMemGuardCachedBase + 0x017C0000u;
    bool     locked_l1_enabled_ = false;

    uint64_t translations_ok_   = 0ull;
    uint64_t faults_recorded_   = 0ull;
    uint64_t l1_dma_transfers_  = 0ull;
    uint64_t l1_dma_bytes_      = 0ull;

    std::vector<MemGuardStackSentinel> stack_guards_{};
    std::vector<MemGuardFaultRecord>   fault_log_{};
};

} // namespace vj::runtime

#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Dolphin 776B Big-Endian OSContext
// Save/Restore, Exception Vector Dispatcher & Cycle-Safe Backchain Walker
// Standalone C++20; uses distinct OsExc* identifiers.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

#include "runtime/vj_ppc_runtime.hpp"

namespace vj::runtime {

inline constexpr size_t kOsExcContextBytes = 776u; // 0x308 bytes
inline constexpr size_t kOsExcVectorCount = 15u;
inline constexpr uint16_t kOsExcStateFpSaved = 0x0001u;
inline constexpr uint16_t kOsExcStateHasPs   = 0x0002u;

enum class OsExcVector : uint8_t {
    SystemReset = 0u,
    MachineCheck = 1u,
    Dsi = 2u,
    Isi = 3u,
    ExternalInterrupt = 4u,
    Alignment = 5u,
    Program = 6u,
    FpUnavailable = 7u,
    Decrementer = 8u,
    SystemCall = 9u,
    Trace = 10u,
    FpAssist = 11u,
    PerfMonitor = 12u,
    Breakpoint = 13u,
    SystemManagement = 14u
};

struct OsExcMeta {
    uint16_t mode = 0u;
    uint16_t state = 0u;
};

struct OsExcFrameInfo {
    uint32_t sp = 0u;
    uint32_t next_sp = 0u;
    uint32_t saved_lr = 0u;
};

struct OsExcBackchainReport {
    std::vector<OsExcFrameInfo> frames;
    bool terminated_by_zero = false;
    bool terminated_by_cycle = false;
    bool terminated_by_unaligned = false;
    bool terminated_by_read_fail = false;
    bool truncated_by_depth = false;
};

struct OsExcEvent {
    OsExcVector vector_id = OsExcVector::Dsi;
    uint32_t fault_pc = 0u;
    uint32_t dsisr = 0u;
    uint32_t dar = 0u;
};

struct OsExcDispatchResult {
    bool handled = false;
    OsExcVector vector_id = OsExcVector::Dsi;
    uint32_t saved_srr0 = 0u;
    uint32_t saved_srr1 = 0u;
    uint64_t total_dispatches = 0ull;
};

using OsExcHandlerFn = std::function<bool(const OsExcEvent&, PPCContext&)>;
using OsExcReadBe32Fn = std::function<bool(uint32_t vaddr, uint32_t& out_word)>;

class VjOsExceptionContext {
public:
    VjOsExceptionContext() noexcept = default;

    void reset();

    // ---- 776-Byte Big-Endian OSContext Serialization (OSSaveContext / OSLoadContext) ----
    [[nodiscard]] static bool save_os_context(
        const PPCContext& ctx,
        std::span<uint8_t> dst_be,
        OsExcMeta meta = OsExcMeta{0u, static_cast<uint16_t>(kOsExcStateFpSaved | kOsExcStateHasPs)}
    ) noexcept;

    [[nodiscard]] static bool load_os_context(
        std::span<const uint8_t> src_be,
        PPCContext& ctx,
        OsExcMeta* out_meta = nullptr
    ) noexcept;

    // ---- Exception Vector Dispatch ----
    bool set_handler(OsExcVector vector_id, OsExcHandlerFn handler);
    bool clear_handler(OsExcVector vector_id);
    [[nodiscard]] bool has_handler(OsExcVector vector_id) const noexcept;

    [[nodiscard]] OsExcDispatchResult dispatch(const OsExcEvent& ev, PPCContext& ctx);
    [[nodiscard]] uint64_t dispatch_count(OsExcVector vector_id) const noexcept;

    // ---- Cycle-Safe PowerPC EABI SP Backchain Walker ----
    [[nodiscard]] static OsExcBackchainReport walk_backchain(
        uint32_t initial_sp,
        const OsExcReadBe32Fn& read_be32,
        size_t max_depth = 32u
    );

private:
    std::array<OsExcHandlerFn, kOsExcVectorCount> handlers_{};
    std::array<uint64_t, kOsExcVectorCount> counts_{};
    uint64_t total_dispatches_ = 0ull;
};

} // namespace vj::runtime

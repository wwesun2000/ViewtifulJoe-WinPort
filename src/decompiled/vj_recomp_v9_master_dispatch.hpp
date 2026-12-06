#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace vj::decompiled {

// PPC Static Recompilation Slice #10: Master Verified Dispatch Registry (VjV9).
// Strictly verified GVFJ08 Rev 0 .text bounds: 0x80003100 .. 0x801F6760.

inline constexpr uint32_t kVjV9TextRangeMin = 0x80003100u;
inline constexpr uint32_t kVjV9TextRangeMax = 0x801F6760u;

enum class VjV9RecompSliceKind : uint8_t {
    StageVfxCam = 4u,
    AxDvdStream = 5u,
    GxMtxLighting = 6u,
    BossEnemyAi = 7u,
    PlayerVWatchFsm = 8u,
    PadCardExi = 9u
};

struct VjV9MasterDispatchContext {
    uint32_t frame_ticks = 0u;
    uint32_t last_dispatched_va = 0u;
    VjV9RecompSliceKind last_slice = VjV9RecompSliceKind::StageVfxCam;
    uint64_t total_dispatches = 0ull;
};

using VjV9MasterHandlerFn = void (*)(VjV9MasterDispatchContext& ctx) noexcept;

struct VjV9MasterDispatchEntry {
    uint32_t verified_guest_va = 0u;
    VjV9RecompSliceKind slice_kind = VjV9RecompSliceKind::StageVfxCam;
    const char* symbol_name = "";
    VjV9MasterHandlerFn handler = nullptr;
};

inline constexpr size_t kVjV9MasterRegistryCount = 16u;

class VjV9MasterDispatchRegistry {
public:
    VjV9MasterDispatchRegistry() noexcept = default;

    // Strictly sorted ascending verified-address table (0 duplicates, 100% within 0x80003100..0x801F6760).
    [[nodiscard]] static const std::array<VjV9MasterDispatchEntry, kVjV9MasterRegistryCount>& table() noexcept;

    // Verifies table is strictly sorted, duplicate-free, and inside GVFJ08 .text bounds.
    [[nodiscard]] static bool verify_registry_integrity() noexcept;

    // O(log N) binary-search lookup & dispatch by verified guest VA.
    [[nodiscard]] static const VjV9MasterDispatchEntry* find_by_va(uint32_t guest_va) noexcept;
    [[nodiscard]] static bool dispatch_va(uint32_t guest_va, VjV9MasterDispatchContext& ctx) noexcept;
};

} // namespace vj::decompiled

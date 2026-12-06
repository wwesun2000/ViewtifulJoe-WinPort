#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Lifted GVFJ08 Main Loop, Fiber Scheduler
// & Soft-Reset Pipeline Hooks
// Lifts verified GVFJ08 Rev 0 entry hooks from re_anchors_phase4_gameplay.json:
//   0x800E1D58, 0x800E1E0C, 0x800E53F0, 0x800E39B4, 0x800E272C, 0x800E529C,
//   0x800E389C, 0x800E28E8, 0x800E2960, 0x800E21D4, 0x800E2414, 0x8000B480,
//   0x80122FC0
// Enforces deterministic per-frame tick order, g_sys+0xB4 frame counter
// increment, and kGSysSoftResetMask soft-reset detection & cleanup.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <vector>

#include "decompiled/vj_decomp_abi_types.hpp"
#include "decompiled/vj_decomp_dispatch_registry.hpp"
#include "runtime/vj_ppc_runtime.hpp"

namespace vj::decompiled {

namespace main_loop_fiber_addrs {

inline constexpr uint32_t kMainLoopEntry          = 0x800E1D58u;
inline constexpr uint32_t kOsViMemInit            = 0x800E1E0Cu;
inline constexpr uint32_t kSubsystemInit          = 0x800E53F0u;
inline constexpr uint32_t kRegisterRootFiber      = 0x800E39B4u;
inline constexpr uint32_t kGxFrameBeginViewport   = 0x800E272Cu;
inline constexpr uint32_t kDiscAndResetGate       = 0x800E529Cu;
inline constexpr uint32_t kFiberSchedulerTick     = 0x800E389Cu;
inline constexpr uint32_t kSceneRenderCommit      = 0x800E28E8u;
inline constexpr uint32_t kPostRenderOverlayCopy  = 0x800E2960u;
inline constexpr uint32_t kXfbSwapAndPresent      = 0x800E21D4u;
inline constexpr uint32_t kSoftResetCleanup       = 0x800E2414u;
inline constexpr uint32_t kDvdAramWorkerPoll      = 0x8000B480u;
inline constexpr uint32_t kAudioSeqTick           = 0x80122FC0u;

} // namespace main_loop_fiber_addrs

struct MainLoopFiberVerifiedSymbolEntry {
    uint32_t    ppc_va;
    const char* symbol_name;
};

struct MainLoopFiberRegistrationResult {
    size_t registered_count = 0u;
    size_t failed_count     = 0u;
    size_t total_attempted  = 0u;
};

struct LiftedFiberSlot {
    uint32_t fiber_id   = 0u;
    uint32_t entry_va   = 0u;
    uint32_t tick_count = 0u;
    bool     active     = false;
};

struct MainLoopRuntimeStats {
    bool     os_vi_initialized      = false;
    bool     subsystems_initialized = false;
    bool     root_fiber_registered  = false;
    bool     soft_reset_pending     = false;
    uint32_t frames_stepped         = 0u;
    uint32_t soft_reset_count       = 0u;
    uint32_t audio_ticks            = 0u;
    uint32_t dvd_aram_polls         = 0u;
    uint32_t xfb_swaps              = 0u;
    std::vector<uint32_t> last_frame_tick_order{};
};

class VjLiftGameMainLoopFibers {
public:
    VjLiftGameMainLoopFibers(vj::runtime::Memory& mem, vj::runtime::PPCContext& cpu) noexcept;

    void reset_state() noexcept;

    [[nodiscard]] static MainLoopFiberRegistrationResult register_hooks(
        DecompDispatchRegistry& reg,
        bool allow_override = false);

    [[nodiscard]] static const MainLoopFiberVerifiedSymbolEntry* verified_symbols(
        size_t& out_count) noexcept;

    // Step one complete deterministic frame through the lifted main loop pipeline.
    [[nodiscard]] int32_t step_single_frame(DecompDispatchRegistry& reg) noexcept;

    // Individual lifted anchor handlers
    int32_t on_main_loop_entry() noexcept;
    int32_t on_os_vi_mem_init() noexcept;
    int32_t on_subsystem_init() noexcept;
    int32_t on_register_root_fiber(uint32_t entry_va) noexcept;
    int32_t on_gx_frame_begin_viewport() noexcept;
    int32_t on_disc_and_reset_gate() noexcept;
    int32_t on_fiber_scheduler_tick() noexcept;
    int32_t on_audio_seq_tick() noexcept;
    int32_t on_scene_render_commit() noexcept;
    int32_t on_dvd_aram_worker_poll() noexcept;
    int32_t on_post_render_overlay_copy() noexcept;
    int32_t on_xfb_swap_and_present() noexcept;
    int32_t on_soft_reset_cleanup() noexcept;

    [[nodiscard]] const MainLoopRuntimeStats& stats() const noexcept { return stats_; }
    [[nodiscard]] const std::vector<LiftedFiberSlot>& fibers() const noexcept { return fibers_; }

private:
    void complete_ppc_return() noexcept;

    vj::runtime::Memory*         mem_ = nullptr;
    vj::runtime::PPCContext*     cpu_ = nullptr;
    MainLoopRuntimeStats         stats_{};
    std::vector<LiftedFiberSlot> fibers_{};
    uint32_t                     next_fiber_id_ = 1u;
};

[[nodiscard]] MainLoopFiberRegistrationResult register_main_loop_fiber_hooks(
    DecompDispatchRegistry& reg,
    bool allow_override = false);

} // namespace vj::decompiled

#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Unified VjRuntimeHost Live Coordinator & VFS Bridge
// Cleanly bridges:
//   - VjLiveRuntimeCoordinator (per-frame lifecycle & diagnostics)
//   - VjHostLifecycleSupervisor (FSM transitions, watchdog & ordered shutdown)
//   - VjIsoFstModVfs (priority mod FST override + ISO fallback)
//   - VjModRelHotpatchEngine (bounds-checked MEM1 hotpatch + atomic rollback)
// with full VjRuntimeHost lifecycle callbacks.
// Standalone C++20 (/W4 clean), zero <windows.h> in header.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "vj_host_lifecycle_supervisor.hpp"
#include "vj_iso_fst_mod_vfs.hpp"
#include "vj_live_runtime_coordinator.hpp"
#include "vj_mod_rel_hotpatch_engine.hpp"

namespace vj::runtime {

class VjRuntimeHost;

struct HostCoordinatorAdapterConfig {
    std::string           active_game_id        = "GVFJ08";
    std::filesystem::path mods_root{};
    uint64_t              watchdog_timeout_ms   = 3000ull;
    LiveCoordinatorConfig coordinator_config{};
    IsoFstModVfsConfig    vfs_config{};
    bool                  mount_mods_on_boot    = true;
    bool                  enable_default_mem1_patch_region = true;
};

struct HostLifecycleCallbacks {
    std::function<bool(const std::string& iso_path, std::string& out_msg)> on_boot;
    std::function<bool(std::string& out_msg)>                              on_reset;
    std::function<bool(uint64_t frame_idx, uint32_t vfx_bitmask)>          on_frame_step;
    std::function<void(const HostLifeWatchdogEvent&)>                      on_watchdog_trip;
    std::function<void()>                                                  on_shutdown;
    ModPatchReadMemFn                                                      read_mem;
    ModPatchWriteMemFn                                                     write_mem;
};

struct HostAdapterBootReport {
    bool                      ok                = false;
    bool                      host_booted       = false;
    bool                      iso_attached      = false;
    bool                      mods_mounted      = false;
    LiveCoordinatorInitReport coordinator_init{};
    IsoFstModMountReport      vfs_mount{};
    std::string               message{};
};

struct HostAdapterFrameReport {
    bool                 ok                  = false;
    uint64_t             frame_index         = 0ull;
    LiveFrameBeginReport begin_report{};
    LiveFrameEndReport   end_report{};
    bool                 heartbeat_recorded  = false;
};

struct HostAdapterSnapshot {
    HostLifeState       lifecycle_state      = HostLifeState::Unloaded;
    bool                coordinator_ready    = false;
    uint64_t            frames_completed     = 0ull;
    uint64_t            watchdog_trips       = 0ull;
    size_t              applied_hotpatches   = 0u;
    size_t              rolled_back_on_close = 0u;
    IsoFstModVfsStats   vfs_stats{};
    HostLifeStats       lifecycle_stats{};
};

class VjHostCoordinatorAdapter {
public:
    // Verified GVFJ08 MEM1 data/rodata/bss hotpatch window (strictly outside .text 0x80003100..0x801F6760)
    static constexpr uint32_t kDefaultPatchRegionBase = 0x801F6760u;
    static constexpr uint32_t kDefaultPatchRegionSize = 0x001898A0u; // up to 0x80380000

    explicit VjHostCoordinatorAdapter(
        const HostCoordinatorAdapterConfig& cfg = HostCoordinatorAdapterConfig{}
    );
    ~VjHostCoordinatorAdapter();

    VjHostCoordinatorAdapter(const VjHostCoordinatorAdapter&) = delete;
    VjHostCoordinatorAdapter& operator=(const VjHostCoordinatorAdapter&) = delete;

    // Attaches a live VjRuntimeHost instance and wires default host callbacks & MEM1 read/write.
    void attach_host(VjRuntimeHost* host);
    void set_callbacks(HostLifecycleCallbacks callbacks);

    // Full boot sequence: Unloaded -> Probing -> Booted -> Running.
    HostAdapterBootReport boot(const std::string& iso_path = {});

    // Pause / Resume / Reset lifecycle controls.
    bool pause();
    bool resume();
    bool reset(std::string& out_msg);

    // Unified frame step: coordinator on_frame_begin -> host step callback -> on_frame_end -> watchdog heartbeat.
    HostAdapterFrameReport step_frame(uint64_t frame_index, uint32_t vfx_bitmask, double frame_duration_ms = 16.6667);

    // Advances stalled-frame watchdog timer (returns true when a new watchdog trip occurs).
    bool step_watchdog_ms(uint64_t dt_ms);

    // Mod VFS override helpers.
    [[nodiscard]] bool add_memory_fst_override(
        std::string_view virtual_path,
        std::vector<uint8_t> payload,
        int32_t priority = 10
    );
    [[nodiscard]] IsoFstModLookupResult resolve_fst_path(std::string_view virtual_path);

    // Hotpatch helpers using attached VjRuntimeHost MEM1 or callback memory I/O.
    void allow_hotpatch_region(uint32_t base_addr, uint32_t byte_size, std::string label = {});
    [[nodiscard]] ModPatchApplyResult apply_hotpatch_bundle(const ModPatchBundle& bundle);
    [[nodiscard]] ModPatchApplyResult apply_hotpatch_json(std::string_view json_text);
    bool rollback_hotpatch(const std::string& patch_id);
    size_t rollback_all_hotpatches();

    // Deterministic ordered shutdown: rolls back hotpatches, resets VFS & coordinator, fires on_shutdown.
    bool shutdown();

    [[nodiscard]] HostAdapterSnapshot snapshot() const;
    [[nodiscard]] std::string export_diagnostics_json() const;

    // Direct subsystem accessors
    [[nodiscard]] VjLiveRuntimeCoordinator& coordinator() noexcept { return coordinator_; }
    [[nodiscard]] const VjLiveRuntimeCoordinator& coordinator() const noexcept { return coordinator_; }
    [[nodiscard]] VjHostLifecycleSupervisor& supervisor() noexcept { return supervisor_; }
    [[nodiscard]] const VjHostLifecycleSupervisor& supervisor() const noexcept { return supervisor_; }
    [[nodiscard]] VjIsoFstModVfs& mod_vfs() noexcept { return mod_vfs_; }
    [[nodiscard]] const VjIsoFstModVfs& mod_vfs() const noexcept { return mod_vfs_; }
    [[nodiscard]] VjModRelHotpatchEngine& hotpatch_engine() noexcept { return hotpatch_engine_; }
    [[nodiscard]] const VjModRelHotpatchEngine& hotpatch_engine() const noexcept { return hotpatch_engine_; }

private:
    void register_ordered_shutdown_stages();
    [[nodiscard]] ModPatchReadMemFn effective_read_mem() const;
    [[nodiscard]] ModPatchWriteMemFn effective_write_mem() const;

    HostCoordinatorAdapterConfig cfg_{};
    HostLifecycleCallbacks       callbacks_{};
    VjRuntimeHost*               host_ = nullptr;

    VjLiveRuntimeCoordinator     coordinator_{};
    VjHostLifecycleSupervisor    supervisor_;
    VjIsoFstModVfs               mod_vfs_;
    VjModRelHotpatchEngine       hotpatch_engine_{};

    bool                         shutdown_stages_registered_ = false;
    size_t                       rolled_back_on_close_       = 0u;
    uint64_t                     frames_completed_           = 0ull;
};

} // namespace vj::runtime

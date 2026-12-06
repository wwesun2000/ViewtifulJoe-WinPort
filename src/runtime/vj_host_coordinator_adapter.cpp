#include "vj_host_coordinator_adapter.hpp"
#include "vj_runtime_host.hpp"

#include <utility>

namespace vj::runtime {

VjHostCoordinatorAdapter::VjHostCoordinatorAdapter(const HostCoordinatorAdapterConfig& cfg)
    : cfg_(cfg),
      supervisor_(cfg.watchdog_timeout_ms),
      mod_vfs_(cfg.vfs_config) {
    hotpatch_engine_.set_active_game_id(cfg_.active_game_id);
    if (cfg_.enable_default_mem1_patch_region) {
        hotpatch_engine_.add_allowed_region(
            kDefaultPatchRegionBase,
            kDefaultPatchRegionSize,
            "gvfj08_mem1_data_rodata_bss"
        );
    }

    supervisor_.set_watchdog_callback([this](const HostLifeWatchdogEvent& ev) {
        if (callbacks_.on_watchdog_trip) {
            callbacks_.on_watchdog_trip(ev);
        }
    });

    register_ordered_shutdown_stages();
}

VjHostCoordinatorAdapter::~VjHostCoordinatorAdapter() {
    if (supervisor_.state() != HostLifeState::Unloaded &&
        supervisor_.state() != HostLifeState::Shutdown) {
        (void)shutdown();
    }
}

void VjHostCoordinatorAdapter::register_ordered_shutdown_stages() {
    if (shutdown_stages_registered_) {
        return;
    }
    shutdown_stages_registered_ = true;

    supervisor_.register_shutdown_stage(10u, "hotpatch_rollback", [this]() {
        rolled_back_on_close_ = rollback_all_hotpatches();
    });
    supervisor_.register_shutdown_stage(20u, "vfs_reset", [this]() {
        mod_vfs_.reset();
    });
    supervisor_.register_shutdown_stage(30u, "coordinator_reset", [this]() {
        coordinator_.reset();
    });
    supervisor_.register_shutdown_stage(40u, "host_teardown", [this]() {
        if (callbacks_.on_shutdown) {
            callbacks_.on_shutdown();
        }
    });
}

void VjHostCoordinatorAdapter::attach_host(VjRuntimeHost* host) {
    host_ = host;
    if (!host_) {
        return;
    }

    if (!callbacks_.on_boot) {
        callbacks_.on_boot = [this](const std::string& iso_path, std::string& out_msg) -> bool {
            return host_ ? host_->mcp_boot(iso_path, out_msg) : false;
        };
    }
    if (!callbacks_.on_reset) {
        callbacks_.on_reset = [this](std::string& out_msg) -> bool {
            return host_ ? host_->mcp_reset(out_msg) : false;
        };
    }
    if (!callbacks_.on_frame_step) {
        callbacks_.on_frame_step = [this](uint64_t /*frame_idx*/, uint32_t /*vfx_bitmask*/) -> bool {
            if (!host_) {
                return false;
            }
            std::string summary;
            const uint32_t stepped = host_->mcp_step_frames(1u, 100000u, summary);
            return stepped >= 1u;
        };
    }
    if (!callbacks_.read_mem) {
        callbacks_.read_mem = [this](uint32_t addr, uint8_t* dst, size_t len) -> bool {
            return host_ ? host_->memory().read_bytes(addr, dst, len) : false;
        };
    }
    if (!callbacks_.write_mem) {
        callbacks_.write_mem = [this](uint32_t addr, const uint8_t* src, size_t len) -> bool {
            return host_ ? host_->memory().write_bytes(addr, src, len) : false;
        };
    }
}

void VjHostCoordinatorAdapter::set_callbacks(HostLifecycleCallbacks callbacks) {
    callbacks_ = std::move(callbacks);
}

ModPatchReadMemFn VjHostCoordinatorAdapter::effective_read_mem() const {
    if (callbacks_.read_mem) {
        return callbacks_.read_mem;
    }
    if (host_) {
        return [this](uint32_t addr, uint8_t* dst, size_t len) -> bool {
            return host_->memory().read_bytes(addr, dst, len);
        };
    }
    return {};
}

ModPatchWriteMemFn VjHostCoordinatorAdapter::effective_write_mem() const {
    if (callbacks_.write_mem) {
        return callbacks_.write_mem;
    }
    if (host_) {
        return [this](uint32_t addr, const uint8_t* src, size_t len) -> bool {
            return host_->memory().write_bytes(addr, src, len);
        };
    }
    return {};
}

HostAdapterBootReport VjHostCoordinatorAdapter::boot(const std::string& iso_path) {
    HostAdapterBootReport report{};

    if (supervisor_.state() == HostLifeState::Unloaded) {
        if (!supervisor_.transition_to(HostLifeState::Probing)) {
            report.message = "failed to transition supervisor to Probing";
            return report;
        }
    }

    // 1. Boot underlying VjRuntimeHost or custom callback
    if (callbacks_.on_boot) {
        report.host_booted = callbacks_.on_boot(iso_path, report.message);
        if (!report.host_booted) {
            return report;
        }
    } else {
        report.host_booted = true;
    }

    // 2. Attach ISO reader to VjIsoFstModVfs when a VjRuntimeHost is attached
    if (host_) {
        std::string iso_err;
        report.iso_attached = mod_vfs_.attach_iso_reader(host_->iso(), iso_err);
    }

    // 3. Mount mod overlays if configured and mods_root exists
    if (cfg_.mount_mods_on_boot && !cfg_.mods_root.empty()) {
        report.vfs_mount = mod_vfs_.mount_mods(cfg_.mods_root, cfg_.active_game_id);
        report.mods_mounted = report.vfs_mount.ok;
    }

    // 4. Initialize VjLiveRuntimeCoordinator
    LiveCoordinatorConfig coord_cfg = cfg_.coordinator_config;
    coord_cfg.active_game_id = cfg_.active_game_id;
    if (coord_cfg.mods_root.empty()) {
        coord_cfg.mods_root = cfg_.mods_root;
    }
    report.coordinator_init = coordinator_.initialize(coord_cfg);

    // 5. Transition lifecycle Probing -> Booted -> Running
    if (supervisor_.state() == HostLifeState::Probing) {
        if (!supervisor_.transition_to(HostLifeState::Booted)) {
            report.message = "failed to transition supervisor to Booted";
            return report;
        }
    }
    if (supervisor_.state() == HostLifeState::Booted) {
        if (!supervisor_.transition_to(HostLifeState::Running)) {
            report.message = "failed to transition supervisor to Running";
            return report;
        }
    }

    report.ok = report.host_booted && report.coordinator_init.ok && supervisor_.is_running();
    if (report.ok && report.message.empty()) {
        report.message = "booted_and_running";
    }
    return report;
}

bool VjHostCoordinatorAdapter::pause() {
    return supervisor_.pause();
}

bool VjHostCoordinatorAdapter::resume() {
    return supervisor_.resume();
}

bool VjHostCoordinatorAdapter::reset(std::string& out_msg) {
    if (!supervisor_.begin_reset()) {
        out_msg = "supervisor rejected begin_reset";
        return false;
    }

    (void)rollback_all_hotpatches();
    coordinator_.reset();

    bool reset_ok = true;
    if (callbacks_.on_reset) {
        reset_ok = callbacks_.on_reset(out_msg);
    }
    if (!reset_ok) {
        return false;
    }

    if (!supervisor_.complete_reset_to_booted()) {
        out_msg = "supervisor rejected complete_reset_to_booted";
        return false;
    }
    if (!supervisor_.transition_to(HostLifeState::Running)) {
        out_msg = "supervisor rejected transition to Running after reset";
        return false;
    }
    if (out_msg.empty()) {
        out_msg = "reset_complete";
    }
    return true;
}

HostAdapterFrameReport VjHostCoordinatorAdapter::step_frame(
    uint64_t frame_index,
    uint32_t vfx_bitmask,
    double frame_duration_ms
) {
    HostAdapterFrameReport report{};
    report.frame_index = frame_index;

    if (!supervisor_.is_running()) {
        return report;
    }

    report.begin_report = coordinator_.on_frame_begin(frame_index, vfx_bitmask);

    bool step_ok = true;
    if (callbacks_.on_frame_step) {
        step_ok = callbacks_.on_frame_step(frame_index, vfx_bitmask);
    }
    if (!step_ok) {
        return report;
    }

    LiveFrameMetrics metrics{};
    metrics.frame_index       = frame_index;
    metrics.frame_duration_ms = frame_duration_ms;
    report.end_report         = coordinator_.on_frame_end(metrics);

    report.heartbeat_recorded = supervisor_.record_frame_heartbeat(frame_index);
    if (report.heartbeat_recorded) {
        ++frames_completed_;
    }
    report.ok = report.heartbeat_recorded;
    return report;
}

bool VjHostCoordinatorAdapter::step_watchdog_ms(uint64_t dt_ms) {
    return supervisor_.step_watchdog_ms(dt_ms);
}

namespace {

std::string_view normalize_dvd_leading_slash(std::string_view p) noexcept {
    if (p.size() >= 2u && p[0] == '/' && p[1] != '/' && p[1] != '.') {
        p.remove_prefix(1u);
    }
    return p;
}

} // namespace

bool VjHostCoordinatorAdapter::add_memory_fst_override(
    std::string_view virtual_path,
    std::vector<uint8_t> payload,
    int32_t priority
) {
    return mod_vfs_.add_safe_memory_override(
        normalize_dvd_leading_slash(virtual_path), std::move(payload), priority);
}

IsoFstModLookupResult VjHostCoordinatorAdapter::resolve_fst_path(std::string_view virtual_path) {
    return mod_vfs_.resolve(normalize_dvd_leading_slash(virtual_path));
}

void VjHostCoordinatorAdapter::allow_hotpatch_region(
    uint32_t base_addr,
    uint32_t byte_size,
    std::string label
) {
    hotpatch_engine_.add_allowed_region(base_addr, byte_size, std::move(label));
}

ModPatchApplyResult VjHostCoordinatorAdapter::apply_hotpatch_bundle(const ModPatchBundle& bundle) {
    const auto reader = effective_read_mem();
    const auto writer = effective_write_mem();
    if (!reader || !writer) {
        ModPatchApplyResult fail{};
        fail.status = ModPatchStatus::MemoryIoFailed;
        return fail;
    }
    return hotpatch_engine_.apply_patch(bundle, reader, writer);
}

ModPatchApplyResult VjHostCoordinatorAdapter::apply_hotpatch_json(std::string_view json_text) {
    ModPatchBundle bundle{};
    if (!VjModRelHotpatchEngine::parse_patch_json(json_text, bundle)) {
        ModPatchApplyResult fail{};
        fail.status = ModPatchStatus::ParseError;
        return fail;
    }
    return apply_hotpatch_bundle(bundle);
}

bool VjHostCoordinatorAdapter::rollback_hotpatch(const std::string& patch_id) {
    const auto writer = effective_write_mem();
    if (!writer) {
        return false;
    }
    return hotpatch_engine_.rollback_patch(patch_id, writer);
}

size_t VjHostCoordinatorAdapter::rollback_all_hotpatches() {
    const auto writer = effective_write_mem();
    if (!writer) {
        return 0u;
    }
    return hotpatch_engine_.rollback_all(writer);
}

bool VjHostCoordinatorAdapter::shutdown() {
    return supervisor_.shutdown();
}

HostAdapterSnapshot VjHostCoordinatorAdapter::snapshot() const {
    HostAdapterSnapshot snap{};
    snap.lifecycle_state      = supervisor_.state();
    snap.coordinator_ready    = coordinator_.is_initialized();
    snap.frames_completed     = frames_completed_;
    snap.lifecycle_stats      = supervisor_.stats();
    snap.watchdog_trips       = snap.lifecycle_stats.watchdog_trips;
    snap.applied_hotpatches   = hotpatch_engine_.applied_patch_count();
    snap.rolled_back_on_close = rolled_back_on_close_;
    snap.vfs_stats            = mod_vfs_.stats();
    return snap;
}

std::string VjHostCoordinatorAdapter::export_diagnostics_json() const {
    return coordinator_.export_diagnostics_json();
}

} // namespace vj::runtime

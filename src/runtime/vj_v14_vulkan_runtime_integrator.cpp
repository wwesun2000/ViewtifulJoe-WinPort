#include "runtime/vj_v14_vulkan_runtime_integrator.hpp"

#include <filesystem>
#include <utility>

namespace vj {

VjV14VulkanRuntimeIntegrator::VjV14VulkanRuntimeIntegrator(VjV14SessionConfig config)
    : config_(std::move(config)),
      savestate_base_(
          config_.game_profile,
          config_.savestate_directory,
          config_.ring_slot_count),
      host_wiring_(config_.quick_save_cooldown_frames,
                   static_cast<uint8_t>(savestate_base_.ring_slot_count())),
      settings_validator_(config_.supported_game_ids) {}

ngc::NgcAspectMode VjV14VulkanRuntimeIntegrator::to_launcher_aspect(
    VjV13AspectPreset preset) noexcept {
    switch (preset) {
        case VjV13AspectPreset::Widescreen16x9:
            return ngc::NgcAspectMode::Aspect16x9;
        case VjV13AspectPreset::Ultrawide21x9:
            return ngc::NgcAspectMode::Aspect21x9;
        case VjV13AspectPreset::Standard4x3:
            return ngc::NgcAspectMode::Aspect4x3;
        default:
            return ngc::NgcAspectMode::Aspect16x9;
    }
}

VjV13AspectPreset VjV14VulkanRuntimeIntegrator::to_host_aspect(
    ngc::NgcAspectMode mode) noexcept {
    switch (mode) {
        case ngc::NgcAspectMode::Aspect16x9:
            return VjV13AspectPreset::Widescreen16x9;
        case ngc::NgcAspectMode::Aspect21x9:
            return VjV13AspectPreset::Ultrawide21x9;
        case ngc::NgcAspectMode::Aspect4x3:
            return VjV13AspectPreset::Standard4x3;
        default:
            return VjV13AspectPreset::Widescreen16x9;
    }
}

bool VjV14VulkanRuntimeIntegrator::initialize_session() {
    reset_session();

    if (!config_.settings_file_path.empty()) {
        ngc::NgcLauncherSettingsData loaded{};
        if (ngc::NgcCleanroomLauncherSettings::load_from_file(config_.settings_file_path, loaded)) {
            settings_valid_ = settings_validator_.validate(loaded).valid;
            if (settings_valid_) {
                active_settings_ = std::move(loaded);
                settings_loaded_from_disk_ = true;
            }
        } else {
            std::error_code ec;
            const bool exists = std::filesystem::exists(config_.settings_file_path, ec);
            settings_valid_ = !ec && !exists;
        }
    }

    // DEC-051: Vulkan 1.3 is the primary release backend (D3D11 frozen).
    if (config_.enforce_vulkan_primary) {
        active_settings_.backend = ngc::NgcRenderBackend::Vulkan13;
    }

    if (active_settings_.selected_game_id.empty() &&
        !config_.game_profile.game_id.empty() &&
        settings_validator_.is_supported_game_id(config_.game_profile.game_id)) {
        active_settings_.selected_game_id = config_.game_profile.game_id;
    }

    const VjV13AspectPreset aspect = to_host_aspect(active_settings_.aspect);
    host_wiring_.set_aspect_preset(aspect);
    last_snapshot_.active_aspect = aspect;
    last_snapshot_.hotkey_events.active_aspect = aspect;
    last_snapshot_.vfx_expansion = VjV13VulkanHostWiring::compute_vfx_expansion({}, aspect);
    last_snapshot_.settings_loaded_from_disk = settings_loaded_from_disk_;
    last_snapshot_.settings_valid = settings_valid_;
    last_snapshot_.launcher_settings = active_settings_;
    last_snapshot_.pacer_diag = host_wiring_.pacer_diag();
    last_snapshot_.audio_diag = host_wiring_.audio_diag();

    initialized_ = true;
    return settings_valid_;
}

bool VjV14VulkanRuntimeIntegrator::persist_settings() const {
    if (!initialized_ || config_.settings_file_path.empty()) {
        return false;
    }
    return ngc::NgcCleanroomLauncherSettings::save_to_file(
        config_.settings_file_path, active_settings_);
}

VjV14RuntimeSessionSnapshot VjV14VulkanRuntimeIntegrator::step_session_frame(
    const VjV14SessionFrameInput& input) {
    if (!initialized_) {
        (void)initialize_session();
    }

    if (input.audio_samples != nullptr && input.audio_sample_count > 0u) {
        (void)host_wiring_.record_audio_block(
            input.audio_samples, input.audio_sample_count, input.soft_limiter_engaged);
    }

    const VjV13HostFrameOutput host_out = host_wiring_.step_frame(input.host_input);

    // Synchronize F10 aspect cycling back into static launcher settings.
    if (host_out.hotkey_events.aspect_cycled) {
        active_settings_.aspect = to_launcher_aspect(host_out.hotkey_events.active_aspect);
    }

    VjV14SavestateOpSummary ss_op{};
    ss_op.quick_save_cooldown_blocked = host_out.hotkey_events.quick_save_cooldown_blocked;

    // Route F5 quick-save into NgcCleanroomSavestateBase with checksum computation.
    if (host_out.hotkey_events.quick_save_requested) {
        ss_op.quick_save_attempted = true;
        ss_op.saved_slot = static_cast<uint32_t>(host_out.hotkey_events.active_slot);
        if (input.live_snapshot == nullptr) {
            ss_op.save_error = ngc::NgcSavestateError::InvalidProfile;
            ss_op.quick_save_succeeded = false;
        } else {
            const ngc::NgcSavestateError err =
                savestate_base_.save_slot(ss_op.saved_slot, *input.live_snapshot);
            ss_op.save_error = err;
            ss_op.quick_save_succeeded = (err == ngc::NgcSavestateError::Ok);
            if (ss_op.quick_save_succeeded) {
                const ngc::NgcSavestateLoadResult verify_res =
                    savestate_base_.load_slot(ss_op.saved_slot, nullptr, false);
                ss_op.save_error = verify_res.error;
                ss_op.quick_save_succeeded = (verify_res.error == ngc::NgcSavestateError::Ok);
                ss_op.saved_fnv1a64 = verify_res.verified_fnv1a64;
            }
        }
    }

    // Route F9 quick-load into NgcCleanroomSavestateBase with checksum verification.
    if (host_out.hotkey_events.quick_load_requested) {
        ss_op.quick_load_attempted = true;
        ss_op.loaded_slot = static_cast<uint32_t>(host_out.hotkey_events.active_slot);
        const ngc::NgcSavestateLoadResult load_res = savestate_base_.load_slot(
            ss_op.loaded_slot,
            input.target_live_mem1,
            input.apply_live_restore);
        ss_op.load_error = load_res.error;
        ss_op.quick_load_succeeded = (load_res.error == ngc::NgcSavestateError::Ok);
        ss_op.loaded_fnv1a64 = load_res.verified_fnv1a64;
        ss_op.live_mem1_mutated = load_res.live_mem1_mutated;
    }

    VjV14RuntimeSessionSnapshot snap{};
    snap.frame_index = input.host_input.hotkeys.frame_index;
    snap.active_backend = host_out.backend;
    snap.active_aspect = host_out.hotkey_events.active_aspect;
    snap.borderless_fullscreen = host_out.hotkey_events.borderless_fullscreen;
    snap.diag_strip_visible = host_out.hotkey_events.diag_strip_visible;
    snap.settings_loaded_from_disk = settings_loaded_from_disk_;
    snap.settings_valid = settings_valid_;
    snap.launcher_settings = active_settings_;
    snap.hotkey_events = host_out.hotkey_events;
    snap.vfx_expansion = host_out.vfx_expansion;
    snap.pacer_diag = host_wiring_.pacer_diag();
    snap.next_wait_us = host_out.next_wait_us;
    snap.audio_diag = host_wiring_.audio_diag();
    snap.savestate_op = ss_op;
    snap.static_diag_strip = host_out.static_diag_strip;

    last_snapshot_ = snap;
    return snap;
}

void VjV14VulkanRuntimeIntegrator::reset_session() noexcept {
    host_wiring_.reset_all();
    active_settings_ = ngc::NgcLauncherSettingsData{};
    last_snapshot_ = VjV14RuntimeSessionSnapshot{};
    initialized_ = false;
    settings_loaded_from_disk_ = false;
    settings_valid_ = true;
}

}  // namespace vj

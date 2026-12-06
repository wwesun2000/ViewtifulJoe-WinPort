#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Live Runtime Coordinator
// Owns and coordinates VjPpcExecBridge, VjSaveAndCardBridge,
// VjTasAndCaptureBridge, VjModLoader, VjAudioPipeline, and
// VjHleSubsystemBridge under a unified per-frame lifecycle.
// Standalone C++20, zero Win32 header dependency in header.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "vj_audio_pipeline.hpp"
#include "vj_hle_subsystem_bridge.hpp"
#include "vj_mod_loader.hpp"
#include "vj_ppc_exec_bridge.hpp"
#include "vj_save_and_card_bridge.hpp"
#include "vj_tas_and_capture_bridge.hpp"

namespace vj::runtime {

struct LiveCoordinatorConfig {
    PpcExecBridgeConfig  ppc_config{};
    SaveCardBridgeConfig save_config{};
    AudioPipelineConfig  audio_config{};
    HleBridgeConfig      hle_config{};

    uint32_t              tas_auto_lap_interval_frames = 0u;
    std::filesystem::path mods_root{};
    std::string           active_game_id               = "GVFJ08";

    bool mount_save_card_on_init    = false;
    bool scan_and_apply_mods_on_init = true;
    bool start_audio_on_init        = false;
    bool apply_rel_patches_on_init  = false;

    // VFX bitmask definitions used by on_frame_begin() to modulate audio pitch scale.
    uint32_t vfx_slow_mask       = 0x01u;
    uint32_t vfx_mach_speed_mask = 0x02u;
    uint32_t vfx_zoom_mask       = 0x04u;
};

struct LiveCoordinatorInitReport {
    bool                     ok                = false;
    bool                     save_card_mounted = false;
    bool                     audio_started     = false;
    SaveCardSyncReport       save_report{};
    ModScanReport            mod_scan_report{};
    ModApplyReport           mod_apply_report{};
    std::string              audio_error{};
    std::vector<std::string> warnings{};
};

struct LiveFrameBeginReport {
    uint64_t         frame_index       = 0ull;
    uint32_t         vfx_bitmask       = 0u;
    VfxTimeScaleMode applied_vfx_mode  = VfxTimeScaleMode::Normal;
    float            audio_pitch_scale = 1.0f;
};

struct LiveFrameMetrics {
    uint64_t frame_index         = 0ull;
    double   frame_duration_ms   = 16.6667;
    uint64_t ppc_insns           = 0ull;
    uint32_t gx_draw_calls       = 0u;
    uint32_t gx_triangles        = 0u;
    uint32_t dvd_reads           = 0u;
    uint64_t dvd_bytes_read      = 0ull;
    uint32_t active_ax_voices    = 0u;
    bool     pump_audio_subframe = true;
    bool     step_hle_frame      = true;
};

struct LiveFrameEndReport {
    uint64_t           frame_index            = 0ull;
    bool               hle_stepped            = false;
    HleFrameStepResult hle_step{};
    bool               audio_pumped           = false;
    AudioPumpResult    audio_pump{};
    uint64_t           total_frames_completed = 0ull;
};

struct FstOverrideResolution {
    bool                  overridden             = false;
    std::string           normalized_vpath{};
    std::string           mod_id{};
    int32_t               mod_priority           = 0;
    std::filesystem::path resolved_host_path{};
    bool                  decompress_lzs         = false;
    bool                  from_explicit_override = false;
};

class VjLiveRuntimeCoordinator {
public:
    VjLiveRuntimeCoordinator();
    ~VjLiveRuntimeCoordinator();

    VjLiveRuntimeCoordinator(const VjLiveRuntimeCoordinator&) = delete;
    VjLiveRuntimeCoordinator& operator=(const VjLiveRuntimeCoordinator&) = delete;

    // Initializes (or re-initializes) all six owned runtime subsystems cleanly.
    LiveCoordinatorInitReport initialize(const LiveCoordinatorConfig& config);

    // Resets runtime frame counters, halt state, and underlying subsystem states.
    void reset();

    // Frame lifecycle hooks.
    LiveFrameBeginReport on_frame_begin(uint64_t frame_idx, uint32_t vfx_bitmask);
    LiveFrameEndReport on_frame_end(const LiveFrameMetrics& metrics);

    // Resolves a virtual FST path against priority-ordered loaded mod manifests.
    [[nodiscard]] FstOverrideResolution resolve_fst_override(std::string_view vpath) const;

    // Synthesizes a sanitized crash/halt diagnostic report via VjPpcExecBridge.
    [[nodiscard]] PpcHaltSynthesisResult handle_guest_halt(
        const GuestPpcCrashState& guest_state,
        const ReadBe32Fn& read_be32,
        std::string_view note = {},
        const std::vector<uint32_t>& callstack_lrs = {},
        std::string_view explicit_output_path = {},
        bool halted_to_zero = true,
        uint32_t fault_code = VjPpcExecBridge::kGuestRuntimeHaltFaultCode
    );

    // Multiplexes live input or active TAS replay override for the current frame.
    TasStepOutput step_tas_or_live_pad(
        const XInputSample& xinput,
        const KeyboardSample& keyboard,
        double frame_duration_ms,
        uint64_t ppc_insns = 0ull,
        const VirtualPadOverride* virtual_override = nullptr
    );

    // Exports a deterministic JSON diagnostics snapshot covering all six subsystems.
    [[nodiscard]] std::string export_diagnostics_json() const;

    // Coordinator status accessors.
    [[nodiscard]] bool is_initialized() const noexcept { return initialized_; }
    [[nodiscard]] bool is_halted() const noexcept { return halted_; }
    [[nodiscard]] uint64_t current_frame_index() const noexcept { return current_frame_index_; }
    [[nodiscard]] uint64_t frames_completed() const noexcept { return frames_completed_; }
    [[nodiscard]] uint32_t current_vfx_bitmask() const noexcept { return current_vfx_bitmask_; }
    [[nodiscard]] uint64_t guest_halt_count() const noexcept { return guest_halt_count_; }
    [[nodiscard]] uint64_t pad_steps_executed() const noexcept { return pad_steps_executed_; }
    [[nodiscard]] uint64_t tas_override_steps() const noexcept { return tas_override_steps_; }
    [[nodiscard]] const LiveCoordinatorConfig& config() const noexcept { return config_; }
    [[nodiscard]] const LiveCoordinatorInitReport& last_init_report() const noexcept {
        return last_init_report_;
    }

    // Owned subsystem accessors.
    [[nodiscard]] VjPpcExecBridge& ppc_exec() noexcept { return *ppc_exec_; }
    [[nodiscard]] const VjPpcExecBridge& ppc_exec() const noexcept { return *ppc_exec_; }

    [[nodiscard]] VjSaveAndCardBridge& save_card() noexcept { return *save_card_; }
    [[nodiscard]] const VjSaveAndCardBridge& save_card() const noexcept { return *save_card_; }

    [[nodiscard]] VjTasAndCaptureBridge& tas_capture() noexcept { return *tas_capture_; }
    [[nodiscard]] const VjTasAndCaptureBridge& tas_capture() const noexcept { return *tas_capture_; }

    [[nodiscard]] VjModLoader& mod_loader() noexcept { return *mod_loader_; }
    [[nodiscard]] const VjModLoader& mod_loader() const noexcept { return *mod_loader_; }

    [[nodiscard]] VjAudioPipeline& audio_pipeline() noexcept { return *audio_pipeline_; }
    [[nodiscard]] const VjAudioPipeline& audio_pipeline() const noexcept { return *audio_pipeline_; }

    [[nodiscard]] VjHleSubsystemBridge& hle_bridge() noexcept { return *hle_bridge_; }
    [[nodiscard]] const VjHleSubsystemBridge& hle_bridge() const noexcept { return *hle_bridge_; }

private:
    [[nodiscard]] static std::string normalize_vpath(std::string_view raw_vpath);
    [[nodiscard]] static bool equals_ascii_icase(std::string_view a, std::string_view b) noexcept;
    [[nodiscard]] static std::string json_escape(std::string_view raw);
    [[nodiscard]] static const char* vfx_mode_to_string(VfxTimeScaleMode mode) noexcept;
    [[nodiscard]] static const char* tas_mode_to_string(TasMuxMode mode) noexcept;
    [[nodiscard]] static std::string format_double(double value);

    LiveCoordinatorConfig     config_{};
    LiveCoordinatorInitReport last_init_report_{};

    std::unique_ptr<VjPpcExecBridge>       ppc_exec_;
    std::unique_ptr<VjSaveAndCardBridge>   save_card_;
    std::unique_ptr<VjTasAndCaptureBridge> tas_capture_;
    std::unique_ptr<VjModLoader>           mod_loader_;
    std::unique_ptr<VjAudioPipeline>       audio_pipeline_;
    std::unique_ptr<VjHleSubsystemBridge>  hle_bridge_;

    bool             initialized_         = false;
    bool             halted_              = false;
    uint64_t         current_frame_index_ = 0ull;
    uint64_t         frames_completed_    = 0ull;
    uint32_t         current_vfx_bitmask_ = 0u;
    VfxTimeScaleMode current_vfx_mode_    = VfxTimeScaleMode::Normal;
    uint64_t         guest_halt_count_    = 0ull;
    uint64_t         pad_steps_executed_  = 0ull;
    uint64_t         tas_override_steps_  = 0ull;
    std::string      last_halt_note_{};
};

} // namespace vj::runtime

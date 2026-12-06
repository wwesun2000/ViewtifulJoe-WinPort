#pragma once

#include "../gfx/vj_v3_film_grain_widescreen.hpp"
#include "../l10n/vj_v3_live_combat_l10n_bridge.hpp"
#include "vj_v3_playability_input_audio_guard.hpp"

#include <cstddef>
#include <cstdint>
#include <string>

namespace vj {

struct VjV6HostBridgeConfig {
    // Default Read-Only Shadow Mode per HOST_RUNTIME_SAFETY:
    // never mutates Guest MEM1 RAM or caller PCM buffers unless shadow_mode == false
    // and the corresponding opt-in flag is explicitly enabled.
    bool shadow_mode = true;
    bool enable_dodge_axis_filter = false;
    bool enable_vfx_trigger_curve = false;
    bool enable_audio_soft_limiter = false;
    bool enable_live_combat_l10n = false;
    bool enable_film_grain_audit = false;

    VjV3ClassifierConfig classifier_cfg{};
    vj::runtime::VjV3GuardConfig guard_cfg{};
    vj::l10n::VjV3BridgeConfig l10n_cfg{};
};

struct VjV6InputFrameRequest {
    int16_t raw_stick_x = 0;
    int16_t raw_stick_y = 0;
    uint8_t raw_trigger_l = 0u;
    uint8_t raw_trigger_r = 0u;
    bool key_slow_l = false;
    bool key_mach_r = false;
};

struct VjV6InputFrameResult {
    bool shadow_mode_active = true;
    bool applied_dodge_filter = false;
    bool applied_trigger_curve = false;
    int8_t effective_stick_x = 0;
    int8_t effective_stick_y = 0;
    uint8_t effective_trigger_l = 0u;
    uint8_t effective_trigger_r = 0u;
    bool slow_l_digital = false;
    bool mach_r_digital = false;
    vj::runtime::VjV3DodgeFilterOutput dodge_output{};
    vj::runtime::VjV3VfxTriggerOutput trigger_output{};
};

struct VjV6AudioBlockResult {
    bool shadow_mode_active = true;
    bool buffer_mutated = false;
    bool underrun_detected = false;
    size_t stereo_frames_observed = 0u;
    float observed_peak_abs = 0.0f;
    vj::runtime::VjV3AudioLimiterStats limiter_stats{};
};

struct VjV6FrameDiagSummary {
    uint64_t frame_index = 0ull;
    bool shadow_mode = true;
    VjV3RenderBackend last_backend = VjV3RenderBackend::Vulkan13;
    uint64_t frames_begun = 0ull;
    uint64_t input_frames_processed = 0ull;
    uint64_t audio_blocks_processed = 0ull;
    uint64_t ortho_frames_audited = 0ull;
    uint64_t l10n_frames_resolved = 0ull;
    uint32_t last_ortho_batches = 0u;
    uint32_t last_film_grain_count = 0u;
    uint32_t last_zoom_spotlight_count = 0u;
    uint32_t last_pillar_seam_mitigated = 0u;
    bool dual_backend_parity_checked = false;
    bool dual_backend_parity_passed = true;
    vj::l10n::VjV3CombatL10nPhase last_l10n_phase = vj::l10n::VjV3CombatL10nPhase::Inactive;
    uint32_t last_l10n_cue_count = 0u;
    bool last_l10n_zero_overlap = true;
};

class VjV6LiveHostBridge {
public:
    explicit VjV6LiveHostBridge(const VjV6HostBridgeConfig& config = VjV6HostBridgeConfig{});

    [[nodiscard]] const VjV6HostBridgeConfig& config() const noexcept { return config_; }
    [[nodiscard]] bool is_shadow_mode() const noexcept { return config_.shadow_mode; }
    [[nodiscard]] const VjV6FrameDiagSummary& diag_summary() const noexcept { return diag_; }

    void configure(const VjV6HostBridgeConfig& config);
    void reset() noexcept;

    void begin_frame(uint64_t frame_index, VjV3RenderBackend backend = VjV3RenderBackend::Vulkan13) noexcept;

    [[nodiscard]] VjV6InputFrameResult process_input(const VjV6InputFrameRequest& request) noexcept;

    [[nodiscard]] VjV6AudioBlockResult process_audio_block(
        int16_t* stereo_pcm,
        size_t stereo_frame_count,
        bool underrun_detected = false
    ) noexcept;

    [[nodiscard]] VjV3FrameAuditSnapshot observe_ortho_batch(
        const GXFrameData& frame,
        VjV3RenderBackend backend
    );

    [[nodiscard]] vj::l10n::VjV3PlaqueEmission resolve_combat_l10n(
        const vj::l10n::VjV3LiveTelemetrySample& sample
    );

    [[nodiscard]] VjV3VfxParityReport last_parity_report() const;

    // Returns a deterministic JSON object string suitable for --mcp-stdio runtime_diag.
    [[nodiscard]] std::string export_mcp_diag_json() const;

private:
    static int8_t clamp_raw_i16_to_i8(int16_t raw) noexcept;
    void rebuild_subsystems();

    VjV6HostBridgeConfig config_{};
    VjV3FilmGrainClassifier classifier_{};
    vj::runtime::VjV3PlayabilityInputAudioGuard input_audio_guard_{};
    vj::l10n::VjV3LiveCombatL10nBridge l10n_bridge_{};

    VjV6FrameDiagSummary diag_{};
    VjV6InputFrameResult last_input_{};
    VjV6AudioBlockResult last_audio_{};

    bool has_vk_snapshot_ = false;
    bool has_d3d_snapshot_ = false;
    VjV3FrameAuditSnapshot last_vk_snapshot_{};
    VjV3FrameAuditSnapshot last_d3d_snapshot_{};
    VjV3VfxParityReport last_parity_{};
};

} // namespace vj

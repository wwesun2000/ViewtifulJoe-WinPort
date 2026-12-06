#include "vj_v6_live_host_bridge.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace vj {

namespace {

const char* backend_to_str(VjV3RenderBackend backend) noexcept {
    return (backend == VjV3RenderBackend::Vulkan13) ? "vulkan_1_3" : "d3d11";
}

const char* l10n_phase_to_str(vj::l10n::VjV3CombatL10nPhase phase) noexcept {
    switch (phase) {
        case vj::l10n::VjV3CombatL10nPhase::Inactive:         return "Inactive";
        case vj::l10n::VjV3CombatL10nPhase::TutorialCard:     return "TutorialCard";
        case vj::l10n::VjV3CombatL10nPhase::FreePracticeRoom: return "FreePracticeRoom";
        case vj::l10n::VjV3CombatL10nPhase::ForestLiveCombat: return "ForestLiveCombat";
        case vj::l10n::VjV3CombatL10nPhase::VWatchUnlocked:   return "VWatchUnlocked";
    }
    return "Unknown";
}

const char* dodge_intent_to_str(vj::runtime::VjV3DodgeIntent intent) noexcept {
    switch (intent) {
        case vj::runtime::VjV3DodgeIntent::None:          return "None";
        case vj::runtime::VjV3DodgeIntent::DodgeHighDown: return "DodgeHighDown";
        case vj::runtime::VjV3DodgeIntent::DodgeLowUp:    return "DodgeLowUp";
    }
    return "Unknown";
}

} // namespace

VjV6LiveHostBridge::VjV6LiveHostBridge(const VjV6HostBridgeConfig& config)
    : config_(config) {
    rebuild_subsystems();
}

void VjV6LiveHostBridge::configure(const VjV6HostBridgeConfig& config) {
    config_ = config;
    rebuild_subsystems();
    diag_.shadow_mode = config_.shadow_mode;
}

void VjV6LiveHostBridge::rebuild_subsystems() {
    VjV3ClassifierConfig cls_cfg = config_.classifier_cfg;
    cls_cfg.shadow_observation_only = true;
    classifier_ = VjV3FilmGrainClassifier(cls_cfg);

    vj::runtime::VjV3GuardConfig grd_cfg = config_.guard_cfg;
    grd_cfg.shadow_observation_only = config_.shadow_mode || !config_.enable_audio_soft_limiter;
    input_audio_guard_ = vj::runtime::VjV3PlayabilityInputAudioGuard(grd_cfg);

    vj::l10n::VjV3BridgeConfig l10n_cfg = config_.l10n_cfg;
    l10n_cfg.shadow_observation_only = config_.shadow_mode || !config_.enable_live_combat_l10n;
    l10n_bridge_ = vj::l10n::VjV3LiveCombatL10nBridge(l10n_cfg);

    diag_.shadow_mode = config_.shadow_mode;
}

void VjV6LiveHostBridge::reset() noexcept {
    input_audio_guard_.reset();
    diag_ = VjV6FrameDiagSummary{};
    diag_.shadow_mode = config_.shadow_mode;
    last_input_ = VjV6InputFrameResult{};
    last_audio_ = VjV6AudioBlockResult{};
    has_vk_snapshot_ = false;
    has_d3d_snapshot_ = false;
    last_vk_snapshot_ = VjV3FrameAuditSnapshot{};
    last_d3d_snapshot_ = VjV3FrameAuditSnapshot{};
    last_parity_ = VjV3VfxParityReport{};
}

int8_t VjV6LiveHostBridge::clamp_raw_i16_to_i8(int16_t raw) noexcept {
    const int32_t scaled = static_cast<int32_t>(raw) / 256;
    return static_cast<int8_t>(std::clamp<int32_t>(scaled, -128, 127));
}

void VjV6LiveHostBridge::begin_frame(uint64_t frame_index, VjV3RenderBackend backend) noexcept {
    diag_.frame_index = frame_index;
    diag_.last_backend = backend;
    diag_.shadow_mode = config_.shadow_mode;
    ++diag_.frames_begun;
}

VjV6InputFrameResult VjV6LiveHostBridge::process_input(const VjV6InputFrameRequest& request) noexcept {
    const auto snap = input_audio_guard_.process_frame(
        request.raw_stick_x,
        request.raw_stick_y,
        request.raw_trigger_l,
        request.raw_trigger_r,
        request.key_slow_l,
        request.key_mach_r,
        nullptr,
        0u,
        false
    );

    VjV6InputFrameResult res{};
    res.shadow_mode_active = config_.shadow_mode;
    res.dodge_output = snap.dodge_output;
    res.trigger_output = snap.trigger_output;

    const bool apply_dodge = (!config_.shadow_mode) && config_.enable_dodge_axis_filter;
    const bool apply_trig = (!config_.shadow_mode) && config_.enable_vfx_trigger_curve;
    res.applied_dodge_filter = apply_dodge;
    res.applied_trigger_curve = apply_trig;

    if (apply_dodge) {
        res.effective_stick_x = snap.dodge_output.stick_x;
        res.effective_stick_y = snap.dodge_output.stick_y;
    } else {
        res.effective_stick_x = clamp_raw_i16_to_i8(request.raw_stick_x);
        res.effective_stick_y = clamp_raw_i16_to_i8(request.raw_stick_y);
    }

    if (apply_trig) {
        res.effective_trigger_l = snap.trigger_output.shaped_left_l;
        res.effective_trigger_r = snap.trigger_output.shaped_right_r;
        res.slow_l_digital = snap.trigger_output.slow_l_digital;
        res.mach_r_digital = snap.trigger_output.mach_r_digital;
    } else {
        res.effective_trigger_l = request.raw_trigger_l;
        res.effective_trigger_r = request.raw_trigger_r;
        res.slow_l_digital = request.key_slow_l || (request.raw_trigger_l >= config_.guard_cfg.trigger_cfg.engage_threshold);
        res.mach_r_digital = request.key_mach_r || (request.raw_trigger_r >= config_.guard_cfg.trigger_cfg.engage_threshold);
    }

    last_input_ = res;
    ++diag_.input_frames_processed;
    return res;
}

VjV6AudioBlockResult VjV6LiveHostBridge::process_audio_block(
    int16_t* stereo_pcm,
    size_t stereo_frame_count,
    bool underrun_detected
) noexcept {
    VjV6AudioBlockResult res{};
    res.shadow_mode_active = config_.shadow_mode;
    res.underrun_detected = underrun_detected;
    res.stereo_frames_observed = stereo_frame_count;

    float peak_abs = 0.0f;
    if (stereo_pcm != nullptr && stereo_frame_count > 0u) {
        const size_t total_samples = stereo_frame_count * 2u;
        for (size_t i = 0u; i < total_samples; ++i) {
            const float norm = std::fabs(static_cast<float>(stereo_pcm[i]) / 32768.0f);
            if (norm > peak_abs) {
                peak_abs = norm;
            }
        }
    }
    res.observed_peak_abs = peak_abs;

    const bool mutate_pcm = (!config_.shadow_mode) && config_.enable_audio_soft_limiter && (stereo_pcm != nullptr) && (stereo_frame_count > 0u);
    if (mutate_pcm) {
        const auto snap = input_audio_guard_.process_frame(
            0, 0, 0u, 0u, false, false,
            stereo_pcm,
            stereo_frame_count,
            underrun_detected
        );
        res.buffer_mutated = true;
        res.limiter_stats = snap.audio_stats;
    } else {
        res.buffer_mutated = false;
        res.limiter_stats.stereo_frames_processed = stereo_frame_count;
        res.limiter_stats.peak_input_abs = peak_abs;
        res.limiter_stats.peak_output_abs = peak_abs;
    }

    last_audio_ = res;
    ++diag_.audio_blocks_processed;
    return res;
}

VjV3FrameAuditSnapshot VjV6LiveHostBridge::observe_ortho_batch(
    const GXFrameData& frame,
    VjV3RenderBackend backend
) {
    VjV3FrameAuditSnapshot snap{};
    if (config_.enable_film_grain_audit || config_.shadow_mode) {
        snap = classifier_.observe_frame(frame, backend, diag_.frame_index);
    } else {
        snap.backend = backend;
        snap.frame_index = diag_.frame_index;
        snap.total_batches = static_cast<uint32_t>(frame.draw_batches.size());
    }

    diag_.last_backend = backend;
    diag_.last_ortho_batches = snap.ortho_batches;
    diag_.last_film_grain_count = snap.film_grain_vignette_count;
    diag_.last_zoom_spotlight_count = snap.zoom_spotlight_count;
    diag_.last_pillar_seam_mitigated = snap.pillar_seam_mitigated_count;
    ++diag_.ortho_frames_audited;

    if (backend == VjV3RenderBackend::Vulkan13) {
        last_vk_snapshot_ = snap;
        has_vk_snapshot_ = true;
    } else {
        last_d3d_snapshot_ = snap;
        has_d3d_snapshot_ = true;
    }

    if (has_vk_snapshot_ && has_d3d_snapshot_ && last_vk_snapshot_.frame_index == last_d3d_snapshot_.frame_index) {
        last_parity_ = VjV3FilmGrainClassifier::compare_backend_parity(last_vk_snapshot_, last_d3d_snapshot_);
        diag_.dual_backend_parity_checked = true;
        diag_.dual_backend_parity_passed = last_parity_.parity_passed;
    }
    return snap;
}

vj::l10n::VjV3PlaqueEmission VjV6LiveHostBridge::resolve_combat_l10n(
    const vj::l10n::VjV3LiveTelemetrySample& sample
) {
    vj::l10n::VjV3PlaqueEmission em = l10n_bridge_.observe_telemetry(sample);
    if (config_.shadow_mode || !config_.enable_live_combat_l10n) {
        em.shadow_mode_active = true;
    }
    diag_.last_l10n_phase = em.phase;
    diag_.last_l10n_cue_count = static_cast<uint32_t>(em.cues.size());
    diag_.last_l10n_zero_overlap = em.zero_center_demo_overlap;
    ++diag_.l10n_frames_resolved;
    return em;
}

VjV3VfxParityReport VjV6LiveHostBridge::last_parity_report() const {
    return last_parity_;
}

std::string VjV6LiveHostBridge::export_mcp_diag_json() const {
    std::ostringstream os;
    os << std::fixed << std::setprecision(4);
    os << "{"
       << "\"component\":\"VjV6LiveHostBridge\","
       << "\"shadow_mode\":" << (diag_.shadow_mode ? "true" : "false") << ","
       << "\"frame_index\":" << diag_.frame_index << ","
       << "\"last_backend\":\"" << backend_to_str(diag_.last_backend) << "\","
       << "\"flags\":{"
       << "\"enable_dodge_axis_filter\":" << (config_.enable_dodge_axis_filter ? "true" : "false") << ","
       << "\"enable_vfx_trigger_curve\":" << (config_.enable_vfx_trigger_curve ? "true" : "false") << ","
       << "\"enable_audio_soft_limiter\":" << (config_.enable_audio_soft_limiter ? "true" : "false") << ","
       << "\"enable_live_combat_l10n\":" << (config_.enable_live_combat_l10n ? "true" : "false") << ","
       << "\"enable_film_grain_audit\":" << (config_.enable_film_grain_audit ? "true" : "false")
       << "},"
       << "\"counters\":{"
       << "\"frames_begun\":" << diag_.frames_begun << ","
       << "\"input_frames_processed\":" << diag_.input_frames_processed << ","
       << "\"audio_blocks_processed\":" << diag_.audio_blocks_processed << ","
       << "\"ortho_frames_audited\":" << diag_.ortho_frames_audited << ","
       << "\"l10n_frames_resolved\":" << diag_.l10n_frames_resolved
       << "},"
       << "\"input\":{"
       << "\"dodge_intent\":\"" << dodge_intent_to_str(last_input_.dodge_output.dodge_intent) << "\","
       << "\"slow_l_digital\":" << (last_input_.slow_l_digital ? "true" : "false") << ","
       << "\"mach_r_digital\":" << (last_input_.mach_r_digital ? "true" : "false")
       << "},"
       << "\"audio\":{"
       << "\"buffer_mutated\":" << (last_audio_.buffer_mutated ? "true" : "false") << ","
       << "\"observed_peak_abs\":" << last_audio_.observed_peak_abs << ","
       << "\"samples_soft_limited\":" << last_audio_.limiter_stats.samples_soft_limited
       << "},"
       << "\"ortho_audit\":{"
       << "\"ortho_batches\":" << diag_.last_ortho_batches << ","
       << "\"film_grain_count\":" << diag_.last_film_grain_count << ","
       << "\"zoom_spotlight_count\":" << diag_.last_zoom_spotlight_count << ","
       << "\"pillar_seam_mitigated\":" << diag_.last_pillar_seam_mitigated << ","
       << "\"dual_backend_parity_checked\":" << (diag_.dual_backend_parity_checked ? "true" : "false") << ","
       << "\"dual_backend_parity_passed\":" << (diag_.dual_backend_parity_passed ? "true" : "false")
       << "},"
       << "\"l10n\":{"
       << "\"phase\":\"" << l10n_phase_to_str(diag_.last_l10n_phase) << "\","
       << "\"cue_count\":" << diag_.last_l10n_cue_count << ","
       << "\"zero_center_demo_overlap\":" << (diag_.last_l10n_zero_overlap ? "true" : "false")
       << "}"
       << "}";
    return os.str();
}

} // namespace vj

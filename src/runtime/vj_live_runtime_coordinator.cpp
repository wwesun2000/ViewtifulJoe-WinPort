#include "vj_live_runtime_coordinator.hpp"

#include <cmath>
#include <cstdio>
#include <system_error>

namespace vj::runtime {

VjLiveRuntimeCoordinator::VjLiveRuntimeCoordinator()
    : ppc_exec_(std::make_unique<VjPpcExecBridge>(config_.ppc_config)),
      save_card_(std::make_unique<VjSaveAndCardBridge>(config_.save_config)),
      tas_capture_(std::make_unique<VjTasAndCaptureBridge>(config_.tas_auto_lap_interval_frames)),
      mod_loader_(std::make_unique<VjModLoader>()),
      audio_pipeline_(std::make_unique<VjAudioPipeline>(config_.audio_config)),
      hle_bridge_(std::make_unique<VjHleSubsystemBridge>(config_.hle_config)) {}

VjLiveRuntimeCoordinator::~VjLiveRuntimeCoordinator() {
    if (audio_pipeline_) {
        audio_pipeline_->stop();
    }
    if (save_card_ && save_card_->is_mounted()) {
        (void)save_card_->unmount();
    }
}

LiveCoordinatorInitReport VjLiveRuntimeCoordinator::initialize(const LiveCoordinatorConfig& config) {
    if (audio_pipeline_) {
        audio_pipeline_->stop();
    }
    if (save_card_ && save_card_->is_mounted()) {
        (void)save_card_->unmount();
    }

    config_ = config;
    if (!config_.active_game_id.empty()) {
        if (config_.ppc_config.game_id.empty()) {
            config_.ppc_config.game_id = config_.active_game_id;
        }
        if (config_.save_config.game_id.empty()) {
            config_.save_config.game_id = config_.active_game_id;
        }
    }

    ppc_exec_       = std::make_unique<VjPpcExecBridge>(config_.ppc_config);
    save_card_      = std::make_unique<VjSaveAndCardBridge>(config_.save_config);
    tas_capture_    = std::make_unique<VjTasAndCaptureBridge>(config_.tas_auto_lap_interval_frames);
    mod_loader_     = std::make_unique<VjModLoader>();
    audio_pipeline_ = std::make_unique<VjAudioPipeline>(config_.audio_config);
    hle_bridge_     = std::make_unique<VjHleSubsystemBridge>(config_.hle_config);

    halted_              = false;
    current_frame_index_ = 0ull;
    frames_completed_    = 0ull;
    current_vfx_bitmask_ = 0u;
    current_vfx_mode_    = VfxTimeScaleMode::Normal;
    guest_halt_count_    = 0ull;
    pad_steps_executed_  = 0ull;
    tas_override_steps_  = 0ull;
    last_halt_note_.clear();

    LiveCoordinatorInitReport report{};
    report.ok = true;

    if (config_.mount_save_card_on_init) {
        report.save_report = save_card_->mount_and_load();
        report.save_card_mounted = report.save_report.ok && save_card_->is_mounted();
        if (!report.save_report.ok) {
            report.warnings.push_back("save_card_mount_failed: " + report.save_report.message);
            report.ok = false;
        }
    }

    if (config_.scan_and_apply_mods_on_init && !config_.mods_root.empty()) {
        std::error_code ec{};
        if (std::filesystem::exists(config_.mods_root, ec) && !ec) {
            report.mod_scan_report = mod_loader_->scan_mods_directory(
                config_.mods_root,
                config_.active_game_id
            );
            for (const std::string& w : report.mod_scan_report.warnings) {
                report.warnings.push_back(w);
            }

            RelMemoryRegion* rel_mem = config_.apply_rel_patches_on_init
                ? &hle_bridge_->rel_memory()
                : nullptr;
            const uint32_t rel_base = config_.apply_rel_patches_on_init
                ? config_.hle_config.rel_region_base_vaddr
                : 0u;

            report.mod_apply_report = mod_loader_->apply_to_vfs(
                hle_bridge_->dvd_vfs(),
                rel_mem,
                rel_base
            );
            for (const std::string& err : report.mod_apply_report.errors) {
                report.warnings.push_back("mod_apply_error: " + err);
            }
        } else {
            report.warnings.push_back("mods_root_not_found");
        }
    }

    if (config_.start_audio_on_init) {
        std::string audio_err{};
        report.audio_started = audio_pipeline_->start(audio_err);
        report.audio_error = audio_err;
        if (!report.audio_started) {
            report.warnings.push_back("audio_start_failed: " + audio_err);
            report.ok = false;
        }
    }

    initialized_ = report.ok;
    last_init_report_ = report;
    return report;
}

void VjLiveRuntimeCoordinator::reset() {
    if (ppc_exec_) {
        ppc_exec_->reset();
    }
    if (save_card_) {
        save_card_->reset_slots();
    }
    if (tas_capture_) {
        tas_capture_->reset();
    }
    if (mod_loader_) {
        mod_loader_->clear();
    }
    if (audio_pipeline_) {
        audio_pipeline_->reset();
    }
    if (hle_bridge_) {
        hle_bridge_->reset();
    }

    halted_              = false;
    current_frame_index_ = 0ull;
    frames_completed_    = 0ull;
    current_vfx_bitmask_ = 0u;
    current_vfx_mode_    = VfxTimeScaleMode::Normal;
    guest_halt_count_    = 0ull;
    pad_steps_executed_  = 0ull;
    tas_override_steps_  = 0ull;
    last_halt_note_.clear();
}

LiveFrameBeginReport VjLiveRuntimeCoordinator::on_frame_begin(uint64_t frame_idx, uint32_t vfx_bitmask) {
    current_frame_index_ = frame_idx;
    current_vfx_bitmask_ = vfx_bitmask;

    VfxTimeScaleMode mode = VfxTimeScaleMode::Normal;
    if ((vfx_bitmask & config_.vfx_slow_mask) != 0u) {
        mode = VfxTimeScaleMode::Slow;
    } else if ((vfx_bitmask & config_.vfx_mach_speed_mask) != 0u) {
        mode = VfxTimeScaleMode::MachSpeed;
    }

    current_vfx_mode_ = mode;
    audio_pipeline_->set_vfx_time_scale(mode);

    LiveFrameBeginReport report{};
    report.frame_index       = frame_idx;
    report.vfx_bitmask       = vfx_bitmask;
    report.applied_vfx_mode  = mode;
    report.audio_pitch_scale = audio_pipeline_->current_vfx_pitch_scale();
    return report;
}

LiveFrameEndReport VjLiveRuntimeCoordinator::on_frame_end(const LiveFrameMetrics& metrics) {
    LiveFrameEndReport report{};
    report.frame_index = metrics.frame_index;

    if (metrics.pump_audio_subframe) {
        report.audio_pump   = audio_pipeline_->pump_one_subframe();
        report.audio_pumped = true;
    }

    if (metrics.step_hle_frame) {
        report.hle_step    = hle_bridge_->step_frame();
        report.hle_stepped = true;
    }

    const uint32_t effective_voices = (metrics.active_ax_voices != 0u)
        ? metrics.active_ax_voices
        : static_cast<uint32_t>(report.audio_pump.active_voices);

    ppc_exec_->push_frame_metrics(
        metrics.frame_index,
        metrics.frame_duration_ms,
        metrics.ppc_insns,
        metrics.gx_draw_calls,
        metrics.gx_triangles,
        metrics.dvd_reads,
        metrics.dvd_bytes_read,
        effective_voices
    );

    ++frames_completed_;
    report.total_frames_completed = frames_completed_;
    return report;
}

FstOverrideResolution VjLiveRuntimeCoordinator::resolve_fst_override(std::string_view vpath) const {
    FstOverrideResolution best{};

    // Reject raw traversal attempts, drive prefixes, or NUL bytes before stripping leading slashes.
    for (const char ch : vpath) {
        if (ch == '\0' || ch == ':') {
            return best;
        }
    }

    const std::string normalized = normalize_vpath(vpath);
    if (normalized.empty() || !VjModLoader::is_safe_relative_path(normalized)) {
        return best;
    }

    best.normalized_vpath = normalized;

    const auto& manifests = mod_loader_->loaded_manifests();
    for (const ModManifest& manifest : manifests) {
        if (!manifest.enabled) {
            continue;
        }

        const bool candidate_outranks = !best.overridden || (manifest.priority >= best.mod_priority);
        if (!candidate_outranks) {
            continue;
        }

        bool matched_in_manifest = false;

        // 1. Check explicit per-file overrides first.
        for (const ModAssetOverrideDesc& ov : manifest.explicit_overrides) {
            const std::string ov_vpath = normalize_vpath(ov.virtual_fst_path);
            if (ov_vpath.empty() || !equals_ascii_icase(ov_vpath, normalized)) {
                continue;
            }
            if (!VjModLoader::is_safe_relative_path(ov.relative_file_path)) {
                continue;
            }

            const std::filesystem::path candidate = manifest.mod_root_dir / ov.relative_file_path;
            std::error_code ec{};
            if (std::filesystem::is_regular_file(candidate, ec) && !ec) {
                best.overridden             = true;
                best.mod_id                 = manifest.id;
                best.mod_priority           = manifest.priority;
                best.resolved_host_path     = candidate;
                best.decompress_lzs         = ov.decompress_lzs;
                best.from_explicit_override = true;
                matched_in_manifest         = true;
                break;
            }
        }

        if (matched_in_manifest) {
            continue;
        }

        // 2. Fall back to the mod's assets_subdir overlay directory.
        if (!manifest.assets_subdir.empty() && VjModLoader::is_safe_relative_path(manifest.assets_subdir)) {
            const std::filesystem::path candidate =
                manifest.mod_root_dir / manifest.assets_subdir / normalized;
            std::error_code ec{};
            if (std::filesystem::is_regular_file(candidate, ec) && !ec) {
                best.overridden             = true;
                best.mod_id                 = manifest.id;
                best.mod_priority           = manifest.priority;
                best.resolved_host_path     = candidate;
                best.decompress_lzs         = false;
                best.from_explicit_override = false;
            }
        }
    }

    return best;
}

PpcHaltSynthesisResult VjLiveRuntimeCoordinator::handle_guest_halt(
    const GuestPpcCrashState& guest_state,
    const ReadBe32Fn& read_be32,
    std::string_view note,
    const std::vector<uint32_t>& callstack_lrs,
    std::string_view explicit_output_path,
    bool halted_to_zero,
    uint32_t fault_code
) {
    halted_ = true;
    ++guest_halt_count_;
    last_halt_note_ = std::string(note);

    if (halted_to_zero) {
        return ppc_exec_->handle_halted_to_zero(
            guest_state,
            read_be32,
            note,
            callstack_lrs,
            explicit_output_path
        );
    }

    return ppc_exec_->synthesize_crash_dump(
        guest_state,
        fault_code,
        0ull,
        0ull,
        false,
        read_be32,
        note,
        callstack_lrs,
        explicit_output_path
    );
}

TasStepOutput VjLiveRuntimeCoordinator::step_tas_or_live_pad(
    const XInputSample& xinput,
    const KeyboardSample& keyboard,
    double frame_duration_ms,
    uint64_t ppc_insns,
    const VirtualPadOverride* virtual_override
) {
    const TasStepOutput out = tas_capture_->step_frame(
        xinput,
        keyboard,
        frame_duration_ms,
        ppc_insns,
        virtual_override
    );
    ++pad_steps_executed_;
    if (out.from_tas_replay) {
        ++tas_override_steps_;
    }
    return out;
}

std::string VjLiveRuntimeCoordinator::export_diagnostics_json() const {
    const PpcExecBridgeStats ppc_stats   = ppc_exec_->stats();
    const AudioPipelineStats audio_stats = audio_pipeline_->stats();
    const HleBridgeSnapshot  hle_snap    = hle_bridge_->snapshot();

    std::string telemetry_json = ppc_exec_->format_telemetry_json();
    if (telemetry_json.empty() || telemetry_json.front() != '{') {
        telemetry_json = "{}";
    }

    std::string laps_json = tas_capture_->format_laps_json();
    if (laps_json.empty() || laps_json.front() != '[') {
        laps_json = "[]";
    }

    std::string out;
    out.reserve(2048u);

    out += "{";
    out += "\"initialized\":";
    out += initialized_ ? "true" : "false";
    out += ",\"active_game_id\":\"";
    out += json_escape(config_.active_game_id);
    out += "\",\"current_frame_index\":";
    out += std::to_string(current_frame_index_);
    out += ",\"frames_completed\":";
    out += std::to_string(frames_completed_);
    out += ",\"current_vfx_bitmask\":";
    out += std::to_string(current_vfx_bitmask_);
    out += ",\"vfx_mode\":\"";
    out += vfx_mode_to_string(current_vfx_mode_);
    out += "\",\"halted\":";
    out += halted_ ? "true" : "false";
    out += ",\"guest_halt_count\":";
    out += std::to_string(guest_halt_count_);
    out += ",\"last_halt_note\":\"";
    out += json_escape(last_halt_note_);
    out += "\",\"pad_steps_executed\":";
    out += std::to_string(pad_steps_executed_);
    out += ",\"tas_override_steps\":";
    out += std::to_string(tas_override_steps_);

    // PPC Exec Bridge summary
    out += ",\"ppc_exec\":{";
    out += "\"lookup_requests\":";
    out += std::to_string(ppc_stats.lookup_requests);
    out += ",\"zero_pc_halts\":";
    out += std::to_string(ppc_stats.zero_pc_halts);
    out += ",\"crash_dumps_synthesized\":";
    out += std::to_string(ppc_stats.crash_dumps_synthesized);
    out += ",\"frames_pushed\":";
    out += std::to_string(ppc_stats.frames_pushed);
    out += ",\"telemetry\":";
    out += telemetry_json;
    out += "}";

    // Save & Card Bridge summary
    out += ",\"save_card\":{";
    out += "\"mounted\":";
    out += save_card_->is_mounted() ? "true" : "false";
    out += ",\"game_id\":\"";
    out += json_escape(save_card_->config().game_id);
    out += "\",\"card_slot_chan\":";
    out += std::to_string(save_card_->config().card_slot_chan);
    out += ",\"total_blocks\":";
    out += std::to_string(save_card_->config().total_blocks);
    out += "}";

    // TAS & Capture Bridge summary
    out += ",\"tas_capture\":{";
    out += "\"mode\":\"";
    out += tas_mode_to_string(tas_capture_->mode());
    out += "\",\"current_frame_index\":";
    out += std::to_string(tas_capture_->current_frame_index());
    out += ",\"auto_lap_interval\":";
    out += std::to_string(tas_capture_->auto_lap_interval());
    out += ",\"lap_count\":";
    out += std::to_string(tas_capture_->laps().size());
    out += ",\"laps\":";
    out += laps_json;
    out += "}";

    // Mod Loader summary
    out += ",\"mod_loader\":{";
    out += "\"loaded_mod_count\":";
    out += std::to_string(mod_loader_->loaded_manifests().size());
    out += ",\"mods_discovered\":";
    out += std::to_string(last_init_report_.mod_scan_report.mods_discovered);
    out += ",\"mods_accepted\":";
    out += std::to_string(last_init_report_.mod_scan_report.mods_accepted);
    out += ",\"mods_applied\":";
    out += std::to_string(last_init_report_.mod_apply_report.mods_applied);
    out += ",\"explicit_overrides_added\":";
    out += std::to_string(last_init_report_.mod_apply_report.explicit_overrides_added);
    out += ",\"mod_ids\":[";
    const auto& manifests = mod_loader_->loaded_manifests();
    for (size_t i = 0u; i < manifests.size(); ++i) {
        if (i > 0u) {
            out += ",";
        }
        out += "\"";
        out += json_escape(manifests[i].id);
        out += "\"";
    }
    out += "]}";

    // Audio Pipeline summary
    out += ",\"audio\":{";
    out += "\"dsp_rate_hz\":";
    out += std::to_string(audio_pipeline_->dsp_rate_hz());
    out += ",\"output_rate_hz\":";
    out += std::to_string(audio_pipeline_->output_rate_hz());
    out += ",\"total_pumps\":";
    out += std::to_string(audio_stats.total_pumps);
    out += ",\"total_dsp_frames\":";
    out += std::to_string(audio_stats.total_dsp_frames);
    out += ",\"total_output_frames_generated\":";
    out += std::to_string(audio_stats.total_output_frames_generated);
    out += ",\"total_output_frames_submitted\":";
    out += std::to_string(audio_stats.total_output_frames_submitted);
    out += ",\"vfx_pitch_scale\":";
    out += format_double(static_cast<double>(audio_pipeline_->current_vfx_pitch_scale()));
    out += ",\"aux_b_enabled\":";
    out += audio_stats.aux_b_enabled ? "true" : "false";
    out += ",\"limiter_enabled\":";
    out += audio_stats.limiter_enabled ? "true" : "false";
    out += ",\"limiter_peak_observed\":";
    out += format_double(static_cast<double>(audio_stats.limiter_peak_observed));
    out += "}";

    // HLE Subsystem Bridge summary
    out += ",\"hle\":{";
    out += "\"frames_stepped\":";
    out += std::to_string(hle_snap.frames_stepped);
    out += ",\"total_vi_retraces\":";
    out += std::to_string(hle_snap.total_vi_retraces);
    out += ",\"total_si_polls\":";
    out += std::to_string(hle_snap.total_si_polls);
    out += ",\"total_dvd_completed\":";
    out += std::to_string(hle_snap.total_dvd_completed);
    out += ",\"total_aram_chunks\":";
    out += std::to_string(hle_snap.total_aram_chunks);
    out += ",\"loaded_rel_count\":";
    out += std::to_string(hle_snap.loaded_rel_count);
    out += ",\"exi_rtc_seconds\":";
    out += std::to_string(hle_snap.exi_rtc_seconds);
    out += ",\"gx_pipeline_hash\":";
    out += std::to_string(hle_snap.gx_pipeline_hash);
    out += "}";

    out += "}";
    return out;
}

std::string VjLiveRuntimeCoordinator::normalize_vpath(std::string_view raw_vpath) {
    std::string normalized;
    normalized.reserve(raw_vpath.size());

    bool prev_slash = false;
    for (char ch : raw_vpath) {
        if (ch == '\\') {
            ch = '/';
        }
        if (ch == '/') {
            if (normalized.empty() || prev_slash) {
                continue;
            }
            prev_slash = true;
            normalized.push_back('/');
        } else {
            prev_slash = false;
            normalized.push_back(ch);
        }
    }

    while (!normalized.empty() && normalized.back() == '/') {
        normalized.pop_back();
    }
    return normalized;
}

bool VjLiveRuntimeCoordinator::equals_ascii_icase(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (size_t i = 0u; i < a.size(); ++i) {
        unsigned char ca = static_cast<unsigned char>(a[i]);
        unsigned char cb = static_cast<unsigned char>(b[i]);
        if (ca >= 'A' && ca <= 'Z') {
            ca = static_cast<unsigned char>(ca + ('a' - 'A'));
        }
        if (cb >= 'A' && cb <= 'Z') {
            cb = static_cast<unsigned char>(cb + ('a' - 'A'));
        }
        if (ca != cb) {
            return false;
        }
    }
    return true;
}

std::string VjLiveRuntimeCoordinator::json_escape(std::string_view raw) {
    std::string escaped;
    escaped.reserve(raw.size() + 8u);
    for (const char ch : raw) {
        switch (ch) {
            case '\"': escaped += "\\\""; break;
            case '\\': escaped += "\\\\"; break;
            case '\b': escaped += "\\b"; break;
            case '\f': escaped += "\\f"; break;
            case '\n': escaped += "\\n"; break;
            case '\r': escaped += "\\r"; break;
            case '\t': escaped += "\\t"; break;
            default: {
                const unsigned char uch = static_cast<unsigned char>(ch);
                if (uch < 0x20u) {
                    char buf[8]{};
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(uch));
                    escaped += buf;
                } else {
                    escaped.push_back(ch);
                }
                break;
            }
        }
    }
    return escaped;
}

const char* VjLiveRuntimeCoordinator::vfx_mode_to_string(VfxTimeScaleMode mode) noexcept {
    switch (mode) {
        case VfxTimeScaleMode::Slow:      return "Slow";
        case VfxTimeScaleMode::MachSpeed: return "MachSpeed";
        case VfxTimeScaleMode::Normal:
        default:                          return "Normal";
    }
}

const char* VjLiveRuntimeCoordinator::tas_mode_to_string(TasMuxMode mode) noexcept {
    switch (mode) {
        case TasMuxMode::RecordLive:      return "RecordLive";
        case TasMuxMode::ReplayOverride:  return "ReplayOverride";
        case TasMuxMode::LivePassthrough:
        default:                          return "LivePassthrough";
    }
}

std::string VjLiveRuntimeCoordinator::format_double(double value) {
    if (!std::isfinite(value)) {
        return "0.0";
    }
    char buf[48]{};
    std::snprintf(buf, sizeof(buf), "%.4f", value);
    return std::string(buf);
}

} // namespace vj::runtime

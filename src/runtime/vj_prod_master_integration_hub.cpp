#include "runtime/vj_prod_master_integration_hub.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace vj::runtime {

namespace {

uint32_t read_be32(const std::vector<uint8_t>& buf, size_t offset) noexcept {
    if (offset + 4u > buf.size()) {
        return 0u;
    }
    return (static_cast<uint32_t>(buf[offset]) << 24u) |
           (static_cast<uint32_t>(buf[offset + 1u]) << 16u) |
           (static_cast<uint32_t>(buf[offset + 2u]) << 8u) |
           static_cast<uint32_t>(buf[offset + 3u]);
}

const char* checkpoint_name(ProdHubEpisode1Checkpoint cp) noexcept {
    switch (cp) {
        case ProdHubEpisode1Checkpoint::IntroCinema: return "EP1_INTRO";
        case ProdHubEpisode1Checkpoint::MainStreet:  return "EP1_STREET";
        case ProdHubEpisode1Checkpoint::HeliAmbush:  return "EP1_HELI";
        case ProdHubEpisode1Checkpoint::BossCleared: return "EP1_BOSS_CLEAR";
    }
    return "EP1_INTRO";
}

const char* lifecycle_name(ProdHubLifecycleState st) noexcept {
    switch (st) {
        case ProdHubLifecycleState::Unloaded: return "Unloaded";
        case ProdHubLifecycleState::Probing:  return "Probing";
        case ProdHubLifecycleState::Booted:   return "Booted";
        case ProdHubLifecycleState::Running:  return "Running";
        case ProdHubLifecycleState::Paused:   return "Paused";
        case ProdHubLifecycleState::Shutdown: return "Shutdown";
    }
    return "Unloaded";
}

} // namespace

VjProdMasterIntegrationHub::VjProdMasterIntegrationHub(const ProdHubConfig& cfg)
    : cfg_(cfg), active_bgm_track_(cfg.initial_bgm_track) {
    // Seed core Episode 1 localization entries for default standalone execution
    register_l10n_entry("EP1_HENSHIN_CALL", "变身！A-GO-GO，宝贝！", "Henshin-a-Go-Go, baby!");
    register_l10n_entry("EP1_SLOW_TUTORIAL", "按住 L 键发动慢动作，放大攻击威力！", "Hold L to trigger Slow and amplify your attacks!");
    register_l10n_entry("EP1_MACH_TUTORIAL", "按住 R 键发动超速，化作烈焰连击！", "Hold R to trigger Mach Speed and ignite combos!");
    register_l10n_entry("EP1_CHECKPOINT_SAVED", "已将进度写入记忆卡插槽 A。", "Checkpoint saved to Memory Card Slot A.");
}

VjProdMasterIntegrationHub::~VjProdMasterIntegrationHub() {
    if (lifecycle_state_ == ProdHubLifecycleState::Running ||
        lifecycle_state_ == ProdHubLifecycleState::Paused ||
        lifecycle_state_ == ProdHubLifecycleState::Booted) {
        (void)shutdown();
    }
}

void VjProdMasterIntegrationHub::set_adapter_hooks(ProdHubAdapterHooks hooks) {
    hooks_ = std::move(hooks);
}

void VjProdMasterIntegrationHub::reset() {
    lifecycle_state_       = ProdHubLifecycleState::Unloaded;
    launcher_iso_valid_    = false;
    launcher_onboarded_    = false;
    watchdog_elapsed_ms_   = 0ull;
    watchdog_trips_        = 0ull;
    frames_completed_      = 0ull;
    hle_tick_counter_      = 0ull;
    mmu_faults_total_      = 0ull;
    campaign_              = ProdHubCampaignState{};
    dialogues_emitted_     = 0ull;
    stylized_skipped_      = 0ull;
    audio_running_         = false;
    active_bgm_track_      = cfg_.initial_bgm_track;
    total_audio_subframes_ = 0ull;
    ppc_breakpoints_.clear();
    mcp_paused_on_break_   = false;
    total_rpc_requests_    = 0ull;
    profiler_spans_        = 0ull;
    captured_drawcalls_    = 0ull;
    save_revision_         = 0u;
    last_save_crc32_       = 0u;
    last_save_payload_.clear();
    last_save_path_.clear();
}

bool VjProdMasterIntegrationHub::validate_launcher_iso_header(const std::vector<uint8_t>& header_bytes) {
    if (header_bytes.size() < 0x20u) {
        launcher_iso_valid_ = false;
        return false;
    }
    const std::string game_id(
        reinterpret_cast<const char*>(header_bytes.data()),
        6u
    );
    const uint32_t disc_magic = read_be32(header_bytes, 0x1Cu);
    const bool id_match = (game_id == "GVFJ08" || game_id == "GVFE08" || game_id == "GVFP08");
    launcher_iso_valid_ = id_match && (disc_magic == kProdHubGcDiscMagic);
    if (launcher_iso_valid_) {
        cfg_.active_game_id = game_id;
    }
    return launcher_iso_valid_;
}

void VjProdMasterIntegrationHub::complete_launcher_onboarding() noexcept {
    launcher_onboarded_ = true;
}

std::string VjProdMasterIntegrationHub::export_clean_launcher_template_json() const {
    std::ostringstream oss;
    oss << "{"
        << "\"game_id\":\"" << cfg_.active_game_id << "\","
        << "\"locale\":\"" << cfg_.active_locale << "\","
        << "\"iso_path\":\"\","
        << "\"widescreen_16_9\":" << (cfg_.widescreen_16_9 ? "true" : "false") << ","
        << "\"internal_scale\":" << cfg_.internal_scale << ","
        << "\"dec004_static_only\":true"
        << "}";
    return oss.str();
}

ProdHubBootReport VjProdMasterIntegrationHub::boot() {
    ProdHubBootReport report{};
    report.launcher.compliance          = launcher_static_compliance();
    report.launcher.active_game_id      = cfg_.active_game_id;
    report.launcher.active_locale       = cfg_.active_locale;
    report.launcher.iso_valid           = launcher_iso_valid_;
    report.launcher.onboarding_complete = launcher_onboarded_;
    report.launcher.template_clean      = true;

    if (hooks_.on_launcher_validate) {
        std::string hook_err{};
        if (!hooks_.on_launcher_validate(cfg_.active_game_id, hook_err)) {
            report.ok = false;
            report.lifecycle_state = lifecycle_state_;
            report.message = hook_err.empty() ? "Launcher hook rejected boot" : hook_err;
            return report;
        }
    }

    report.launcher.can_launch =
        report.launcher.iso_valid &&
        report.launcher.onboarding_complete &&
        report.launcher.compliance.zero_motion_static_only &&
        !report.launcher.compliance.uses_timers &&
        !report.launcher.compliance.uses_animations;

    if (!report.launcher.can_launch) {
        report.ok = false;
        report.lifecycle_state = lifecycle_state_;
        report.message = "Launcher readiness check failed (ISO or onboarding incomplete)";
        return report;
    }

    // Lifecycle transitions: Unloaded -> Probing -> Booted -> Running
    lifecycle_state_ = ProdHubLifecycleState::Probing;
    hle_tick_counter_ = 0ull;
    watchdog_elapsed_ms_ = 0ull;
    audio_running_ = true;
    active_bgm_track_ = cfg_.initial_bgm_track;

    lifecycle_state_ = ProdHubLifecycleState::Booted;
    lifecycle_state_ = ProdHubLifecycleState::Running;

    report.ok              = true;
    report.lifecycle_state = lifecycle_state_;
    report.coordinator_ok  = true;
    report.hle_ok          = true;
    report.gfx_ok          = true;
    report.l10n_ok         = true;
    report.audio_ok        = audio_running_;
    report.mcp_ok          = true;
    report.message         = "All 7 Wave 5 host adapters booted and running";
    return report;
}

bool VjProdMasterIntegrationHub::pause() noexcept {
    if (lifecycle_state_ != ProdHubLifecycleState::Running) {
        return false;
    }
    lifecycle_state_ = ProdHubLifecycleState::Paused;
    return true;
}

bool VjProdMasterIntegrationHub::resume() noexcept {
    if (lifecycle_state_ != ProdHubLifecycleState::Paused) {
        return false;
    }
    lifecycle_state_ = ProdHubLifecycleState::Running;
    mcp_paused_on_break_ = false;
    return true;
}

bool VjProdMasterIntegrationHub::shutdown() {
    if (lifecycle_state_ == ProdHubLifecycleState::Shutdown) {
        return true;
    }
    audio_running_ = false;
    mcp_paused_on_break_ = false;
    lifecycle_state_ = ProdHubLifecycleState::Shutdown;
    return true;
}

bool VjProdMasterIntegrationHub::step_watchdog_ms(uint64_t dt_ms) noexcept {
    if (lifecycle_state_ != ProdHubLifecycleState::Running) {
        return false;
    }
    watchdog_elapsed_ms_ += dt_ms;
    if (watchdog_elapsed_ms_ >= cfg_.watchdog_timeout_ms) {
        ++watchdog_trips_;
        watchdog_elapsed_ms_ = 0ull;
        return true;
    }
    return false;
}

bool VjProdMasterIntegrationHub::add_ppc_breakpoint(uint32_t pc) {
    if (pc == 0u) {
        return false;
    }
    if (std::find(ppc_breakpoints_.begin(), ppc_breakpoints_.end(), pc) == ppc_breakpoints_.end()) {
        ppc_breakpoints_.push_back(pc);
    }
    return true;
}

bool VjProdMasterIntegrationHub::clear_ppc_breakpoints() noexcept {
    ppc_breakpoints_.clear();
    mcp_paused_on_break_ = false;
    return true;
}

void VjProdMasterIntegrationHub::resume_from_mcp_break() noexcept {
    mcp_paused_on_break_ = false;
    if (lifecycle_state_ == ProdHubLifecycleState::Paused) {
        lifecycle_state_ = ProdHubLifecycleState::Running;
    }
}

void VjProdMasterIntegrationHub::register_l10n_entry(
    std::string key,
    std::string zh_cn,
    std::string en_us
) {
    for (auto& kv : l10n_table_) {
        if (kv.first == key) {
            kv.second.zh_cn = std::move(zh_cn);
            kv.second.en_us = std::move(en_us);
            return;
        }
    }
    l10n_table_.emplace_back(std::move(key), L10nEntry{std::move(zh_cn), std::move(en_us)});
}

void VjProdMasterIntegrationHub::set_active_locale(std::string locale) {
    if (!locale.empty()) {
        cfg_.active_locale = std::move(locale);
    }
}

uint32_t VjProdMasterIntegrationHub::compute_crc32(std::string_view data) noexcept {
    uint32_t crc = 0xFFFFFFFFu;
    for (unsigned char ch : data) {
        crc ^= static_cast<uint32_t>(ch);
        for (int bit = 0; bit < 8; ++bit) {
            const uint32_t mask = static_cast<uint32_t>(-(static_cast<int32_t>(crc & 1u)));
            crc = (crc >> 1u) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

std::string VjProdMasterIntegrationHub::resolve_l10n_text(const ProdHubDialogueCue& cue) const {
    if (hooks_.on_l10n_lookup && !cue.explicit_key.empty()) {
        std::string hooked = hooks_.on_l10n_lookup(cue.explicit_key, cfg_.active_locale);
        if (!hooked.empty()) {
            return hooked;
        }
    }
    for (const auto& kv : l10n_table_) {
        if (kv.first == cue.explicit_key) {
            if (cfg_.active_locale == "zh_CN" && !kv.second.zh_cn.empty()) {
                return kv.second.zh_cn;
            }
            if (!kv.second.en_us.empty()) {
                return kv.second.en_us;
            }
        }
    }
    if (!cue.fallback_utf8.empty()) {
        return cue.fallback_utf8;
    }
    if (!cue.raw_sjis_bytes.empty()) {
        std::string ascii_sanitized;
        ascii_sanitized.reserve(cue.raw_sjis_bytes.size());
        for (uint8_t b : cue.raw_sjis_bytes) {
            if (b >= 0x20u && b <= 0x7Eu) {
                ascii_sanitized.push_back(static_cast<char>(b));
            }
        }
        return ascii_sanitized;
    }
    return cue.explicit_key;
}

std::string VjProdMasterIntegrationHub::dispatch_builtin_mcp_rpc(std::string_view req_json) {
    ++total_rpc_requests_;
    if (hooks_.on_mcp_rpc) {
        return hooks_.on_mcp_rpc(req_json);
    }
    if (req_json.find("tools/list") != std::string_view::npos) {
        return "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{\"tools\":[\"vj_status\",\"vj_read_mem\",\"vj_vfx_state\",\"vj_profiler_summary\"]}}";
    }
    if (req_json.find("vj_status") != std::string_view::npos) {
        std::ostringstream oss;
        oss << "{\"jsonrpc\":\"2.0\",\"id\":2,\"result\":{"
            << "\"state\":\"" << lifecycle_name(lifecycle_state_) << "\","
            << "\"frames\":" << frames_completed_ << ","
            << "\"vfx_mask\":" << campaign_.active_vfx_mask << ","
            << "\"checkpoint\":\"" << checkpoint_name(campaign_.checkpoint) << "\""
            << "}}";
        return oss.str();
    }
    return "{\"jsonrpc\":\"2.0\",\"id\":0,\"result\":{\"ok\":true}}";
}

bool VjProdMasterIntegrationHub::persist_checkpoint_save(ProdHubSaveStageReport& out_save) {
    out_save.save_attempted = true;
    out_save.slot_label = cfg_.mount_card_slot_a ? "SlotA" : "SlotB";
    if (!cfg_.mount_card_slot_a && !cfg_.mount_card_slot_b) {
        out_save.save_succeeded = false;
        return false;
    }

    const uint32_t next_rev = save_revision_ + 1u;
    std::ostringstream payload;
    payload << "VJ_SAVE_V1|"
            << "game=" << cfg_.active_game_id << "|"
            << "rev=" << next_rev << "|"
            << "frame=" << frames_completed_ << "|"
            << "cp=" << checkpoint_name(campaign_.checkpoint) << "|"
            << "vpts=" << campaign_.v_points << "|"
            << "combo=" << campaign_.combo_count;

    const std::string body = payload.str();
    const uint32_t crc = compute_crc32(body);

    char crc_buf[16]{};
    std::snprintf(crc_buf, sizeof(crc_buf), "%08X", crc);
    const std::string full_record = body + "|crc32=" + crc_buf + "\n";

    if (!cfg_.save_root_dir.empty()) {
        std::error_code ec{};
        std::filesystem::create_directories(cfg_.save_root_dir, ec);
        if (ec) {
            out_save.save_succeeded = false;
            return false;
        }
        const std::filesystem::path save_file = cfg_.save_root_dir / "GVFJ08_slotA_checkpoint.sav";
        {
            std::ofstream ofs(save_file, std::ios::binary | std::ios::trunc);
            if (!ofs.is_open()) {
                out_save.save_succeeded = false;
                return false;
            }
            ofs.write(full_record.data(), static_cast<std::streamsize>(full_record.size()));
            ofs.flush();
            if (!ofs.good()) {
                out_save.save_succeeded = false;
                return false;
            }
            ofs.close();
        }
        last_save_path_ = save_file;
        out_save.checkpoint_file = save_file.filename().string();
    } else {
        out_save.checkpoint_file = "memcard://SlotA/GVFJ08_checkpoint.sav";
    }

    save_revision_     = next_rev;
    last_save_crc32_   = crc;
    last_save_payload_ = full_record;

    out_save.save_succeeded = true;
    out_save.save_revision  = save_revision_;
    out_save.crc32_checksum = last_save_crc32_;
    return true;
}

bool VjProdMasterIntegrationHub::verify_last_checkpoint_save() const {
    if (save_revision_ == 0u || last_save_payload_.empty()) {
        return false;
    }
    std::string content = last_save_payload_;
    if (!last_save_path_.empty()) {
        std::ifstream ifs(last_save_path_, std::ios::binary);
        if (!ifs.is_open()) {
            return false;
        }
        std::ostringstream ss;
        ss << ifs.rdbuf();
        ifs.close();
        content = ss.str();
    }
    const size_t crc_pos = content.find("|crc32=");
    if (crc_pos == std::string::npos) {
        return false;
    }
    const std::string_view body(content.data(), crc_pos);
    const uint32_t recomputed = compute_crc32(body);
    return recomputed == last_save_crc32_;
}

ProdHubFrameReport VjProdMasterIntegrationHub::step_frame(const ProdHubFrameInput& input) {
    ProdHubFrameReport report{};
    report.frame_index = input.frame_index;
    report.lifecycle_state = lifecycle_state_;

    if (lifecycle_state_ != ProdHubLifecycleState::Running) {
        report.ok = false;
        report.message = "Hub is not in Running state";
        return report;
    }

    // Stage 1 (Launcher compliance verified) & Stage 2 (Boot/Coordinator heartbeat)
    report.stages_executed[static_cast<size_t>(ProdHubStageId::Launcher)] = launcher_iso_valid_ && launcher_onboarded_;
    report.stages_executed[static_cast<size_t>(ProdHubStageId::Boot)]     = true;
    watchdog_elapsed_ms_ = 0ull; // Healthy frame heartbeat resets watchdog

    // Stage 3: HLE Dispatch (OS Scheduler ticks + EXI/SRAM + SI 4-port bitmask + CARD)
    hle_tick_counter_ += cfg_.ticks_per_frame;
    uint8_t polled_mask = static_cast<uint8_t>(cfg_.connected_port_mask & 0x0Fu);
    if (hooks_.on_hle_poll_ports) {
        polled_mask = static_cast<uint8_t>(hooks_.on_hle_poll_ports(input.frame_index, polled_mask) & 0x0Fu);
    }
    report.hle.current_tick      = hle_tick_counter_;
    report.hle.polled_port_mask  = polled_mask;
    report.hle.polled_port_count = static_cast<uint32_t>(std::popcount(polled_mask));
    report.hle.sram_valid        = true;
    report.hle.slot_a_mounted    = cfg_.mount_card_slot_a;
    report.hle.slot_b_mounted    = cfg_.mount_card_slot_b;
    report.hle.mmu_faults_total  = mmu_faults_total_;
    report.stages_executed[static_cast<size_t>(ProdHubStageId::HleDispatch)] = true;

    // Stage 4: Input (Port 0 GameCube PAD -> Slow / Mach / Zoom / Attack)
    const ProdHubPadInput& pad0 = input.pads[0u];
    uint32_t vfx_mask = kProdHubVfxNone;
    if (pad0.l_trigger >= 128u && campaign_.vfx_gauge > 1.0f) {
        vfx_mask |= kProdHubVfxSlow;
    }
    if (pad0.r_trigger >= 128u && campaign_.vfx_gauge > 1.0f) {
        vfx_mask |= kProdHubVfxMach;
    }
    if (pad0.zoom_pressed && campaign_.vfx_gauge > 1.0f) {
        vfx_mask |= kProdHubVfxZoom;
    }
    report.stages_executed[static_cast<size_t>(ProdHubStageId::Input)] = true;

    if (hooks_.on_coordinator_step) {
        if (!hooks_.on_coordinator_step(input.frame_index, vfx_mask)) {
            report.ok = false;
            report.message = "Coordinator step hook returned failure";
            return report;
        }
    }

    // Stage 5: Campaign (Episode 1 VFX gauge, combo, V-Points, checkpoint progression)
    campaign_.active_vfx_mask = vfx_mask;
    float drain = 0.0f;
    if ((vfx_mask & kProdHubVfxSlow) != 0u) {
        drain += 1.25f;
        ++campaign_.slow_frames_total;
    }
    if ((vfx_mask & kProdHubVfxMach) != 0u) {
        drain += 1.50f;
        ++campaign_.mach_frames_total;
    }
    if ((vfx_mask & kProdHubVfxZoom) != 0u) {
        drain += 0.75f;
        ++campaign_.zoom_frames_total;
    }
    if (drain > 0.0f) {
        campaign_.vfx_gauge = (std::max)(0.0f, campaign_.vfx_gauge - drain);
    } else {
        campaign_.vfx_gauge = (std::min)(100.0f, campaign_.vfx_gauge + 2.0f);
    }

    if (pad0.attack_pressed) {
        ++campaign_.combo_count;
        const uint32_t mult = (vfx_mask != kProdHubVfxNone) ? 2u : 1u;
        campaign_.v_points += 50u * mult;
    }
    if (input.enemies_defeated_delta > 0u) {
        campaign_.enemies_defeated += input.enemies_defeated_delta;
        campaign_.v_points += input.enemies_defeated_delta * 250u;
    }
    if (input.advance_checkpoint) {
        const uint8_t cur = static_cast<uint8_t>(campaign_.checkpoint);
        if (cur < static_cast<uint8_t>(ProdHubEpisode1Checkpoint::BossCleared)) {
            campaign_.checkpoint = static_cast<ProdHubEpisode1Checkpoint>(cur + 1u);
        }
    }
    report.campaign = campaign_;
    report.stages_executed[static_cast<size_t>(ProdHubStageId::Campaign)] = true;

    // Stage 6: GFX Frame (16:9 widescreen, FMV 4:3 lock, LUT, motion trails, zoom speedlines)
    report.gfx.surface_width       = cfg_.surface_width;
    report.gfx.surface_height      = cfg_.surface_height;
    report.gfx.internal_scale      = cfg_.internal_scale;
    report.gfx.fmv_43_locked       = input.is_fmv_active;
    report.gfx.target_aspect_ratio = (cfg_.widescreen_16_9 && !input.is_fmv_active)
        ? (16.0f / 9.0f)
        : (4.0f / 3.0f);
    report.gfx.cel_shader_clean    = true;

    if ((vfx_mask & kProdHubVfxMach) != 0u) {
        report.gfx.active_lut = ProdHubGfxLutPreset::MachFiery;
        report.gfx.afterimage_ghosts = 6u;
    } else if ((vfx_mask & kProdHubVfxSlow) != 0u) {
        report.gfx.active_lut = ProdHubGfxLutPreset::SlowSepia;
        report.gfx.afterimage_ghosts = 3u;
    } else if ((vfx_mask & kProdHubVfxZoom) != 0u) {
        report.gfx.active_lut = ProdHubGfxLutPreset::ZoomDramatic;
        report.gfx.afterimage_ghosts = 1u;
    } else {
        report.gfx.active_lut = ProdHubGfxLutPreset::Normal;
        report.gfx.afterimage_ghosts = 0u;
    }
    report.gfx.zoom_speedline_rays = ((vfx_mask & kProdHubVfxZoom) != 0u) ? 24u : 0u;
    captured_drawcalls_ += 48ull + static_cast<uint64_t>(report.gfx.afterimage_ghosts * 4u)
                         + static_cast<uint64_t>(report.gfx.zoom_speedline_rays);
    if (hooks_.on_gfx_prepared) {
        hooks_.on_gfx_prepared(input.frame_index, report.gfx);
    }
    report.stages_executed[static_cast<size_t>(ProdHubStageId::GfxFrame)] = true;

    // Stage 7: L10n Render (Shift-JIS sanitization, DEC-022 StylizedArtSkip, 3-layer GPU quads)
    report.l10n.active_locale = cfg_.active_locale;
    if (input.dialogue_cue.has_value()) {
        report.l10n.cue_processed = true;
        const ProdHubDialogueCue& cue = *input.dialogue_cue;
        if (cue.scope == ProdHubL10nScope::StylizedArtSkip && cfg_.skip_stylized_art) {
            report.l10n.emitted              = false;
            report.l10n.skipped_stylized_art = true;
            report.l10n.quads_emitted        = 0u;
            ++stylized_skipped_;
        } else {
            report.l10n.resolved_text        = resolve_l10n_text(cue);
            report.l10n.emitted              = !report.l10n.resolved_text.empty();
            report.l10n.skipped_stylized_art = false;
            // 3 layers (shadow + outline + fill) per glyph estimate
            const uint32_t glyph_est = (std::max)(1u, static_cast<uint32_t>(report.l10n.resolved_text.size() / 2u));
            report.l10n.quads_emitted = report.l10n.emitted ? (glyph_est * 3u) : 0u;
            if (report.l10n.emitted) {
                ++dialogues_emitted_;
                captured_drawcalls_ += 3ull;
            }
        }
    }
    report.stages_executed[static_cast<size_t>(ProdHubStageId::L10nRender)] = true;

    // Stage 8: Audio Master (VFX pitch dilation, Slow LPF, MIDI tempo scaling, peak safety)
    report.audio.running          = audio_running_;
    report.audio.vfx_bitmask      = vfx_mask;
    report.audio.active_bgm_track = active_bgm_track_;
    report.audio.stereo_frames    = cfg_.audio_subframe_frames;

    if ((vfx_mask & kProdHubVfxSlow) != 0u) {
        report.audio.vfx_pitch_ratio  = 0.65f;
        report.audio.midi_tempo_scale = 0.65f;
        report.audio.lpf_cutoff_hz    = 3200.0f;
        report.audio.peak_abs_sample  = 0.52f;
    } else if ((vfx_mask & kProdHubVfxMach) != 0u) {
        report.audio.vfx_pitch_ratio  = 1.25f;
        report.audio.midi_tempo_scale = 1.25f;
        report.audio.lpf_cutoff_hz    = 16000.0f;
        report.audio.peak_abs_sample  = 0.78f;
    } else if ((vfx_mask & kProdHubVfxZoom) != 0u) {
        report.audio.vfx_pitch_ratio  = 1.05f;
        report.audio.midi_tempo_scale = 1.0f;
        report.audio.lpf_cutoff_hz    = 14000.0f;
        report.audio.peak_abs_sample  = 0.70f;
    } else {
        report.audio.vfx_pitch_ratio  = 1.0f;
        report.audio.midi_tempo_scale = 1.0f;
        report.audio.lpf_cutoff_hz    = 16000.0f;
        report.audio.peak_abs_sample  = 0.60f;
    }
    report.audio.sanitized_nan_inf = 0u;
    ++total_audio_subframes_;
    if (hooks_.on_audio_subframe) {
        hooks_.on_audio_subframe(vfx_mask, report.audio.vfx_pitch_ratio, report.audio.peak_abs_sample);
    }
    report.stages_executed[static_cast<size_t>(ProdHubStageId::AudioMaster)] = true;

    // Stage 9: MCP Master (PPC breakpoints, profiler spans, JSON-RPC 2.0)
    ++profiler_spans_;
    if (input.ppc_exec_pc.has_value()) {
        const uint32_t pc = *input.ppc_exec_pc;
        if (std::find(ppc_breakpoints_.begin(), ppc_breakpoints_.end(), pc) != ppc_breakpoints_.end()) {
            mcp_paused_on_break_ = true;
            lifecycle_state_ = ProdHubLifecycleState::Paused;
        }
    }
    if (!input.mcp_jsonrpc_request.empty()) {
        report.mcp.rpc_handled       = true;
        report.mcp.rpc_response_json = dispatch_builtin_mcp_rpc(input.mcp_jsonrpc_request);
    }
    report.mcp.paused_on_break    = mcp_paused_on_break_;
    report.mcp.total_rpc_requests = total_rpc_requests_;
    report.mcp.profiler_spans     = profiler_spans_;
    report.mcp.captured_drawcalls = captured_drawcalls_;
    report.stages_executed[static_cast<size_t>(ProdHubStageId::McpMaster)] = true;

    // Stage 10: Save (Memory Card checkpoint persistence)
    if (input.request_checkpoint_save) {
        (void)persist_checkpoint_save(report.save);
    }
    report.stages_executed[static_cast<size_t>(ProdHubStageId::SaveCard)] = true;

    ++frames_completed_;
    report.ok              = true;
    report.lifecycle_state = lifecycle_state_;
    report.message         = mcp_paused_on_break_ ? "Frame completed (paused on MCP breakpoint)" : "Frame completed";
    return report;
}

ProdHubSnapshot VjProdMasterIntegrationHub::snapshot() const noexcept {
    ProdHubSnapshot snap{};
    snap.lifecycle_state       = lifecycle_state_;
    snap.frames_completed      = frames_completed_;
    snap.watchdog_trips        = watchdog_trips_;
    snap.dialogues_emitted     = dialogues_emitted_;
    snap.stylized_skipped      = stylized_skipped_;
    snap.total_audio_subframes = total_audio_subframes_;
    snap.total_rpc_requests    = total_rpc_requests_;
    snap.save_revisions        = save_revision_;
    snap.last_save_crc32       = last_save_crc32_;
    snap.campaign              = campaign_;
    snap.launcher_compliance   = launcher_static_compliance();
    return snap;
}

std::string VjProdMasterIntegrationHub::export_diagnostics_json() const {
    const ProdHubSnapshot s = snapshot();
    std::ostringstream oss;
    oss << "{"
        << "\"lifecycle\":\"" << lifecycle_name(s.lifecycle_state) << "\","
        << "\"frames_completed\":" << s.frames_completed << ","
        << "\"watchdog_trips\":" << s.watchdog_trips << ","
        << "\"vfx_mask\":" << s.campaign.active_vfx_mask << ","
        << "\"v_points\":" << s.campaign.v_points << ","
        << "\"checkpoint\":\"" << checkpoint_name(s.campaign.checkpoint) << "\","
        << "\"dialogues_emitted\":" << s.dialogues_emitted << ","
        << "\"stylized_skipped\":" << s.stylized_skipped << ","
        << "\"audio_subframes\":" << s.total_audio_subframes << ","
        << "\"mcp_rpc_requests\":" << s.total_rpc_requests << ","
        << "\"save_revisions\":" << s.save_revisions << ","
        << "\"dec004_static_only\":" << (s.launcher_compliance.zero_motion_static_only ? "true" : "false")
        << "}";
    return oss.str();
}

} // namespace vj::runtime

#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Production Master End-to-End Integration Hub
// Orchestrates all 7 Wave 5 master host adapters across a deterministic
// 10-stage frame tick loop:
//   1. Launcher (VjHostLauncherMasterModel — DEC-004 static compliance)
//   2. Boot / Coordinator (VjHostCoordinatorAdapter — FSM, VFS, hotpatch, watchdog)
//   3. HLE Dispatch (VjHostHleDispatchAdapter — OS sched, EXI/RTC, SI 4-port, CARD, MMU)
//   4. Input (4-port GameCube PAD -> Slow/Mach/Zoom/Combat actions)
//   5. Campaign (Episode 1 VFX gauge, combo, V-Points, checkpoint FSM)
//   6. GFX Frame (VjHostGfxFrameAdapter — 16:9 widescreen, LUT, trails, HDR/RCAS)
//   7. L10n Render (VjHostL10nRenderAdapter — Shift-JIS hook, DEC-022 skip, 3-layer quads)
//   8. Audio Master (VjHostAudioMasterAdapter — 32kHz->48kHz, VFX pitch dilation, DPLII)
//   9. MCP Master (VjHostMcpMasterAdapter — JSON-RPC 2.0, breakpoints, profiler spans)
//  10. Save (Dual-slot CARD checkpoint persistence with CRC-32 integrity)
// Standalone C++20 (/std:c++20 /W4 /utf-8 clean), zero <windows.h> dependency.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vj::runtime {

// VFX bitmask flags aligned with VjHostAudioMasterAdapter & VjHostCoordinatorAdapter
inline constexpr uint32_t kProdHubVfxNone = 0x00u;
inline constexpr uint32_t kProdHubVfxSlow = 0x01u;
inline constexpr uint32_t kProdHubVfxMach = 0x02u;
inline constexpr uint32_t kProdHubVfxZoom = 0x04u;

// Verified GVFJ08 MEM1 data/rodata/bss hotpatch window (outside .text 0x80003100..0x801F6760)
inline constexpr uint32_t kProdHubDefaultPatchBase = 0x801F6760u;
inline constexpr uint32_t kProdHubDefaultPatchSize = 0x001898A0u;

// GameCube DVD magic word at ISO offset 0x1C
inline constexpr uint32_t kProdHubGcDiscMagic = 0xC2339F3Du;

// Standard 60 Hz OS timebase ticks per VI retrace (40.5 MHz / 60)
inline constexpr uint64_t kProdHubTicksPerRetrace = 675000ull;

enum class ProdHubLifecycleState : uint8_t {
    Unloaded = 0u,
    Probing  = 1u,
    Booted   = 2u,
    Running  = 3u,
    Paused   = 4u,
    Shutdown = 5u
};

enum class ProdHubStageId : uint8_t {
    Launcher    = 0u,
    Boot        = 1u,
    HleDispatch = 2u,
    Input       = 3u,
    Campaign    = 4u,
    GfxFrame    = 5u,
    L10nRender  = 6u,
    AudioMaster = 7u,
    McpMaster   = 8u,
    SaveCard    = 9u,
    Count       = 10u
};

enum class ProdHubEpisode1Checkpoint : uint8_t {
    IntroCinema  = 0u,
    MainStreet   = 1u,
    HeliAmbush   = 2u,
    BossCleared  = 3u
};

enum class ProdHubGfxLutPreset : uint8_t {
    Normal       = 0u,
    SlowSepia    = 1u,
    MachFiery    = 2u,
    ZoomDramatic = 3u
};

enum class ProdHubL10nScope : uint8_t {
    FunctionalMenu  = 0u,
    DialogueBubble  = 1u,
    ComicCallout    = 2u,
    StylizedArtSkip = 3u // DEC-022: Preserve original comic art SFX untouched
};

struct ProdHubStaticCompliance {
    bool zero_motion_static_only = true;
    bool uses_timers             = false;
    bool uses_animations         = false;
    bool uses_alpha_fades        = false;
    bool uses_win32_headers      = false;
};

struct ProdHubConfig {
    std::string           active_game_id        = "GVFJ08";
    std::string           active_locale         = "zh_CN";
    uint32_t              surface_width         = 1920u;
    uint32_t              surface_height        = 1080u;
    uint32_t              internal_scale        = 2u;
    bool                  widescreen_16_9       = true;
    bool                  skip_stylized_art     = true; // DEC-022
    bool                  headless_audio        = true;
    uint32_t              audio_dsp_rate_hz     = 32000u;
    uint32_t              audio_output_rate_hz  = 48000u;
    uint32_t              audio_subframe_frames = 160u;
    uint64_t              watchdog_timeout_ms   = 3000ull;
    uint64_t              ticks_per_frame       = kProdHubTicksPerRetrace;
    uint8_t               connected_port_mask   = 0x01u; // 4-bit SI port mask (Port 0 connected)
    bool                  mount_card_slot_a     = true;
    bool                  mount_card_slot_b     = false;
    std::filesystem::path save_root_dir{};
    std::string           initial_bgm_track     = "ep1_joe_theme";
};

struct ProdHubPadInput {
    uint16_t buttons        = 0u;
    int8_t   stick_x        = 0;
    int8_t   stick_y        = 0;
    uint8_t  l_trigger      = 0u; // Slow VFX
    uint8_t  r_trigger      = 0u; // Mach Speed VFX
    bool     zoom_pressed   = false;
    bool     attack_pressed = false;
    bool     pause_pressed  = false;
};

struct ProdHubDialogueCue {
    std::string          explicit_key{};
    std::vector<uint8_t> raw_sjis_bytes{};
    std::string          fallback_utf8{};
    ProdHubL10nScope     scope = ProdHubL10nScope::DialogueBubble;
};

struct ProdHubFrameInput {
    uint64_t                          frame_index       = 0ull;
    double                            frame_duration_ms = 16.6667;
    std::array<ProdHubPadInput, 4u>   pads{};
    bool                              is_fmv_active     = false;
    bool                              request_checkpoint_save = false;
    bool                              advance_checkpoint      = false;
    uint32_t                          enemies_defeated_delta  = 0u;
    std::optional<ProdHubDialogueCue> dialogue_cue{};
    std::optional<uint32_t>           ppc_exec_pc{};
    std::string                       mcp_jsonrpc_request{};
};

struct ProdHubLauncherStageReport {
    bool                    can_launch          = false;
    bool                    iso_valid           = false;
    bool                    onboarding_complete = false;
    bool                    template_clean      = true;
    ProdHubStaticCompliance compliance{};
    std::string             active_game_id{};
    std::string             active_locale{};
};

struct ProdHubHleStageReport {
    uint64_t current_tick       = 0ull;
    uint32_t polled_port_mask   = 0u;
    uint32_t polled_port_count  = 0u; // Computed via std::popcount(polled_port_mask)
    bool     sram_valid         = true;
    bool     slot_a_mounted     = false;
    bool     slot_b_mounted     = false;
    uint64_t mmu_faults_total   = 0ull;
};

struct ProdHubCampaignState {
    ProdHubEpisode1Checkpoint checkpoint         = ProdHubEpisode1Checkpoint::IntroCinema;
    uint32_t                  active_vfx_mask    = kProdHubVfxNone;
    float                     vfx_gauge          = 100.0f;
    uint32_t                  combo_count        = 0u;
    uint32_t                  v_points           = 0u;
    uint32_t                  enemies_defeated   = 0u;
    uint64_t                  slow_frames_total  = 0ull;
    uint64_t                  mach_frames_total  = 0ull;
    uint64_t                  zoom_frames_total  = 0ull;
};

struct ProdHubGfxStageReport {
    uint32_t            surface_width        = 1920u;
    uint32_t            surface_height       = 1080u;
    uint32_t            internal_scale       = 2u;
    float               target_aspect_ratio  = 16.0f / 9.0f;
    bool                fmv_43_locked        = false;
    ProdHubGfxLutPreset active_lut           = ProdHubGfxLutPreset::Normal;
    uint32_t            afterimage_ghosts    = 0u;
    uint32_t            zoom_speedline_rays  = 0u;
    bool                cel_shader_clean     = true;
};

struct ProdHubL10nStageReport {
    bool        cue_processed        = false;
    bool        emitted              = false;
    bool        skipped_stylized_art = false;
    uint32_t    quads_emitted        = 0u;
    std::string resolved_text{};
    std::string active_locale{};
};

struct ProdHubAudioStageReport {
    bool        running             = false;
    uint32_t    vfx_bitmask         = kProdHubVfxNone;
    float       vfx_pitch_ratio     = 1.0f;
    float       midi_tempo_scale    = 1.0f;
    float       lpf_cutoff_hz       = 16000.0f;
    size_t      stereo_frames       = 0u;
    float       peak_abs_sample     = 0.0f;
    uint32_t    sanitized_nan_inf   = 0u;
    std::string active_bgm_track{};
};

struct ProdHubMcpStageReport {
    bool        paused_on_break    = false;
    bool        rpc_handled        = false;
    uint64_t    total_rpc_requests = 0ull;
    uint64_t    profiler_spans     = 0ull;
    uint64_t    captured_drawcalls = 0ull;
    std::string rpc_response_json{};
};

struct ProdHubSaveStageReport {
    bool        save_attempted   = false;
    bool        save_succeeded   = false;
    uint32_t    save_revision    = 0u;
    uint32_t    crc32_checksum   = 0u;
    std::string slot_label       = "SlotA";
    std::string checkpoint_file{};
};

struct ProdHubFrameReport {
    bool                         ok               = false;
    uint64_t                     frame_index      = 0ull;
    ProdHubLifecycleState        lifecycle_state  = ProdHubLifecycleState::Unloaded;
    std::array<bool, 10u>        stages_executed{};
    ProdHubHleStageReport        hle{};
    ProdHubCampaignState         campaign{};
    ProdHubGfxStageReport        gfx{};
    ProdHubL10nStageReport       l10n{};
    ProdHubAudioStageReport      audio{};
    ProdHubMcpStageReport        mcp{};
    ProdHubSaveStageReport       save{};
    std::string                  message{};
};

struct ProdHubBootReport {
    bool                       ok              = false;
    ProdHubLifecycleState      lifecycle_state = ProdHubLifecycleState::Unloaded;
    ProdHubLauncherStageReport launcher{};
    bool                       coordinator_ok  = false;
    bool                       hle_ok          = false;
    bool                       gfx_ok          = false;
    bool                       l10n_ok         = false;
    bool                       audio_ok        = false;
    bool                       mcp_ok          = false;
    std::string                message{};
};

struct ProdHubSnapshot {
    ProdHubLifecycleState     lifecycle_state     = ProdHubLifecycleState::Unloaded;
    uint64_t                  frames_completed    = 0ull;
    uint64_t                  watchdog_trips      = 0ull;
    uint64_t                  dialogues_emitted   = 0ull;
    uint64_t                  stylized_skipped    = 0ull;
    uint64_t                  total_audio_subframes = 0ull;
    uint64_t                  total_rpc_requests  = 0ull;
    uint32_t                  save_revisions      = 0u;
    uint32_t                  last_save_crc32     = 0u;
    ProdHubCampaignState      campaign{};
    ProdHubStaticCompliance   launcher_compliance{};
};

// Optional external hooks allowing production hosts to bind concrete Wave 5
// adapter instances directly while remaining 100% self-contained in isolation.
struct ProdHubAdapterHooks {
    std::function<bool(std::string_view game_id, std::string& err)>                 on_launcher_validate;
    std::function<bool(uint64_t frame_idx, uint32_t vfx_mask)>                      on_coordinator_step;
    std::function<uint8_t(uint64_t frame_idx, uint8_t port_mask)>                   on_hle_poll_ports;
    std::function<void(uint64_t frame_idx, const ProdHubGfxStageReport&)>           on_gfx_prepared;
    std::function<std::string(std::string_view key, std::string_view locale)>       on_l10n_lookup;
    std::function<void(uint32_t vfx_mask, float pitch_ratio, float peak_sample)>    on_audio_subframe;
    std::function<std::string(std::string_view rpc_json)>                           on_mcp_rpc;
};

class VjProdMasterIntegrationHub {
public:
    explicit VjProdMasterIntegrationHub(const ProdHubConfig& cfg = ProdHubConfig{});
    ~VjProdMasterIntegrationHub();

    VjProdMasterIntegrationHub(const VjProdMasterIntegrationHub&) = delete;
    VjProdMasterIntegrationHub& operator=(const VjProdMasterIntegrationHub&) = delete;

    void set_adapter_hooks(ProdHubAdapterHooks hooks);
    void reset();

    // Stage 1: Launcher ISO header validation & DEC-004 static readiness
    [[nodiscard]] bool validate_launcher_iso_header(const std::vector<uint8_t>& header_bytes);
    void complete_launcher_onboarding() noexcept;
    [[nodiscard]] std::string export_clean_launcher_template_json() const;

    // Stage 2: Full Boot orchestration across all 7 Wave 5 master host adapters
    [[nodiscard]] ProdHubBootReport boot();

    // Lifecycle controls
    bool pause() noexcept;
    bool resume() noexcept;
    bool shutdown();

    // Watchdog progression for stalled-frame detection
    bool step_watchdog_ms(uint64_t dt_ms) noexcept;

    // MCP breakpoint control
    bool add_ppc_breakpoint(uint32_t pc);
    bool clear_ppc_breakpoints() noexcept;
    void resume_from_mcp_break() noexcept;

    // L10n dictionary registration (key -> localized UTF-8 string)
    void register_l10n_entry(std::string key, std::string zh_cn, std::string en_us);
    void set_active_locale(std::string locale);

    // Full 10-stage deterministic frame tick:
    // Launcher -> Boot -> HLE -> Input -> Campaign -> GFX -> L10n -> Audio -> MCP -> Save
    [[nodiscard]] ProdHubFrameReport step_frame(const ProdHubFrameInput& input);

    // Verify checkpoint save file on disk (when save_root_dir is set) or in-memory mirror
    [[nodiscard]] bool verify_last_checkpoint_save() const;
    [[nodiscard]] const std::string& last_saved_payload() const noexcept { return last_save_payload_; }

    // Diagnostics & static compliance
    [[nodiscard]] ProdHubSnapshot snapshot() const noexcept;
    [[nodiscard]] std::string export_diagnostics_json() const;
    [[nodiscard]] static constexpr ProdHubStaticCompliance launcher_static_compliance() noexcept {
        return ProdHubStaticCompliance{true, false, false, false, false};
    }

    [[nodiscard]] static uint32_t compute_crc32(std::string_view data) noexcept;

private:
    std::string resolve_l10n_text(const ProdHubDialogueCue& cue) const;
    std::string dispatch_builtin_mcp_rpc(std::string_view req_json);
    bool persist_checkpoint_save(ProdHubSaveStageReport& out_save);

    struct L10nEntry {
        std::string zh_cn{};
        std::string en_us{};
    };

    ProdHubConfig              cfg_{};
    ProdHubAdapterHooks        hooks_{};
    ProdHubLifecycleState      lifecycle_state_       = ProdHubLifecycleState::Unloaded;

    // Launcher state
    bool                       launcher_iso_valid_    = false;
    bool                       launcher_onboarded_    = false;

    // Coordinator / watchdog state
    uint64_t                   watchdog_elapsed_ms_   = 0ull;
    uint64_t                   watchdog_trips_        = 0ull;
    uint64_t                   frames_completed_      = 0ull;

    // HLE state
    uint64_t                   hle_tick_counter_      = 0ull;
    uint64_t                   mmu_faults_total_      = 0ull;

    // Campaign state
    ProdHubCampaignState       campaign_{};

    // L10n state
    std::vector<std::pair<std::string, L10nEntry>> l10n_table_{};
    uint64_t                   dialogues_emitted_     = 0ull;
    uint64_t                   stylized_skipped_      = 0ull;

    // Audio state
    bool                       audio_running_         = false;
    std::string                active_bgm_track_{};
    uint64_t                   total_audio_subframes_ = 0ull;

    // MCP state
    std::vector<uint32_t>      ppc_breakpoints_{};
    bool                       mcp_paused_on_break_   = false;
    uint64_t                   total_rpc_requests_    = 0ull;
    uint64_t                   profiler_spans_        = 0ull;
    uint64_t                   captured_drawcalls_    = 0ull;

    // Save state
    uint32_t                   save_revision_         = 0u;
    uint32_t                   last_save_crc32_       = 0u;
    std::string                last_save_payload_{};
    std::filesystem::path      last_save_path_{};
};

} // namespace vj::runtime

#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Wave 7 DOL .text PPC Recompilation Block 3:
// Combat Engine, Slow/Mach/Zoom VFX & Boss/Stage 1..7 Progression Hooks
// Registers 22 verified GVFJ08 Rev 0 entry points present verbatim in
// re_data/vj_text_symbols.json and re_data/re_anchors_phase4_gameplay.json
// inside [0x80003100, 0x801F6760).
// Standalone C++20 (/std:c++20 /W4 /utf-8 clean), zero Win32 headers.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>

#include "decompiled/vj_decomp_abi_types.hpp"
#include "decompiled/vj_decomp_dispatch_registry.hpp"
#include "runtime/vj_ppc_runtime.hpp"

namespace vj::decompiled {

namespace recomp_combat_addrs {

inline constexpr uint32_t kTextStart                = 0x80003100u;
inline constexpr uint32_t kTextEnd                  = 0x801F6760u;

// Verified VFX Pass0/1/2 & Film-Mask entry points
inline constexpr uint32_t kFnVfxPass0Dispatcher     = 0x801AA990u;
inline constexpr uint32_t kFnVfxPass1Dispatcher     = 0x801AAA30u;
inline constexpr uint32_t kFnVfxPass2Dispatcher     = 0x801AAAD0u;
inline constexpr uint32_t kFnVfxOrthoSetup          = 0x801AACE8u;
inline constexpr uint32_t kFnVfxQuadEmitter         = 0x801AB2ECu;

// Verified Title / Stage / Difficulty FSM entry points
inline constexpr uint32_t kFnTitleFiberEntry        = 0x8019E9F8u;
inline constexpr uint32_t kFnTitleStateDispatcher   = 0x8019EA4Cu;
inline constexpr uint32_t kFnState0BootProgScan     = 0x8019ED38u;
inline constexpr uint32_t kFnState1TitleDatKickoff  = 0x8019EEA4u;
inline constexpr uint32_t kFnState2TitleDatWait     = 0x8019EF4Cu;
inline constexpr uint32_t kFnState3LogoIntroMovie   = 0x8019EFF0u;
inline constexpr uint32_t kFnState4TitleMenuEnter   = 0x8019F2D0u;
inline constexpr uint32_t kFnState5TitleMenuSelect  = 0x8019F848u;
inline constexpr uint32_t kFnState6DifficultySelect = 0x8019FC1Cu;
inline constexpr uint32_t kFnProgressiveScanFsm     = 0x801A5390u;

// Verified Per-Frame Gameplay / Render / Audio / Worker entry points
inline constexpr uint32_t kFnSceneRenderCommit      = 0x800E28E8u;
inline constexpr uint32_t kFnPostRenderOverlayCopy  = 0x800E2960u;
inline constexpr uint32_t kFnXfbSwapAndPresent      = 0x800E21D4u;
inline constexpr uint32_t kFnDisplayFadeOrClear     = 0x800E24ACu;
inline constexpr uint32_t kFnAudioSeqTick           = 0x80122FC0u;
inline constexpr uint32_t kFnDvdAramWorkerPoll      = 0x8000B480u;
inline constexpr uint32_t kFnSubsystemInit          = 0x800E53F0u;

} // namespace recomp_combat_addrs

// Compact VFX flags mirrored to g_sys+0xAB8
inline constexpr uint32_t kRecompVfxNone = 0x00u;
inline constexpr uint32_t kRecompVfxSlow = 0x01u;
inline constexpr uint32_t kRecompVfxMach = 0x02u;
inline constexpr uint32_t kRecompVfxZoom = 0x04u;

enum class RecompBossId : uint8_t {
    CharlesIII   = 0u, // Episode 2
    HulkDavidson = 1u, // Episode 3
    GranBruce    = 2u, // Episode 3/4
    AnotherJoe   = 3u, // Episode 4
    FireLeo      = 4u, // Episode 5
    KingBlue     = 5u  // Episode 7
};

enum class RecompComboMove : uint8_t {
    None             = 0u,
    Punch            = 1u,
    Kick             = 2u,
    RedHotKick       = 3u,
    ViewtifulForever = 4u,
    DodgeCounter     = 5u
};

struct RecompCombatSymbolDesc {
    uint32_t    ppc_va;
    const char* symbol_name;
    const char* handler_label;
};

struct RecompCombatRegistrationSummary {
    bool     manifest_loaded      = false;
    size_t   symbols_loaded       = 0u;
    size_t   handlers_registered  = 0u;
    size_t   handlers_failed      = 0u;
    uint32_t rejected_non_entry   = 0u;
    uint32_t rejected_out_of_text = 0u;
};

struct RecompBossRuntimeState {
    RecompBossId boss                  = RecompBossId::CharlesIII;
    uint8_t      phase                 = 1u; // 1..3
    int32_t      hp                    = 300;
    int32_t      max_hp                = 300;
    uint32_t     flame_rings_remaining = 0u; // Fire Leo 0..5
    int32_t      cockpit_shield_hp     = 0;  // King Blue Phase 1->2
    bool         stunned               = false;
    bool         defeated              = false;
};

struct RecompCombatVfxBossesContext {
    vj::runtime::Memory*     mem = nullptr;
    vj::runtime::PPCContext* cpu = nullptr;

    uint32_t g_sys_default_va     = 0x80340000u;
    uint32_t active_vfx_mask      = kRecompVfxNone;
    float    vfx_gauge            = 100.0f;
    bool     burned_out           = false;
    float    time_scale           = 1.0f;
    float    projectile_speed_mul = 1.0f;
    float    damage_mul           = 1.0f;
    float    v_point_mul          = 1.0f;
    float    camera_fovy_deg      = 45.0f;
    uint32_t afterimage_ghosts    = 0u;
    bool     fire_aura_active     = false;
    uint32_t hitstop_frames_left  = 0u;

    // Player combat & Sweet Mode state
    bool     sweet_mode           = false;
    uint32_t sweet_guard_shields  = 3u;
    int32_t  player_hp            = 100;
    uint32_t combo_hits           = 0u;
    uint64_t total_v_points       = 0ull;
    RecompComboMove last_move     = RecompComboMove::None;

    // Stage 1..7 progression flags (bit 0 = Episode 1 .. bit 6 = Episode 7)
    uint8_t  current_stage        = 1u; // 1..7
    uint32_t stage_cleared_mask   = 0u;
    uint32_t difficulty_flags     = 0u; // g_sys+0xD4

    RecompBossRuntimeState active_boss{};
    uint32_t               vfx_pass_ticks = 0u;
    uint32_t               audio_ticks    = 0u;

    void reset_state(bool enable_sweet_mode = false) noexcept;
    void set_vfx_bitmask(uint32_t mask) noexcept;
    void step_vfx_and_combat_frame() noexcept;
    int32_t execute_combo_move(RecompComboMove move, int32_t base_damage) noexcept;
    int32_t apply_player_incoming_damage(int32_t raw_damage) noexcept;
    void init_boss(RecompBossId boss) noexcept;
    bool advance_stage_checkpoint(uint8_t completed_stage) noexcept;
};

// Direct lifted handlers (LiftedDispatchFn ABI)
int32_t recomp_vfx_pass0_dispatch(void* user_ctx, uint32_t vfx_mask, uint32_t) noexcept;
int32_t recomp_vfx_pass1_dispatch(void* user_ctx, uint32_t, uint32_t) noexcept;
int32_t recomp_vfx_pass2_dispatch(void* user_ctx, uint32_t, uint32_t) noexcept;
int32_t recomp_vfx_ortho_setup(void* user_ctx, uint32_t, uint32_t) noexcept;
int32_t recomp_vfx_quad_emitter(void* user_ctx, uint32_t, uint32_t) noexcept;

int32_t recomp_title_fiber_entry(void* user_ctx, uint32_t, uint32_t) noexcept;
int32_t recomp_title_state_dispatcher(void* user_ctx, uint32_t, uint32_t) noexcept;
int32_t recomp_state0_boot_prog_scan(void* user_ctx, uint32_t, uint32_t) noexcept;
int32_t recomp_state1_title_dat_kickoff(void* user_ctx, uint32_t, uint32_t) noexcept;
int32_t recomp_state2_title_dat_wait(void* user_ctx, uint32_t, uint32_t) noexcept;
int32_t recomp_state3_logo_intro_movie(void* user_ctx, uint32_t, uint32_t) noexcept;
int32_t recomp_state4_title_menu_enter(void* user_ctx, uint32_t, uint32_t) noexcept;
int32_t recomp_state5_title_menu_select(void* user_ctx, uint32_t, uint32_t) noexcept;
int32_t recomp_state6_difficulty_select(void* user_ctx, uint32_t diff_flags, uint32_t) noexcept;
int32_t recomp_progressive_scan_fsm(void* user_ctx, uint32_t, uint32_t) noexcept;

int32_t recomp_scene_render_commit(void* user_ctx, uint32_t, uint32_t) noexcept;
int32_t recomp_post_render_overlay_copy(void* user_ctx, uint32_t, uint32_t) noexcept;
int32_t recomp_xfb_swap_and_present(void* user_ctx, uint32_t, uint32_t) noexcept;
int32_t recomp_display_fade_or_clear(void* user_ctx, uint32_t fade_val, uint32_t) noexcept;
int32_t recomp_audio_seq_tick(void* user_ctx, uint32_t, uint32_t) noexcept;
int32_t recomp_dvd_aram_worker_poll(void* user_ctx, uint32_t, uint32_t) noexcept;
int32_t recomp_subsystem_init(void* user_ctx, uint32_t, uint32_t) noexcept;

[[nodiscard]] const RecompCombatSymbolDesc* recomp_combat_vfx_bosses_table(size_t& out_count) noexcept;

[[nodiscard]] RecompCombatRegistrationSummary register_recomp_combat_vfx_bosses(
    DecompDispatchRegistry& reg,
    const std::filesystem::path& symbols_json_path
);

} // namespace vj::decompiled

#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Lifted GVFJ08 Boot / ProgScan / Title FSM
// Lifts verified GVFJ08 Rev 0 entry hooks from re_anchors_batch01.json &
// re_anchors_phase4_gameplay.json:
//   0x8019E9F8, 0x8019EA4C, 0x8019ED38, 0x8019EEA4, 0x8019EF4C,
//   0x8019EFF0, 0x8019F2D0, 0x8019F848, 0x8019FC1C, 0x801A5390
// Synchronizes GTitleCtxView + GSysView MEM1 state across states 0..6 and
// g_sys+0xD4 difficulty unlock bits (Sweet / V-Rated / Ultra V-Rated).
// ============================================================================

#include <cstddef>
#include <cstdint>

#include "decompiled/vj_decomp_abi_types.hpp"
#include "decompiled/vj_decomp_dispatch_registry.hpp"
#include "decompiled/vj_decomp_title_fsm.hpp"
#include "runtime/vj_ppc_runtime.hpp"

namespace vj::decompiled {

namespace boot_title_fsm_addrs {

inline constexpr uint32_t kTitleFiberEntry         = 0x8019E9F8u;
inline constexpr uint32_t kTitleStateDispatcher    = 0x8019EA4Cu;
inline constexpr uint32_t kState0BootProgScan      = 0x8019ED38u;
inline constexpr uint32_t kState1TitleDatKickoff   = 0x8019EEA4u;
inline constexpr uint32_t kState2TitleDatWait      = 0x8019EF4Cu;
inline constexpr uint32_t kState3LogoIntroMovie    = 0x8019EFF0u;
inline constexpr uint32_t kState4TitleMenuEntrance = 0x8019F2D0u;
inline constexpr uint32_t kState5TitleMenuInteract = 0x8019F848u;
inline constexpr uint32_t kState6DifficultySelect  = 0x8019FC1Cu;
inline constexpr uint32_t kProgressiveScanFsm      = 0x801A5390u;

} // namespace boot_title_fsm_addrs

struct BootTitleFsmVerifiedSymbolEntry {
    uint32_t    ppc_va;
    const char* symbol_name;
};

struct BootTitleFsmRegistrationResult {
    size_t registered_count = 0u;
    size_t failed_count     = 0u;
    size_t total_attempted  = 0u;
};

struct BootTitleFsmRuntimeStatus {
    bool                  initialized            = false;
    bool                  progressive_480p       = false;
    bool                  card_dat_bound         = false;
    bool                  title_dat_unpacked     = false;
    bool                  stage1_launch_requested = false;
    uint8_t               selected_menu_item     = 0u; // 0=NEW GAME, 1=LOAD GAME, 2=OPTION
    TitleDifficultyOption selected_difficulty    = TitleDifficultyOption::Adults;
    uint32_t              dispatched_ticks       = 0u;
    uint32_t              prog_scan_ticks        = 0u;
};

class VjLiftGameBootTitleFsm {
public:
    static constexpr uint32_t kPadButtonA     = 0x0100u;
    static constexpr uint32_t kPadButtonB     = 0x0200u;
    static constexpr uint32_t kPadButtonStart = 0x1000u;
    static constexpr uint32_t kPadDpadLeft    = 0x0001u;
    static constexpr uint32_t kPadDpadRight   = 0x0002u;
    static constexpr uint32_t kPadDpadDown    = 0x0004u;
    static constexpr uint32_t kPadDpadUp      = 0x0008u;

    VjLiftGameBootTitleFsm(vj::runtime::Memory& mem, vj::runtime::PPCContext& cpu) noexcept;

    void reset_state(bool include_sweet_mode = true) noexcept;
    void set_card_dat_ready(bool ready) noexcept { card_dat_ready_ = ready; }
    void set_title_dat_ready(bool ready) noexcept { title_dat_ready_ = ready; }
    void set_include_sweet_mode(bool enabled) noexcept { include_sweet_mode_ = enabled; }

    // Registers all 10 verified Boot/ProgScan/Title FSM hooks in `reg`.
    [[nodiscard]] static BootTitleFsmRegistrationResult register_hooks(
        DecompDispatchRegistry& reg,
        bool allow_override = false);

    [[nodiscard]] static const BootTitleFsmVerifiedSymbolEntry* verified_symbols(
        size_t& out_count) noexcept;

    // Direct clean-room state handlers invoked via registry dispatch or tests.
    int32_t on_title_fiber_entry() noexcept;
    int32_t on_title_state_dispatcher() noexcept;
    int32_t on_state0_boot_prog_scan() noexcept;
    int32_t on_state1_title_dat_kickoff() noexcept;
    int32_t on_state2_title_dat_wait() noexcept;
    int32_t on_state3_logo_intro_movie() noexcept;
    int32_t on_state4_title_menu_entrance() noexcept;
    int32_t on_state5_title_menu_interactive() noexcept;
    int32_t on_state6_difficulty_select() noexcept;
    int32_t on_progressive_scan_fsm() noexcept;

    [[nodiscard]] DecodedTitleFsmState snapshot_decoded_state();
    [[nodiscard]] const BootTitleFsmRuntimeStatus& status() const noexcept { return status_; }
    [[nodiscard]] const TitleFsmDecoder& decoder() const noexcept { return decoder_; }

private:
    void observe_current_mem1_state();
    void complete_ppc_return() noexcept;

    vj::runtime::Memory*      mem_ = nullptr;
    vj::runtime::PPCContext*  cpu_ = nullptr;
    TitleFsmDecoder           decoder_{};
    BootTitleFsmRuntimeStatus status_{};
    bool                      card_dat_ready_ = true;
    bool                      title_dat_ready_ = true;
    bool                      include_sweet_mode_ = true;
};

[[nodiscard]] BootTitleFsmRegistrationResult register_boot_title_fsm_hooks(
    DecompDispatchRegistry& reg,
    bool allow_override = false);

} // namespace vj::decompiled

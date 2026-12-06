#include "decompiled/vj_lift_game_boot_title_fsm.hpp"

#include <algorithm>

namespace vj::decompiled {

namespace {

inline VjLiftGameBootTitleFsm* unwrap_fsm(void* user_ctx) noexcept {
    return static_cast<VjLiftGameBootTitleFsm*>(user_ctx);
}

int32_t d_title_fiber_entry(void* ctx, uint32_t, uint32_t) noexcept {
    auto* fsm = unwrap_fsm(ctx);
    return fsm ? fsm->on_title_fiber_entry() : -1;
}

int32_t d_title_state_dispatcher(void* ctx, uint32_t, uint32_t) noexcept {
    auto* fsm = unwrap_fsm(ctx);
    return fsm ? fsm->on_title_state_dispatcher() : -1;
}

int32_t d_state0(void* ctx, uint32_t, uint32_t) noexcept {
    auto* fsm = unwrap_fsm(ctx);
    return fsm ? fsm->on_state0_boot_prog_scan() : -1;
}

int32_t d_state1(void* ctx, uint32_t, uint32_t) noexcept {
    auto* fsm = unwrap_fsm(ctx);
    return fsm ? fsm->on_state1_title_dat_kickoff() : -1;
}

int32_t d_state2(void* ctx, uint32_t, uint32_t) noexcept {
    auto* fsm = unwrap_fsm(ctx);
    return fsm ? fsm->on_state2_title_dat_wait() : -1;
}

int32_t d_state3(void* ctx, uint32_t, uint32_t) noexcept {
    auto* fsm = unwrap_fsm(ctx);
    return fsm ? fsm->on_state3_logo_intro_movie() : -1;
}

int32_t d_state4(void* ctx, uint32_t, uint32_t) noexcept {
    auto* fsm = unwrap_fsm(ctx);
    return fsm ? fsm->on_state4_title_menu_entrance() : -1;
}

int32_t d_state5(void* ctx, uint32_t, uint32_t) noexcept {
    auto* fsm = unwrap_fsm(ctx);
    return fsm ? fsm->on_state5_title_menu_interactive() : -1;
}

int32_t d_state6(void* ctx, uint32_t, uint32_t) noexcept {
    auto* fsm = unwrap_fsm(ctx);
    return fsm ? fsm->on_state6_difficulty_select() : -1;
}

int32_t d_prog_scan(void* ctx, uint32_t, uint32_t) noexcept {
    auto* fsm = unwrap_fsm(ctx);
    return fsm ? fsm->on_progressive_scan_fsm() : -1;
}

struct HookBinding {
    uint32_t         ppc_va;
    const char*      symbol_name;
    LiftedDispatchFn fn;
};

constexpr HookBinding kBindings[] = {
    { boot_title_fsm_addrs::kTitleFiberEntry,         "sub_8019E9F8", &d_title_fiber_entry },
    { boot_title_fsm_addrs::kTitleStateDispatcher,    "sub_8019EA4C", &d_title_state_dispatcher },
    { boot_title_fsm_addrs::kState0BootProgScan,      "sub_8019ED38", &d_state0 },
    { boot_title_fsm_addrs::kState1TitleDatKickoff,   "sub_8019EEA4", &d_state1 },
    { boot_title_fsm_addrs::kState2TitleDatWait,      "sub_8019EF4C", &d_state2 },
    { boot_title_fsm_addrs::kState3LogoIntroMovie,    "sub_8019EFF0", &d_state3 },
    { boot_title_fsm_addrs::kState4TitleMenuEntrance, "sub_8019F2D0", &d_state4 },
    { boot_title_fsm_addrs::kState5TitleMenuInteract, "sub_8019F848", &d_state5 },
    { boot_title_fsm_addrs::kState6DifficultySelect,  "sub_8019FC1C", &d_state6 },
    { boot_title_fsm_addrs::kProgressiveScanFsm,      "sub_801A5390", &d_prog_scan },
};

constexpr BootTitleFsmVerifiedSymbolEntry kVerifiedTable[] = {
    { boot_title_fsm_addrs::kTitleFiberEntry,         "sub_8019E9F8" },
    { boot_title_fsm_addrs::kTitleStateDispatcher,    "sub_8019EA4C" },
    { boot_title_fsm_addrs::kState0BootProgScan,      "sub_8019ED38" },
    { boot_title_fsm_addrs::kState1TitleDatKickoff,   "sub_8019EEA4" },
    { boot_title_fsm_addrs::kState2TitleDatWait,      "sub_8019EF4C" },
    { boot_title_fsm_addrs::kState3LogoIntroMovie,    "sub_8019EFF0" },
    { boot_title_fsm_addrs::kState4TitleMenuEntrance, "sub_8019F2D0" },
    { boot_title_fsm_addrs::kState5TitleMenuInteract, "sub_8019F848" },
    { boot_title_fsm_addrs::kState6DifficultySelect,  "sub_8019FC1C" },
    { boot_title_fsm_addrs::kProgressiveScanFsm,      "sub_801A5390" },
};

} // namespace

VjLiftGameBootTitleFsm::VjLiftGameBootTitleFsm(
    vj::runtime::Memory& mem,
    vj::runtime::PPCContext& cpu) noexcept
    : mem_(&mem), cpu_(&cpu) {}

void VjLiftGameBootTitleFsm::reset_state(bool include_sweet_mode) noexcept {
    decoder_.reset();
    status_ = BootTitleFsmRuntimeStatus{};
    include_sweet_mode_ = include_sweet_mode;
}

BootTitleFsmRegistrationResult VjLiftGameBootTitleFsm::register_hooks(
    DecompDispatchRegistry& reg,
    bool allow_override) {
    BootTitleFsmRegistrationResult res{};
    for (const auto& b : kBindings) {
        ++res.total_attempted;
        const DispatchRegisterStatus st = reg.register_handler(b.ppc_va, b.symbol_name, b.fn, allow_override);
        if (st == DispatchRegisterStatus::Ok) {
            ++res.registered_count;
        } else {
            ++res.failed_count;
        }
    }
    return res;
}

const BootTitleFsmVerifiedSymbolEntry* VjLiftGameBootTitleFsm::verified_symbols(
    size_t& out_count) noexcept {
    out_count = sizeof(kVerifiedTable) / sizeof(kVerifiedTable[0]);
    return kVerifiedTable;
}

void VjLiftGameBootTitleFsm::complete_ppc_return() noexcept {
    if (cpu_) {
        cpu_->pc = cpu_->lr & 0xFFFFFFFCu;
    }
}

void VjLiftGameBootTitleFsm::observe_current_mem1_state() {
    if (!mem_) return;
    const GTitleCtxView title = GTitleCtxView::resolve_from_globals(*mem_);
    const GSysView gsys = GSysView::resolve_from_globals(*mem_);
    RawTitleCtxHeader hdr{};
    if (title.is_valid()) {
        hdr.major_state = title.major_state();
        hdr.sub_state = title.sub_state();
        hdr.prog_scan_state = title.prog_scan_state();
        hdr.prog_scan_cursor = title.prog_scan_cursor();
        hdr.difficulty_cursor_ready = title.difficulty_cursor_or_ready();
        hdr.prog_scan_timer_frames = title.prog_scan_timer_frames();
        hdr.intro_frame_counter = title.intro_frame_counter();
        hdr.title_menu_phase = title.title_menu_phase();
    }
    hdr.difficulty_unlock_flags = gsys.is_valid() ? gsys.difficulty_unlock_flags() : 0u;
    (void)decoder_.observe(hdr, include_sweet_mode_);
}

DecodedTitleFsmState VjLiftGameBootTitleFsm::snapshot_decoded_state() {
    observe_current_mem1_state();
    return decoder_.last_state();
}

int32_t VjLiftGameBootTitleFsm::on_title_fiber_entry() noexcept {
    if (!mem_ || !cpu_) return -1;
    // Bind g_title_ctx global pointer to verified BSS anchor if uninitialized.
    if (mem_->read_u32(abi_anchors::kGTitleCtxPtrAddr) == 0u) {
        mem_->write_u32(abi_anchors::kGTitleCtxPtrAddr, abi_anchors::kGTitleCtxBssAddr);
    }
    GTitleCtxView title = GTitleCtxView::resolve_from_globals(*mem_);
    if (!title.is_valid()) return -2;

    if (!status_.initialized) {
        mem_->zero_range(title.base_vaddr(), GTitleCtxView::kTotalSizeBytes);
        title.set_major_state(0);
        title.set_sub_state(0);
        title.set_prog_scan_state(0u);
        title.set_prog_scan_cursor(0u);
        title.set_title_menu_phase(0);
        status_.initialized = true;
    }

    const int32_t rc = on_title_state_dispatcher();
    complete_ppc_return();
    return rc;
}

int32_t VjLiftGameBootTitleFsm::on_title_state_dispatcher() noexcept {
    if (!mem_ || !cpu_) return -1;
    GTitleCtxView title = GTitleCtxView::resolve_from_globals(*mem_);
    if (!title.is_valid()) return -2;
    ++status_.dispatched_ticks;

    int32_t rc = 0;
    switch (title.major_state()) {
        case 0: rc = on_state0_boot_prog_scan(); break;
        case 1: rc = on_state1_title_dat_kickoff(); break;
        case 2: rc = on_state2_title_dat_wait(); break;
        case 3: rc = on_state3_logo_intro_movie(); break;
        case 4: rc = on_state4_title_menu_entrance(); break;
        case 5: rc = on_state5_title_menu_interactive(); break;
        case 6: rc = on_state6_difficulty_select(); break;
        default: rc = -3; break;
    }
    observe_current_mem1_state();
    complete_ppc_return();
    return rc;
}

int32_t VjLiftGameBootTitleFsm::on_progressive_scan_fsm() noexcept {
    if (!mem_ || !cpu_) return -1;
    GTitleCtxView title = GTitleCtxView::resolve_from_globals(*mem_);
    if (!title.is_valid()) return -2;
    const GcPadStateView pad = GcPadStateView::port0(*mem_);
    const uint32_t trig = pad.is_valid() ? pad.trig() : 0u;
    ++status_.prog_scan_ticks;

    uint8_t ps = title.prog_scan_state();
    uint8_t cursor = title.prog_scan_cursor();
    uint32_t timer = title.prog_scan_timer_frames();

    if (ps == 0u) {
        title.set_prog_scan_state(1u); // PromptVisible
        title.set_prog_scan_cursor(0u); // 0=YES (480p), 1=NO (480i)
        title.set_prog_scan_timer_frames(0u);
    } else if (ps == 1u) {
        if ((trig & kPadDpadLeft) != 0u || (trig & kPadDpadRight) != 0u) {
            cursor = static_cast<uint8_t>(cursor ^ 1u);
            title.set_prog_scan_cursor(cursor);
        }
        ++timer;
        title.set_prog_scan_timer_frames(timer);
        if ((trig & kPadButtonA) != 0u || timer >= 180u) {
            const bool choose_480p = (cursor == 0u);
            status_.progressive_480p = choose_480p;
            title.set_prog_scan_state(choose_480p ? 2u : 3u);
        }
    }
    observe_current_mem1_state();
    complete_ppc_return();
    return 0;
}

int32_t VjLiftGameBootTitleFsm::on_state0_boot_prog_scan() noexcept {
    if (!mem_ || !cpu_) return -1;
    GTitleCtxView title = GTitleCtxView::resolve_from_globals(*mem_);
    if (!title.is_valid()) return -2;

    const int8_t sub = title.sub_state();
    if (sub == 0) {
        // Fast title skip flag in g_sys_flags jumps directly past prog-scan prompt
        const uint32_t gflags = GSysView::read_global_flags(*mem_);
        if ((gflags & abi_anchors::kGSysFastTitleSkip) != 0u) {
            title.set_prog_scan_state(2u);
            status_.progressive_480p = true;
            title.set_sub_state(2);
        } else {
            title.set_sub_state(1);
            (void)on_progressive_scan_fsm();
        }
    } else if (sub == 1) {
        (void)on_progressive_scan_fsm();
        const uint8_t ps = title.prog_scan_state();
        if (ps == 2u || ps == 3u) {
            title.set_sub_state(2);
        }
    } else if (sub == 2) {
        // Enqueue data/card.dat async request handle
        title.set_async_dat_req_handle(0x00000001u);
        title.set_sub_state(3);
    } else {
        if (card_dat_ready_) {
            status_.card_dat_bound = true;
            title.set_async_dat_req_handle(0u);
            title.set_major_state(1);
            title.set_sub_state(0);
        }
    }
    observe_current_mem1_state();
    complete_ppc_return();
    return 0;
}

int32_t VjLiftGameBootTitleFsm::on_state1_title_dat_kickoff() noexcept {
    if (!mem_ || !cpu_) return -1;
    GTitleCtxView title = GTitleCtxView::resolve_from_globals(*mem_);
    if (!title.is_valid()) return -2;
    title.set_async_dat_req_handle(0x00000002u);
    title.set_major_state(2);
    title.set_sub_state(0);
    observe_current_mem1_state();
    complete_ppc_return();
    return 0;
}

int32_t VjLiftGameBootTitleFsm::on_state2_title_dat_wait() noexcept {
    if (!mem_ || !cpu_) return -1;
    GTitleCtxView title = GTitleCtxView::resolve_from_globals(*mem_);
    if (!title.is_valid()) return -2;
    if (title_dat_ready_) {
        status_.title_dat_unpacked = true;
        title.set_async_dat_req_handle(0u);
        title.set_intro_frame_counter(0u);
        title.set_major_state(3);
        title.set_sub_state(0);
    }
    observe_current_mem1_state();
    complete_ppc_return();
    return 0;
}

int32_t VjLiftGameBootTitleFsm::on_state3_logo_intro_movie() noexcept {
    if (!mem_ || !cpu_) return -1;
    GTitleCtxView title = GTitleCtxView::resolve_from_globals(*mem_);
    if (!title.is_valid()) return -2;
    const GcPadStateView pad = GcPadStateView::port0(*mem_);
    const uint32_t trig = pad.is_valid() ? pad.trig() : 0u;

    const uint32_t frames = title.intro_frame_counter() + 1u;
    title.set_intro_frame_counter(frames);
    if (title.sub_state() == 0) {
        title.set_sub_state(1);
    }
    if ((trig & kPadButtonStart) != 0u || (trig & kPadButtonA) != 0u || frames >= 120u) {
        title.set_major_state(4);
        title.set_sub_state(0);
        title.set_title_menu_phase(0);
        title.set_title_transition_param(0.0f);
    }
    observe_current_mem1_state();
    complete_ppc_return();
    return 0;
}

int32_t VjLiftGameBootTitleFsm::on_state4_title_menu_entrance() noexcept {
    if (!mem_ || !cpu_) return -1;
    GTitleCtxView title = GTitleCtxView::resolve_from_globals(*mem_);
    if (!title.is_valid()) return -2;
    const GcPadStateView pad = GcPadStateView::port0(*mem_);
    const uint32_t trig = pad.is_valid() ? pad.trig() : 0u;

    int8_t phase = title.title_menu_phase();
    if ((trig & kPadButtonStart) != 0u) {
        phase = 10; // FastForward
        title.set_title_menu_phase(phase);
        title.set_title_transition_param(1.0f);
        title.set_major_state(5);
        title.set_sub_state(0);
    } else if (phase == 0) {
        title.set_title_menu_phase(1);
        title.set_title_transition_param(0.25f);
    } else if (phase == 1) {
        title.set_title_menu_phase(2);
        title.set_title_transition_param(0.60f);
    } else if (phase == 2) {
        title.set_title_menu_phase(9);
        title.set_title_transition_param(1.0f);
    } else {
        title.set_major_state(5);
        title.set_sub_state(0);
    }
    observe_current_mem1_state();
    complete_ppc_return();
    return 0;
}

int32_t VjLiftGameBootTitleFsm::on_state5_title_menu_interactive() noexcept {
    if (!mem_ || !cpu_) return -1;
    GTitleCtxView title = GTitleCtxView::resolve_from_globals(*mem_);
    if (!title.is_valid()) return -2;
    const GcPadStateView pad = GcPadStateView::port0(*mem_);
    const uint32_t trig = pad.is_valid() ? pad.trig() : 0u;

    if ((trig & kPadDpadDown) != 0u) {
        status_.selected_menu_item = static_cast<uint8_t>((status_.selected_menu_item + 1u) % 3u);
    } else if ((trig & kPadDpadUp) != 0u) {
        status_.selected_menu_item = static_cast<uint8_t>((status_.selected_menu_item + 2u) % 3u);
    }

    if ((trig & kPadButtonA) != 0u && status_.selected_menu_item == 0u) {
        // NEW GAME -> enter Difficulty Select (major_state = 6, sub_state = 0)
        title.set_major_state(6);
        title.set_sub_state(0);
        title.set_difficulty_cursor_or_ready(0u);
    }
    observe_current_mem1_state();
    complete_ppc_return();
    return 0;
}

int32_t VjLiftGameBootTitleFsm::on_state6_difficulty_select() noexcept {
    if (!mem_ || !cpu_) return -1;
    GTitleCtxView title = GTitleCtxView::resolve_from_globals(*mem_);
    if (!title.is_valid()) return -2;
    const GSysView gsys = GSysView::resolve_from_globals(*mem_);
    const uint32_t unlock_flags = gsys.is_valid() ? gsys.difficulty_unlock_flags() : 0u;
    const DifficultyUnlockSummary unlocks =
        TitleFsmDecoder::decode_difficulty_unlocks(unlock_flags, include_sweet_mode_);
    const GcPadStateView pad = GcPadStateView::port0(*mem_);
    const uint32_t trig = pad.is_valid() ? pad.trig() : 0u;

    const size_t option_count = unlocks.selectable_options.empty() ? 1u : unlocks.selectable_options.size();
    uint8_t cursor = title.difficulty_cursor_or_ready();
    if (cursor >= option_count) {
        cursor = static_cast<uint8_t>(option_count - 1u);
    }

    const int8_t sub = title.sub_state();
    if (sub == 0) {
        // Layout setup reflecting g_sys+0xD4 unlock tier (0 / 3 / 7)
        title.set_sub_state(1);
        title.set_difficulty_cursor_or_ready(cursor);
    } else if (sub < 6) {
        if ((trig & kPadDpadDown) != 0u || (trig & kPadDpadRight) != 0u) {
            cursor = static_cast<uint8_t>((cursor + 1u) % option_count);
            title.set_difficulty_cursor_or_ready(cursor);
        } else if ((trig & kPadDpadUp) != 0u || (trig & kPadDpadLeft) != 0u) {
            cursor = static_cast<uint8_t>((cursor + option_count - 1u) % option_count);
            title.set_difficulty_cursor_or_ready(cursor);
        } else if ((trig & kPadButtonB) != 0u) {
            title.set_major_state(5);
            title.set_sub_state(0);
            observe_current_mem1_state();
            complete_ppc_return();
            return 0;
        }
        if ((trig & kPadButtonA) != 0u) {
            if (!unlocks.selectable_options.empty()) {
                status_.selected_difficulty = unlocks.selectable_options[cursor];
            }
            title.set_sub_state(6); // DifficultyConfirmGo -> launch Stage 1
            status_.stage1_launch_requested = true;
        } else {
            title.set_sub_state(3); // Interactive mid-state
        }
    }
    observe_current_mem1_state();
    complete_ppc_return();
    return 0;
}

BootTitleFsmRegistrationResult register_boot_title_fsm_hooks(
    DecompDispatchRegistry& reg,
    bool allow_override) {
    return VjLiftGameBootTitleFsm::register_hooks(reg, allow_override);
}

} // namespace vj::decompiled

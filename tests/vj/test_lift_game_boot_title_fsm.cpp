#include "decompiled/vj_lift_game_boot_title_fsm.hpp"

#include <cstdio>
#include <cstdlib>

namespace {

int g_assertions = 0;

void check(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expr);
        std::exit(1);
    }
}

#define CHECK(x) check((x), #x, __LINE__)

} // namespace

int main() {
    using namespace vj::decompiled;
    using namespace vj::runtime;

    DecompDispatchRegistry reg(0x80003100u, 0x801F6760u);
    size_t sym_count = 0u;
    const auto* syms = VjLiftGameBootTitleFsm::verified_symbols(sym_count);
    CHECK(sym_count == 10u);

    for (size_t i = 0u; i < sym_count; ++i) {
        CHECK(reg.register_known_entry_point(syms[i].ppc_va, syms[i].symbol_name));
    }

    // Reject non-entry mid-function hook
    CHECK(reg.register_handler(
              boot_title_fsm_addrs::kTitleFiberEntry + 4u,
              "invalid_mid_hook",
              [](void*, uint32_t, uint32_t) -> int32_t { return 0; }) ==
          DispatchRegisterStatus::NonEntryHookRejected);

    const auto reg_res = register_boot_title_fsm_hooks(reg);
    CHECK(reg_res.total_attempted == 10u);
    CHECK(reg_res.registered_count == 10u);
    CHECK(reg_res.failed_count == 0u);

    Memory mem;
    PPCContext cpu{};
    cpu.reset(0x80003100u);
    cpu.lr = 0x80003300u;

    // Place g_sys instance in MEM1 and enable V-Rated + Ultra V-Rated bits (0x03) at g_sys+0xD4
    const uint32_t gsys_va = 0x80400000u;
    CHECK(mem.write_u32(abi_anchors::kGSysPtrAddr, gsys_va));
    GSysView gsys = GSysView::resolve_from_globals(mem);
    CHECK(gsys.is_valid());
    CHECK(gsys.set_difficulty_unlock_flags(0x03u));
    CHECK(gsys.v_rated_unlocked() && gsys.ultra_v_rated_unlocked());

    VjLiftGameBootTitleFsm fsm(mem, cpu);
    GcPadStateView pad = GcPadStateView::port0(mem);
    int32_t rc = -999;

    // Step 1: Boot -> ProgScan prompt appears (state 0, sub 1, prog 1)
    CHECK(reg.dispatch(boot_title_fsm_addrs::kTitleFiberEntry, &fsm, 0u, 0u, rc) && rc == 0);
    auto st = fsm.snapshot_decoded_state();
    CHECK(st.major_stage == TitleMajorStage::BootProgScan);
    CHECK(st.sub_state == 1);
    CHECK(st.prog_scan == ProgScanPromptState::PromptVisible);
    CHECK(st.unlocks.layout_tier == 7u);
    CHECK(st.unlocks.selectable_options.size() == 5u);

    // Step 2: Confirm 480p with PAD A
    CHECK(pad.update_from_held(VjLiftGameBootTitleFsm::kPadButtonA));
    CHECK(reg.dispatch(boot_title_fsm_addrs::kTitleStateDispatcher, &fsm, 0u, 0u, rc) && rc == 0);
    CHECK(pad.update_from_held(0u));
    CHECK(fsm.status().progressive_480p);

    // Step 3: Enqueue & bind card.dat -> advances to state 1
    CHECK(reg.dispatch(boot_title_fsm_addrs::kTitleStateDispatcher, &fsm, 0u, 0u, rc) && rc == 0);
    CHECK(reg.dispatch(boot_title_fsm_addrs::kTitleStateDispatcher, &fsm, 0u, 0u, rc) && rc == 0);
    CHECK(fsm.status().card_dat_bound);
    st = fsm.snapshot_decoded_state();
    CHECK(st.major_stage == TitleMajorStage::TitleDatKickoff);

    // Step 4: State 1 (TitleDatKickoff) -> State 2 (TitleDatWait) -> State 3 (LogoAndIntroMovie)
    CHECK(reg.dispatch(boot_title_fsm_addrs::kTitleStateDispatcher, &fsm, 0u, 0u, rc) && rc == 0);
    CHECK(fsm.snapshot_decoded_state().major_stage == TitleMajorStage::TitleDatWait);
    CHECK(reg.dispatch(boot_title_fsm_addrs::kTitleStateDispatcher, &fsm, 0u, 0u, rc) && rc == 0);
    CHECK(fsm.status().title_dat_unpacked);
    CHECK(fsm.snapshot_decoded_state().major_stage == TitleMajorStage::LogoAndIntroMovie);

    // Step 5: Skip intro movie with START -> State 4 (TitleMenuEntrance)
    CHECK(pad.update_from_held(VjLiftGameBootTitleFsm::kPadButtonStart));
    CHECK(reg.dispatch(boot_title_fsm_addrs::kTitleStateDispatcher, &fsm, 0u, 0u, rc) && rc == 0);
    CHECK(pad.update_from_held(0u));
    CHECK(fsm.snapshot_decoded_state().major_stage == TitleMajorStage::TitleMenuEntrance);

    // Step 6: Fast-forward title entrance with START -> State 5 (TitleMenuInteractive)
    CHECK(pad.update_from_held(VjLiftGameBootTitleFsm::kPadButtonStart));
    CHECK(reg.dispatch(boot_title_fsm_addrs::kTitleStateDispatcher, &fsm, 0u, 0u, rc) && rc == 0);
    CHECK(pad.update_from_held(0u));
    st = fsm.snapshot_decoded_state();
    CHECK(st.major_stage == TitleMajorStage::TitleMenuInteractive);
    CHECK(st.accepting_menu_input);

    // Step 7: Select NEW GAME with PAD A -> State 6 (DifficultySelect)
    CHECK(pad.update_from_held(VjLiftGameBootTitleFsm::kPadButtonA));
    CHECK(reg.dispatch(boot_title_fsm_addrs::kTitleStateDispatcher, &fsm, 0u, 0u, rc) && rc == 0);
    CHECK(pad.update_from_held(0u));
    CHECK(fsm.snapshot_decoded_state().major_stage == TitleMajorStage::DifficultySelect);

    // Step 8: Layout setup (sub 0 -> 1), move cursor 4 times to Ultra V-Rated, confirm with PAD A
    CHECK(reg.dispatch(boot_title_fsm_addrs::kTitleStateDispatcher, &fsm, 0u, 0u, rc) && rc == 0);
    for (int i = 0; i < 4; ++i) {
        CHECK(pad.update_from_held(VjLiftGameBootTitleFsm::kPadDpadDown));
        CHECK(reg.dispatch(boot_title_fsm_addrs::kTitleStateDispatcher, &fsm, 0u, 0u, rc) && rc == 0);
        CHECK(pad.update_from_held(0u));
    }
    CHECK(pad.update_from_held(VjLiftGameBootTitleFsm::kPadButtonA));
    CHECK(reg.dispatch(boot_title_fsm_addrs::kTitleStateDispatcher, &fsm, 0u, 0u, rc) && rc == 0);
    CHECK(pad.update_from_held(0u));

    st = fsm.snapshot_decoded_state();
    CHECK(st.major_stage == TitleMajorStage::DifficultySelect);
    CHECK(st.difficulty_launching);
    CHECK(fsm.status().stage1_launch_requested);
    CHECK(fsm.status().selected_difficulty == TitleDifficultyOption::UltraVRated);
    CHECK(fsm.decoder().transitions().size() >= 6u);

    std::printf("test_lift_game_boot_title_fsm PASSED (%d assertions, %u ticks)\n",
                g_assertions,
                fsm.status().dispatched_ticks);
    return 0;
}

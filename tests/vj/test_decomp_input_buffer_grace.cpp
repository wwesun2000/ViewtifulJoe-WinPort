#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "decompiled/vj_decomp_input_buffer_grace.hpp"

namespace {

int g_failed = 0;
int g_passed = 0;

void check_true(bool cond, const char* expr, int line) {
    if (!cond) {
        std::fprintf(stderr, "FAIL [line %d]: %s\n", line, expr);
        ++g_failed;
    } else {
        ++g_passed;
    }
}

#define CHECK(expr) check_true(static_cast<bool>(expr), #expr, __LINE__)

} // namespace

int main() {
    using namespace vj::decompiled;
    using vj::runtime::SiPadCtrlEdgeState;

    // 1. Basic reset & initial state checks
    VjDecompInputBufferGrace solver;
    auto snap0 = solver.snapshot();
    CHECK(snap0.current_frame == 0ull);
    CHECK(snap0.buffered_pending_count == 0u);
    CHECK(!snap0.dodge_grace_active);
    CHECK(!snap0.counter_grace_active);
    CHECK(snap0.mash.acceleration_tier == 0u);
    CHECK(std::fabs(snap0.mash.flurry_speed_scale - 1.0f) < 1e-5f);

    // 2. Buffered cancel consumption within 10-frame circular window
    PlayerMoveStateSnapshot move_locked{};
    move_locked.active_move = PlayerMoveKind::Punch1;
    move_locked.in_cancel_window = false;

    PlayerMoveVfxContext vfx_normal{};
    PlayerMoveUnlockRanks unlocks{};
    unlocks.red_hot_one_hundred_rank = 1u;
    unlocks.air_joe_rank = 1u;
    unlocks.ukemi_rank = 1u;
    unlocks.viewtiful_forever_rank = 1u;

    SiPadCtrlEdgeState punch_edge{};
    punch_edge.held = kInputBufBitPunch;
    punch_edge.trig = kInputBufBitPunch;
    solver.push_frame_edges(punch_edge); // Frame 1

    CHECK(solver.pending_count() == 1u);
    auto early_try = solver.try_consume_cancel(move_locked, vfx_normal, unlocks);
    CHECK(!early_try.consumed);
    CHECK(solver.pending_count() == 1u);

    // Advance 4 idle frames -> still within 10-frame window (age = 4)
    for (int i = 0; i < 4; ++i) {
        solver.push_frame_masks(0u, 0u);
    }
    PlayerMoveStateSnapshot move_cancel_open = move_locked;
    move_cancel_open.in_cancel_window = true;

    auto consumed = solver.try_consume_cancel(move_cancel_open, vfx_normal, unlocks);
    CHECK(consumed.consumed);
    CHECK(consumed.command == InputBufCommand::Punch);
    CHECK(consumed.resolved_move == PlayerMoveKind::Punch2);
    CHECK(consumed.input_age_frames == 4u);
    CHECK(solver.pending_count() == 0u);

    // Second consume on same frame must return false (single-use consumption)
    auto double_try = solver.try_consume_cancel(move_cancel_open, vfx_normal, unlocks);
    CHECK(!double_try.consumed);

    // 3. VFX-contextual cancel resolution (Slow+Zoom Punch -> Red Hot One Hundred)
    solver.push_frame_masks(kInputBufBitSlow | kInputBufBitZoom | kInputBufBitPunch, kInputBufBitPunch);
    PlayerMoveVfxContext vfx_slow_zoom{};
    vfx_slow_zoom.slow_active = true;
    vfx_slow_zoom.zoom_active = true;
    auto rhh = solver.try_consume_cancel(move_cancel_open, vfx_slow_zoom, unlocks);
    CHECK(rhh.consumed);
    CHECK(rhh.resolved_move == PlayerMoveKind::RedHotOneHundred);

    // Airborne Punch -> AirJoe
    solver.push_frame_masks(kInputBufBitPunch, kInputBufBitPunch);
    PlayerMoveVfxContext vfx_air{};
    vfx_air.airborne = true;
    auto air_joe = solver.try_consume_cancel(move_cancel_open, vfx_air, unlocks);
    CHECK(air_joe.consumed);
    CHECK(air_joe.resolved_move == PlayerMoveKind::AirJoe);

    // VFX Cancel edge under Zoom+Slow -> ViewtifulForever
    solver.push_frame_masks(kInputBufBitSlow | kInputBufBitZoom, kInputBufBitZoom);
    auto vf_cancel = solver.try_consume_cancel(move_cancel_open, vfx_slow_zoom, unlocks);
    CHECK(vf_cancel.consumed);
    CHECK(vf_cancel.command == InputBufCommand::VfxCancel);
    CHECK(vf_cancel.resolved_move == PlayerMoveKind::ViewtifulForever);

    // 4. Expired window pruning (> 10 frames old)
    solver.reset();
    solver.push_frame_masks(kInputBufBitKick, kInputBufBitKick); // Frame 1
    CHECK(solver.pending_count() == 1u);
    for (int i = 0; i < 9; ++i) {
        solver.push_frame_masks(0u, 0u); // Frames 2..10 (age 9 still valid)
    }
    CHECK(solver.pending_count() == 1u);
    solver.push_frame_masks(0u, 0u); // Frame 11 (age 10 -> expired & pruned)
    CHECK(solver.pending_count() == 0u);
    CHECK(solver.snapshot().total_inputs_expired == 1ull);
    auto expired_try = solver.try_consume_command(InputBufCommand::Kick);
    CHECK(!expired_try.consumed);

    // 5. Red Hot One Hundred mash cadence counter & threshold acceleration
    solver.reset();
    for (int i = 0; i < 3; ++i) {
        solver.push_frame_masks(kInputBufBitPunch, kInputBufBitPunch);
        solver.push_frame_masks(0u, 0u);
    }
    auto mash_low = solver.evaluate_mash_status();
    CHECK(mash_low.recent_press_count == 3u);
    CHECK(mash_low.acceleration_tier == 0u);
    CHECK(!mash_low.threshold_reached);

    // Push 1 more press -> reaches tier 1 (4 presses in 30-frame window)
    solver.push_frame_masks(kInputBufBitPunch, kInputBufBitPunch);
    auto mash_t1 = solver.evaluate_mash_status();
    CHECK(mash_t1.recent_press_count == 4u);
    CHECK(mash_t1.acceleration_tier == 1u);
    CHECK(mash_t1.threshold_reached);
    CHECK(std::fabs(mash_t1.flurry_speed_scale - 1.5f) < 1e-5f);
    CHECK(mash_t1.bonus_flurry_hits == 3u);

    // Push 3 more rapid presses -> reaches tier 2 (7 presses -> Red Hot overdrive)
    solver.push_frame_masks(kInputBufBitKick, kInputBufBitKick);
    solver.push_frame_masks(kInputBufBitPunch, kInputBufBitPunch);
    solver.push_frame_masks(kInputBufBitKick, kInputBufBitKick);
    auto mash_t2 = solver.evaluate_mash_status();
    CHECK(mash_t2.recent_press_count == 7u);
    CHECK(mash_t2.acceleration_tier == 2u);
    CHECK(std::fabs(mash_t2.flurry_speed_scale - 2.0f) < 1e-5f);
    CHECK(mash_t2.bonus_flurry_hits == 6u);
    CHECK(mash_t2.presses_per_second > 13.0f);

    // Stop mashing for 31 frames -> mash window decays back to 0
    for (int i = 0; i < 31; ++i) {
        solver.push_frame_masks(0u, 0u);
    }
    auto mash_decayed = solver.evaluate_mash_status();
    CHECK(mash_decayed.recent_press_count == 0u);
    CHECK(mash_decayed.acceleration_tier == 0u);
    CHECK(!mash_decayed.threshold_reached);

    // 6. Slow-dodge counter grace windows & expiration
    solver.reset();
    solver.open_dodge_grace(false); // Normal: 8 frames
    CHECK(solver.snapshot().dodge_grace_active);
    CHECK(solver.snapshot().dodge_grace_frames_left == 8u);

    // Normal dodge counter opens 18-frame counter grace
    solver.push_frame_masks(kInputBufBitDodgeHigh, kInputBufBitDodgeHigh);
    CHECK(solver.try_trigger_dodge_counter(false));
    CHECK(!solver.snapshot().dodge_grace_active);
    CHECK(solver.snapshot().counter_grace_active);
    CHECK(solver.snapshot().counter_grace_frames_left == 18u);
    CHECK(solver.consume_counter_grace());
    CHECK(!solver.snapshot().counter_grace_active);

    // Slow dodge counter doubles both dodge grace (16) and counter grace (36)
    solver.open_dodge_grace(true);
    CHECK(solver.snapshot().dodge_grace_frames_left == 16u);
    solver.push_frame_masks(kInputBufBitSlow | kInputBufBitDodgeLow, kInputBufBitDodgeLow);
    CHECK(solver.try_trigger_dodge_counter(true));
    CHECK(solver.snapshot().counter_grace_frames_left == 36u);

    // Expire Slow counter grace completely after 36 idle frames
    for (int i = 0; i < 36; ++i) {
        solver.push_frame_masks(0u, 0u);
    }
    CHECK(!solver.snapshot().counter_grace_active);
    CHECK(!solver.consume_counter_grace());

    std::printf("test_decomp_input_buffer_grace: %d passed, %d failed\n", g_passed, g_failed);
    return (g_failed == 0) ? EXIT_SUCCESS : EXIT_FAILURE;
}

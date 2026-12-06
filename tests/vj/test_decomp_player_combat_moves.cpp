#include "vj_decomp_player_combat_moves.hpp"

#include <cstdint>
#include <iostream>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check_true(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_EXPECT(expr) check_true(static_cast<bool>(expr), #expr, __LINE__)

void test_shop_unlock_gating_and_ukemi_iframes() {
    vj::decompiled::VjDecompPlayerCombatMoves moves;
    vj::decompiled::PlayerMoveVfxContext vfx{};

    // Initially V-Watch shop moves are locked
    VJ_EXPECT(!moves.is_move_unlocked(vj::decompiled::PlayerMoveKind::Sliding));
    VJ_EXPECT(!moves.is_move_unlocked(vj::decompiled::PlayerMoveKind::RedHotOneHundred));
    VJ_EXPECT(!moves.is_move_unlocked(vj::decompiled::PlayerMoveKind::ViewtifulForever));
    VJ_EXPECT(!moves.request_move(vj::decompiled::PlayerMoveKind::Sliding, vfx));

    // Unlock all V-Watch moves
    vj::decompiled::PlayerMoveUnlockRanks ranks{};
    ranks.sliding_rank             = 1u;
    ranks.ukemi_rank               = 1u;
    ranks.air_joe_rank             = 1u;
    ranks.red_hot_one_hundred_rank = 1u;
    ranks.voomerang_rank           = 1u;
    ranks.shocking_pink_rank       = 1u;
    ranks.viewtiful_forever_rank   = 1u;
    ranks.mach_speed_level         = 2u;
    moves.set_unlock_ranks(ranks);

    VJ_EXPECT(moves.is_move_unlocked(vj::decompiled::PlayerMoveKind::Sliding));
    VJ_EXPECT(moves.is_move_unlocked(vj::decompiled::PlayerMoveKind::RedHotOneHundred));
    VJ_EXPECT(moves.is_move_unlocked(vj::decompiled::PlayerMoveKind::ViewtifulForever));

    // Ukemi requires knockback state and grants 16 frames of invulnerability
    VJ_EXPECT(!moves.request_move(vj::decompiled::PlayerMoveKind::Ukemi, vfx));
    vfx.in_knockback = true;
    VJ_EXPECT(moves.request_move(vj::decompiled::PlayerMoveKind::Ukemi, vfx));
    VJ_EXPECT(moves.snapshot().iframes_remaining == 16u);
    moves.step_frame(false);
    VJ_EXPECT(moves.snapshot().iframes_remaining == 15u);
}

void test_combo_cancel_chains_and_air_joe() {
    vj::decompiled::VjDecompPlayerCombatMoves moves;
    vj::decompiled::PlayerMoveUnlockRanks ranks{1u, 1u, 1u, 1u, 1u, 1u, 1u, 1u};
    moves.set_unlock_ranks(ranks);

    vj::decompiled::PlayerMoveVfxContext ground{};
    VJ_EXPECT(moves.request_move(vj::decompiled::PlayerMoveKind::Punch1, ground));
    // Cannot cancel before cancel_open_frame (5)
    VJ_EXPECT(!moves.request_move(vj::decompiled::PlayerMoveKind::Punch2, ground));

    for (int i = 0; i < 5; ++i) {
        moves.step_frame(true);
    }
    VJ_EXPECT(moves.snapshot().in_cancel_window);
    VJ_EXPECT(moves.request_move(vj::decompiled::PlayerMoveKind::Punch2, ground));
    VJ_EXPECT(moves.snapshot().combo_chain_len == 2u);

    for (int i = 0; i < 6; ++i) {
        moves.step_frame(true);
    }
    VJ_EXPECT(moves.request_move(vj::decompiled::PlayerMoveKind::Punch3, ground));
    VJ_EXPECT(moves.snapshot().combo_chain_len == 3u);

    // Reset and test Sliding -> Air Joe (airborne) -> Double Jump limit
    moves.reset();
    VJ_EXPECT(moves.request_move(vj::decompiled::PlayerMoveKind::Sliding, ground));
    for (int i = 0; i < 7; ++i) {
        moves.step_frame(true);
    }
    vj::decompiled::PlayerMoveVfxContext air{};
    air.airborne = true;
    VJ_EXPECT(moves.request_move(vj::decompiled::PlayerMoveKind::DoubleJump, air));
    VJ_EXPECT(!moves.snapshot().air_jump_available);
    moves.step_frame(false);
    moves.step_frame(false);
    VJ_EXPECT(!moves.request_move(vj::decompiled::PlayerMoveKind::DoubleJump, air)); // spent until grounded
    VJ_EXPECT(moves.request_move(vj::decompiled::PlayerMoveKind::AirJoe, air));
    VJ_EXPECT(moves.snapshot().active_move == vj::decompiled::PlayerMoveKind::AirJoe);
}

void test_red_hot_one_hundred_and_viewtiful_forever_multipliers() {
    vj::decompiled::VjDecompPlayerCombatMoves moves;
    vj::decompiled::PlayerMoveUnlockRanks ranks{1u, 1u, 1u, 1u, 1u, 1u, 1u, 2u};
    moves.set_unlock_ranks(ranks);

    // Red Hot One Hundred requires Zoom or Mach Speed
    vj::decompiled::PlayerMoveVfxContext plain{};
    VJ_EXPECT(!moves.request_move(vj::decompiled::PlayerMoveKind::RedHotOneHundred, plain));

    vj::decompiled::PlayerMoveVfxContext zoom_slow{};
    zoom_slow.zoom_active = true;
    zoom_slow.slow_active = true;
    VJ_EXPECT(moves.request_move(vj::decompiled::PlayerMoveKind::RedHotOneHundred, zoom_slow));
    const int32_t rhh_dmg = moves.snapshot().last_move_damage;
    VJ_EXPECT(rhh_dmg == 144); // 6 * 12 hits * 2.0 (Slow+Zoom) = 144

    // Shocking Pink Slow+Zoom explosion damage > plain Shocking Pink
    const int32_t sp_plain = moves.compute_move_damage(vj::decompiled::PlayerMoveKind::ShockingPink, plain);
    const int32_t sp_sz    = moves.compute_move_damage(vj::decompiled::PlayerMoveKind::ShockingPink, zoom_slow);
    VJ_EXPECT(sp_sz == sp_plain * 2);

    // Viewtiful Forever requires Slow + Zoom and scales across locked targets with 24 i-frames
    moves.reset();
    vj::decompiled::PlayerMoveVfxContext vf_ctx{};
    vf_ctx.slow_active    = true;
    vf_ctx.zoom_active    = false;
    vf_ctx.locked_targets = 4u;
    VJ_EXPECT(!moves.request_move(vj::decompiled::PlayerMoveKind::ViewtifulForever, vf_ctx));

    vf_ctx.zoom_active = true;
    VJ_EXPECT(moves.request_move(vj::decompiled::PlayerMoveKind::ViewtifulForever, vf_ctx));
    VJ_EXPECT(moves.snapshot().locked_targets == 4u);
    VJ_EXPECT(moves.snapshot().iframes_remaining == 24u);
    VJ_EXPECT(moves.snapshot().last_move_damage == 440); // 55 * 4 targets * 2.0 = 440
}

} // namespace

int main() {
    test_shop_unlock_gating_and_ukemi_iframes();
    test_combo_cancel_chains_and_air_joe();
    test_red_hot_one_hundred_and_viewtiful_forever_multipliers();

    std::cout << "test_decomp_player_combat_moves: " << g_assertions << " assertions, "
              << g_failures << " failures.\n";
    return (g_failures == 0) ? 0 : 1;
}

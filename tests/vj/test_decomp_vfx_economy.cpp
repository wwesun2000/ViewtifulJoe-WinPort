#include "vj_decomp_vfx_economy.hpp"

#include <cmath>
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

void test_drain_arithmetic_and_burnout_recovery() {
    vj::decompiled::VjDecompVfxEconomy econ;
    econ.reset();

    vj::decompiled::VfxEconPowerFlags slow{true, false, false};
    vj::decompiled::VfxEconPowerFlags slow_zoom{true, false, true};
    vj::decompiled::VfxEconPowerFlags none{false, false, false};

    // Single Slow drains 14/s; Slow+Zoom stacks with 1.25x penalty: (14 + 10) * 1.25 = 30/s
    VJ_EXPECT(std::fabs(econ.compute_drain_rate(slow) - 14.0f) < 1e-4f);
    VJ_EXPECT(std::fabs(econ.compute_drain_rate(slow_zoom) - 30.0f) < 1e-4f);

    // Drain for 2.0s under Slow+Zoom -> 100 - 60 = 40
    auto snap = econ.step_seconds(2.0f, slow_zoom);
    VJ_EXPECT(std::fabs(snap.gauge - 40.0f) < 1e-4f);
    VJ_EXPECT(snap.henshin_active && !snap.burnout_active);

    // Drain another 2.0s -> hits 0 -> Burnout & forced demorph to human Joe
    snap = econ.step_seconds(2.0f, slow_zoom);
    VJ_EXPECT(std::fabs(snap.gauge - 0.0f) < 1e-4f);
    VJ_EXPECT(snap.burnout_active);
    VJ_EXPECT(!snap.henshin_active);
    VJ_EXPECT(snap.burnout_count == 1u);

    // Cannot drain while in Burnout; recharges at slower 11/s
    VJ_EXPECT(std::fabs(econ.compute_drain_rate(slow) - 0.0f) < 1e-4f);
    snap = econ.step_seconds(4.0f, none); // 44.0 (< 50.0 recovery threshold)
    VJ_EXPECT(std::fabs(snap.gauge - 44.0f) < 1e-4f);
    VJ_EXPECT(snap.burnout_active && !snap.henshin_active);

    // Step 1.0s -> 55.0 (>= 50.0) -> clears Burnout and re-enables Henshin
    snap = econ.step_seconds(1.0f, none);
    VJ_EXPECT(std::fabs(snap.gauge - 55.0f) < 1e-4f);
    VJ_EXPECT(!snap.burnout_active && snap.henshin_active);
}

void test_v_film_refill_capping_and_stylish_multipliers() {
    vj::decompiled::VjDecompVfxEconomy econ;
    econ.reset();

    // Drain to 30, then collect 5 V-Films (5 * 25 = 125) -> caps cleanly at max_gauge (100)
    vj::decompiled::VfxEconPowerFlags sz{true, false, true};
    econ.step_seconds(2.5f, sz); // 100 - 75 = 25
    econ.collect_v_film(5u);
    VJ_EXPECT(std::fabs(econ.snapshot().gauge - 100.0f) < 1e-4f);

    // Rank progression: GOOD! (2x) -> COOL! (4x) -> AWESOME! (8x) -> VIEWTIFUL! (16x)
    VJ_EXPECT(vj::decompiled::VjDecompVfxEconomy::label_for_rank(vj::decompiled::VfxEconStylishRank::Good) == "GOOD!");
    VJ_EXPECT(vj::decompiled::VjDecompVfxEconomy::label_for_rank(vj::decompiled::VfxEconStylishRank::Cool) == "COOL!");
    VJ_EXPECT(vj::decompiled::VjDecompVfxEconomy::label_for_rank(vj::decompiled::VfxEconStylishRank::Awesome) == "AWESOME!");
    VJ_EXPECT(vj::decompiled::VjDecompVfxEconomy::label_for_rank(vj::decompiled::VfxEconStylishRank::Viewtiful) == "VIEWTIFUL!");

    // 2 hits -> GOOD! (2x)
    econ.register_combo_hit(10u, false);
    econ.register_combo_hit(10u, false);
    auto p1 = econ.cash_out_combo();
    VJ_EXPECT(p1.rank == vj::decompiled::VfxEconStylishRank::Good);
    VJ_EXPECT(p1.multiplier == 2u);
    VJ_EXPECT(p1.v_points_earned == 40u);

    // 4 hits -> COOL! (4x)
    for (int i = 0; i < 4; ++i) econ.register_combo_hit(10u, false);
    auto p2 = econ.cash_out_combo();
    VJ_EXPECT(p2.rank == vj::decompiled::VfxEconStylishRank::Cool);
    VJ_EXPECT(p2.multiplier == 4u);
    VJ_EXPECT(p2.v_points_earned == 160u);

    // 7 hits -> AWESOME! (8x)
    for (int i = 0; i < 7; ++i) econ.register_combo_hit(10u, false);
    auto p3 = econ.cash_out_combo();
    VJ_EXPECT(p3.rank == vj::decompiled::VfxEconStylishRank::Awesome);
    VJ_EXPECT(p3.multiplier == 8u);
    VJ_EXPECT(p3.v_points_earned == 560u);

    // 12 VFX-enhanced hits (20 pts each = 240 base) -> VIEWTIFUL! (16x) = 3840 V-Points
    for (int i = 0; i < 12; ++i) econ.register_combo_hit(10u, true);
    auto p4 = econ.cash_out_combo();
    VJ_EXPECT(p4.rank == vj::decompiled::VfxEconStylishRank::Viewtiful);
    VJ_EXPECT(p4.multiplier == 16u);
    VJ_EXPECT(p4.v_points_earned == 3840u);
    VJ_EXPECT(econ.snapshot().total_v_points == 4600ull);
}

} // namespace

int main() {
    test_drain_arithmetic_and_burnout_recovery();
    test_v_film_refill_capping_and_stylish_multipliers();

    std::cout << "test_decomp_vfx_economy: " << g_assertions << " assertions, "
              << g_failures << " failures.\n";
    return (g_failures == 0) ? 0 : 1;
}

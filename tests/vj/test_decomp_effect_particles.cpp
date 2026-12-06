#include "vj_decomp_effect_particles.hpp"

#include <cassert>
#include <cmath>
#include <iostream>

using namespace vj::decompiled;

namespace {

bool approx_eq(float a, float b, float eps = 1e-3f) noexcept {
    return std::fabs(a - b) <= eps;
}

void test_pool_capacity_ring_wrap_and_expiry() {
    ComicParticlePool pool(4u);
    assert(pool.capacity() == 4u);
    assert(pool.active_count() == 0u);

    // Spawn 6 particles into capacity-4 pool -> 2 deterministic ring-buffer overwrites
    for (uint32_t i = 0u; i < 6u; ++i) {
        ComicParticleSpawnDesc d{};
        d.kind = static_cast<ComicEffectKind>(i % 5u);
        d.virtual_x = 100.0f + static_cast<float>(i) * 40.0f;
        d.virtual_y = 240.0f;
        d.lifetime_sec = 0.50f;
        const uint32_t seq = pool.spawn(d);
        assert(seq == i + 1u);
    }
    assert(pool.active_count() == 4u);
    assert(pool.total_spawned() == 6u);
    assert(pool.wrap_overwrite_count() == 2u);

    // Advance 0.25s -> still 4 active
    pool.step(0.25f);
    assert(pool.active_count() == 4u);

    // Advance another 0.30s -> all expired
    pool.step(0.30f);
    assert(pool.active_count() == 0u);

    // Henshin burst helper spawns center + 6 rays = 7 (into larger pool)
    ComicParticlePool big_pool(32u);
    const uint32_t spawned = big_pool.spawn_henshin_burst(320.0f, 240.0f, 6u);
    assert(spawned == 7u);
    assert(big_pool.active_count() == 7u);
}

void test_lifetime_curves_for_all_5_kinds() {
    const ComicEffectKind kinds[5] = {
        ComicEffectKind::HenshinBurst,
        ComicEffectKind::ZoomSpotlight,
        ComicEffectKind::MachAfterimage,
        ComicEffectKind::ImpactStarburst,
        ComicEffectKind::HalftoneDots
    };

    for (const auto kind : kinds) {
        assert(!comic_effect_kind_to_string(kind).empty());
        const auto s0 = evaluate_lifetime_curve(kind, 0.0f);
        const auto smid = evaluate_lifetime_curve(kind, 0.5f);
        const auto s1 = evaluate_lifetime_curve(kind, 1.0f);
        assert(s0.scale_multiplier > 0.0f);
        assert(smid.alpha > 0.0f && smid.alpha <= 1.0f);
        assert(s1.alpha <= 1e-4f);
    }
}

void test_aspect_safe_ndc_bounds_and_hd_scaling() {
    ComicParticlePool pool(8u);

    // Center particle at (320, 240) must project to NDC (0, 0) on 4:3, 16:9, and 21:9
    ComicParticleSpawnDesc center{};
    center.kind = ComicEffectKind::ZoomSpotlight;
    center.virtual_x = 320.0f;
    center.virtual_y = 240.0f;
    center.base_radius_px = 30.0f;
    center.lifetime_sec = 1.0f;
    (void)pool.spawn(center);

    // Extreme off-screen particle must be clamped inside [-1, +1] NDC bounds
    ComicParticleSpawnDesc edge{};
    edge.kind = ComicEffectKind::ImpactStarburst;
    edge.virtual_x = -500.0f;
    edge.virtual_y = 900.0f;
    edge.base_radius_px = 40.0f;
    edge.lifetime_sec = 1.0f;
    (void)pool.spawn(edge);

    pool.step(0.25f);

    const float aspects[3] = {4.0f / 3.0f, 16.0f / 9.0f, 21.0f / 9.0f};
    std::vector<ProjectedParticleNdc> quads;
    for (float aspect : aspects) {
        pool.build_projected_quads(aspect, quads, 2.0f);
        assert(quads.size() == 2u);

        // Center quad stays centered at (0, 0) and preserves aspect ratio (half_h / half_w == aspect)
        assert(approx_eq(quads[0].ndc_center_x, 0.0f));
        assert(approx_eq(quads[0].ndc_center_y, 0.0f));
        assert(!quads[0].clamped_to_viewport);
        assert(approx_eq(quads[0].ndc_half_h / quads[0].ndc_half_w, aspect, 1e-2f));

        // Edge quad is clamped strictly within [-1, +1] including its half-extents
        assert(quads[1].clamped_to_viewport);
        assert(quads[1].ndc_center_x - quads[1].ndc_half_w >= -1.001f);
        assert(quads[1].ndc_center_x + quads[1].ndc_half_w <= 1.001f);
        assert(quads[1].ndc_center_y - quads[1].ndc_half_h >= -1.001f);
        assert(quads[1].ndc_center_y + quads[1].ndc_half_h <= 1.001f);
    }
}

} // namespace

int main() {
    test_pool_capacity_ring_wrap_and_expiry();
    test_lifetime_curves_for_all_5_kinds();
    test_aspect_safe_ndc_bounds_and_hd_scaling();
    std::cout << "test_decomp_effect_particles PASSED (3/3 suites)\n";
    return 0;
}

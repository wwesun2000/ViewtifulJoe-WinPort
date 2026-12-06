#include "../../src/decompiled/vj_decomp_anim_state_blender.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check((expr), #expr)

} // namespace

int main() {
    using namespace vj::decompiled;

    VjDecompAnimStateBlender blender;

    // 1. Normal speed hit-window precision & crossfade clamping
    AnimBlendClip idle{1u, 20.0f, 0.0f, 0.0f, true};
    AnimBlendClip punch{2u, 10.0f, 3.0f, 5.0f, false};

    blender.play_clip(idle, 0.0f);
    VJ_CHECK(blender.blend_weight() == 1.0f);

    blender.play_clip(punch, 4.0f);
    VJ_CHECK(blender.blend_weight() == 0.0f);

    auto f1 = blender.step_frame(AnimBlendVfxScale::Normal);
    VJ_CHECK(std::fabs(f1.current_frame - 1.0f) < 1e-4f);
    VJ_CHECK(std::fabs(f1.blend_weight - 0.25f) < 1e-4f);
    VJ_CHECK(!f1.in_hit_window);
    VJ_CHECK(!f1.hit_window_entered);

    auto f2 = blender.step_frame(AnimBlendVfxScale::Normal);
    VJ_CHECK(std::fabs(f2.current_frame - 2.0f) < 1e-4f);
    VJ_CHECK(std::fabs(f2.blend_weight - 0.50f) < 1e-4f);
    VJ_CHECK(!f2.in_hit_window);

    auto f3 = blender.step_frame(AnimBlendVfxScale::Normal);
    VJ_CHECK(std::fabs(f3.current_frame - 3.0f) < 1e-4f);
    VJ_CHECK(f3.in_hit_window);
    VJ_CHECK(f3.hit_window_entered); // Edge trigger on frame 3

    auto f4 = blender.step_frame(AnimBlendVfxScale::Normal);
    VJ_CHECK(f4.in_hit_window);
    VJ_CHECK(!f4.hit_window_entered); // Still inside, not re-entered
    VJ_CHECK(std::fabs(f4.blend_weight - 1.0f) < 1e-4f);

    auto f5 = blender.step_frame(AnimBlendVfxScale::Normal);
    VJ_CHECK(f5.in_hit_window);
    VJ_CHECK(f5.blend_weight == 1.0f); // Clamped strictly at 1.0

    auto f6 = blender.step_frame(AnimBlendVfxScale::Normal);
    VJ_CHECK(!f6.in_hit_window);

    // 2. Slow (0.35x) fractional timeline precision
    blender.play_clip(punch, 2.0f);
    uint32_t slow_ticks_to_hit = 0u;
    uint32_t slow_hit_entries  = 0u;
    for (uint32_t i = 0u; i < 12u; ++i) {
        auto r = blender.step_frame(AnimBlendVfxScale::Slow);
        if (r.hit_window_entered) {
            slow_ticks_to_hit = i + 1u;
            slow_hit_entries += 1u;
        }
    }
    // 9 * 0.35 = 3.15 >= 3.0 -> enters hit window at tick 9 (vs tick 3 at Normal)
    VJ_CHECK(slow_ticks_to_hit == 9u);
    VJ_CHECK(slow_hit_entries == 1u);
    VJ_CHECK(std::fabs(blender.current_frame() - 4.20f) < 1e-3f);
    VJ_CHECK(blender.blend_weight() == 1.0f);

    // 3. Mach Speed (2.0x) afterimage ring wrap & chronological order
    AnimBlendClip dash{3u, 100.0f, 0.0f, 0.0f, true};
    blender.play_clip(dash, 0.0f);
    for (uint32_t i = 0u; i < 10u; ++i) {
        auto r = blender.step_frame(AnimBlendVfxScale::MachSpeed, static_cast<float>(i) * 10.0f, 5.0f);
        VJ_CHECK(r.afterimage_pushed);
        VJ_CHECK(std::fabs(r.effective_dt - 2.0f) < 1e-4f);
    }
    VJ_CHECK(blender.afterimage_count() == VjDecompAnimStateBlender::kAfterimageRingCapacity);
    VJ_CHECK(blender.total_afterimages_recorded() == 10ull);

    const auto ring = blender.afterimage_snapshots();
    VJ_CHECK(ring.size() == VjDecompAnimStateBlender::kAfterimageRingCapacity);
    VJ_CHECK(std::fabs(ring.front().root_x - 20.0f) < 1e-4f); // 0 & 10 evicted
    VJ_CHECK(std::fabs(ring.back().root_x - 90.0f) < 1e-4f);
    VJ_CHECK(ring.back().alpha == 1.0f);
    VJ_CHECK(ring.front().alpha < ring.back().alpha);

    blender.reset();
    VJ_CHECK(blender.afterimage_count() == 0u);

    std::cout << "VjDecompAnimStateBlender tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}

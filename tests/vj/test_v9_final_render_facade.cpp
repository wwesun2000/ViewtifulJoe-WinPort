#include "../../src/gfx/vj_v9_final_render_facade.hpp"

#include <cassert>
#include <cmath>
#include <iostream>

int main() {
    using namespace vj;

    VjV9FinalRenderFacade facade{};
    VjV9RenderFrameInput in{};
    in.frame_index = 42ull;
    in.width = 2560u;
    in.height = 1080u;
    in.aspect = VjV9GfxAspect::Ultra21x9;
    in.vfx_bitmask = 0x00200301u;
    in.film_grain_quad_present = true;
    in.subtitle.active = true;
    in.subtitle.utf8_text = "Henshin a Go-Go, Baby!";
    in.subtitle.anchor_y_norm = 0.85f;

    const auto out = facade.evaluate_frame(in);
    assert(out.overall_parity_passed);
    assert(out.rule3_hud_centered_4x3);
    assert(out.zero_film_grain_seams);
    assert(out.toon_ramp_parity_ok);
    assert(out.uniform_parity_ok);
    assert(out.subtitle_zero_center_overlap);
    assert(std::fabs(out.hud_w - 1440.0f) < 1e-2f);

    // Toon ramp divergence must fail parity
    in.toon_ramp_vulkan_luma = 0.60f;
    const auto bad = facade.evaluate_frame(in);
    assert(!bad.toon_ramp_parity_ok);
    assert(!bad.overall_parity_passed);

    std::cout << "[PASS] test_v9_final_render_facade (all checks OK)\n";
    return 0;
}

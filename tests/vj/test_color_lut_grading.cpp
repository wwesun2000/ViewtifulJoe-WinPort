#include "../../src/gfx/vj_color_lut_grading.hpp"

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
    using namespace vj::gfx;

    VjColorLutGrading grading;

    // 1. Identity LUT accuracy for Normal preset
    const auto& id_lut = grading.preset_lut(ColorLutPreset::Normal);
    VJ_CHECK(id_lut.size() == kColorLutEntryCount);

    const ColorLutRgb samples[4] = {
        {0.0f, 0.0f, 0.0f},
        {1.0f, 1.0f, 1.0f},
        {0.82f, 0.24f, 0.16f},
        {0.15f, 0.67f, 0.91f}
    };
    for (const auto& s : samples) {
        const auto out = VjColorLutGrading::evaluate_lut_trilinear(id_lut, s);
        VJ_CHECK(std::fabs(out.r - s.r) < 1e-4f);
        VJ_CHECK(std::fabs(out.g - s.g) < 1e-4f);
        VJ_CHECK(std::fabs(out.b - s.b) < 1e-4f);
    }

    // 2. Slow (cool indigo) vs Mach Speed (fiery amber/crimson) tint checks
    const ColorLutRgb mid{0.5f, 0.5f, 0.5f};
    const auto slow_c = VjColorLutGrading::evaluate_lut_trilinear(grading.preset_lut(ColorLutPreset::Slow), mid);
    VJ_CHECK(slow_c.b > slow_c.r);
    VJ_CHECK(slow_c.b > mid.b);

    const auto mach_c = VjColorLutGrading::evaluate_lut_trilinear(grading.preset_lut(ColorLutPreset::MachSpeed), mid);
    VJ_CHECK(mach_c.r > mach_c.b);
    VJ_CHECK(mach_c.r > mid.r);

    // 3. Smooth lerp transitions & Burnout desaturation monotonicity
    const ColorLutRgb vivid{0.95f, 0.15f, 0.10f};
    grading.set_target_preset(ColorLutPreset::Burnout, 5.0f);
    VJ_CHECK(grading.current_params().transition_alpha == 0.0f);

    float prev_sat = VjColorLutGrading::compute_saturation(grading.grade_color(vivid));
    for (int i = 0; i < 5; ++i) {
        grading.step_frame();
        const float cur_sat = VjColorLutGrading::compute_saturation(grading.grade_color(vivid));
        VJ_CHECK(cur_sat <= prev_sat + 1e-5f);
        prev_sat = cur_sat;
    }
    VJ_CHECK(grading.current_params().transition_alpha == 1.0f);
    VJ_CHECK(prev_sat < 0.20f); // Heavily desaturated at full Burnout
    VJ_CHECK(std::fabs(grading.current_params().halftone_intensity - 0.75f) < 1e-4f);

    // 4. Sweet Mode immediate transition & reset
    grading.set_target_preset(ColorLutPreset::SweetMode, 0.0f);
    VJ_CHECK(grading.current_params().transition_alpha == 1.0f);
    const auto sweet_c = grading.grade_color(mid);
    VJ_CHECK(sweet_c.r > mid.r);
    VJ_CHECK(VjColorLutGrading::preset_to_string(ColorLutPreset::Burnout) == "Burnout");

    grading.reset();
    VJ_CHECK(grading.current_params().target_preset == ColorLutPreset::Normal);

    std::cout << "VjColorLutGrading tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}

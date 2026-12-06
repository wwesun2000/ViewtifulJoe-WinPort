#include "vj_launcher_dpi_layout_solver.hpp"

#include <array>
#include <iostream>
#include <vector>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "FAIL line " << line << ": " << expr << '\n';
    }
}

#define CHECK(x) check((x), #x, __LINE__)

} // namespace

int main() {
    using namespace vj::launcher;

    // 1. DEC-004 zero-motion static compliance
    constexpr auto comp = VjLauncherDpiLayoutSolver::static_compliance();
    CHECK(comp.zero_motion_static_only);
    CHECK(!comp.uses_timers);
    CHECK(!comp.uses_animations);
    CHECK(!comp.uses_win32_headers);

    // 2. DPI clamping & percentage conversion (100/125/150/200/300 percent)
    CHECK(VjLauncherDpiLayoutSolver::clamp_dpi(48u) == 96u);
    CHECK(VjLauncherDpiLayoutSolver::clamp_dpi(96u) == 96u);
    CHECK(VjLauncherDpiLayoutSolver::clamp_dpi(288u) == 288u);
    CHECK(VjLauncherDpiLayoutSolver::clamp_dpi(480u) == 288u);

    CHECK(VjLauncherDpiLayoutSolver::dpi_to_percent(96u) == 100u);
    CHECK(VjLauncherDpiLayoutSolver::dpi_to_percent(120u) == 125u);
    CHECK(VjLauncherDpiLayoutSolver::dpi_to_percent(144u) == 150u);
    CHECK(VjLauncherDpiLayoutSolver::dpi_to_percent(192u) == 200u);
    CHECK(VjLauncherDpiLayoutSolver::dpi_to_percent(288u) == 300u);

    // 3. Exact integer pixel snapping math
    CHECK(VjLauncherDpiLayoutSolver::scale_px(100, 96u) == 100);
    CHECK(VjLauncherDpiLayoutSolver::scale_px(100, 120u) == 125);
    CHECK(VjLauncherDpiLayoutSolver::scale_px(100, 144u) == 150);
    CHECK(VjLauncherDpiLayoutSolver::scale_px(100, 192u) == 200);
    CHECK(VjLauncherDpiLayoutSolver::scale_px(100, 288u) == 300);
    CHECK(VjLauncherDpiLayoutSolver::scale_px(1, 120u) == 1);
    CHECK(VjLauncherDpiLayoutSolver::scale_px(3, 144u) == 5); // 4.5 rounds to 5

    // 4. Full comic launcher grid across all 5 DPI tiers (100/125/150/200/300 percent)
    VjLauncherDpiLayoutSolver solver;
    const auto specs = VjLauncherDpiLayoutSolver::default_comic_grid_specs();
    const std::array<uint32_t, 5> dpis = {96u, 120u, 144u, 192u, 288u};

    int32_t prev_canvas_w = 0;
    for (uint32_t dpi : dpis) {
        const auto res = solver.solve_layout(960, 600, dpi, specs);
        CHECK(res.clamped_dpi == dpi);
        CHECK(res.widgets.size() == specs.size());
        CHECK(res.canvas_rect.width > prev_canvas_w);
        prev_canvas_w = res.canvas_rect.width;
        CHECK(res.zero_pairwise_overlap);
        CHECK(res.all_within_canvas);
        // Verify exact pairwise zero-overlap independently
        for (std::size_t i = 0u; i < res.widgets.size(); ++i) {
            for (std::size_t j = i + 1u; j < res.widgets.size(); ++j) {
                CHECK(!VjLauncherDpiLayoutSolver::rects_overlap(
                    res.widgets[i].physical_rect, res.widgets[j].physical_rect, 0));
            }
        }
    }

    // 5. Intentional touching/overlapping adjacent widgets resolved cleanly at 150 percent DPI
    const std::vector<DpiSolverWidgetSpec> crowded = {
        {"left_btn",  DpiSolverRect{10, 10, 120, 40}, 6},
        {"right_btn", DpiSolverRect{126, 10, 120, 40}, 6}, // Overlaps horizontally by 4 + margin
        {"below_btn", DpiSolverRect{10, 48, 240, 40}, 6}   // Overlaps vertically by 2 + margin
    };
    const auto res_crowded = solver.solve_layout(400, 200, 144u, crowded);
    CHECK(res_crowded.overlap_resolutions >= 1u);
    CHECK(res_crowded.zero_pairwise_overlap);
    CHECK(res_crowded.all_within_canvas);
    CHECK(res_crowded.widgets[1u].physical_rect.x >= res_crowded.widgets[0u].physical_rect.right());
    CHECK(res_crowded.widgets[2u].physical_rect.y >= res_crowded.widgets[0u].physical_rect.bottom());

    std::cout << "VjLauncherDpiLayoutSolver tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0 && g_passed >= 25) ? 0 : 1;
}

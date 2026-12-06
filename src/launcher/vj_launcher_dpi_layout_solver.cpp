#include "vj_launcher_dpi_layout_solver.hpp"

#include <algorithm>

namespace vj::launcher {

std::vector<DpiSolverWidgetSpec> VjLauncherDpiLayoutSolver::default_comic_grid_specs() {
    return {
        {"header_banner",   DpiSolverRect{16,  16, 928,  72}, 8},
        {"iso_probe_card",  DpiSolverRect{16, 100, 456, 152}, 8},
        {"gfx_diag_card",   DpiSolverRect{488, 100, 456, 152}, 8},
        {"audio_l10n_card", DpiSolverRect{16, 264, 456, 152}, 8},
        {"input_card",      DpiSolverRect{488, 264, 456, 152}, 8},
        {"save_slot_bar",   DpiSolverRect{16, 428, 620,  96}, 8},
        {"launch_button",   DpiSolverRect{652, 428, 292,  96}, 8},
        {"hint_footer_bar", DpiSolverRect{16, 536, 928,  48}, 8}
    };
}

DpiSolverResult VjLauncherDpiLayoutSolver::solve_layout(
    int32_t logical_canvas_w,
    int32_t logical_canvas_h,
    uint32_t raw_dpi,
    const std::vector<DpiSolverWidgetSpec>& specs) const {
    DpiSolverResult res{};
    res.clamped_dpi = clamp_dpi(raw_dpi);
    res.scale_percent = dpi_to_percent(res.clamped_dpi);

    const int32_t safe_cw = (logical_canvas_w < 64) ? 64 : logical_canvas_w;
    const int32_t safe_ch = (logical_canvas_h < 64) ? 64 : logical_canvas_h;
    res.canvas_rect = DpiSolverRect{
        0, 0,
        scale_px(safe_cw, res.clamped_dpi),
        scale_px(safe_ch, res.clamped_dpi)
    };

    res.widgets.reserve(specs.size());
    for (const auto& sp : specs) {
        const int32_t x0 = scale_px(sp.logical_rect.x, res.clamped_dpi);
        const int32_t y0 = scale_px(sp.logical_rect.y, res.clamped_dpi);
        const int32_t x1 = scale_px(sp.logical_rect.right(), res.clamped_dpi);
        const int32_t y1 = scale_px(sp.logical_rect.bottom(), res.clamped_dpi);

        DpiSolverSolvedWidget sw{};
        sw.id = sp.id;
        sw.physical_rect.x = std::clamp<int32_t>(x0, 0, std::max<int32_t>(0, res.canvas_rect.width - 1));
        sw.physical_rect.y = std::clamp<int32_t>(y0, 0, std::max<int32_t>(0, res.canvas_rect.height - 1));
        sw.physical_rect.width = std::max<int32_t>(1, x1 - x0);
        sw.physical_rect.height = std::max<int32_t>(1, y1 - y0);

        if (sw.physical_rect.right() > res.canvas_rect.width) {
            sw.physical_rect.width = std::max<int32_t>(1, res.canvas_rect.width - sw.physical_rect.x);
        }
        if (sw.physical_rect.bottom() > res.canvas_rect.height) {
            sw.physical_rect.height = std::max<int32_t>(1, res.canvas_rect.height - sw.physical_rect.y);
        }

        sw.applied_margin_px = (sp.min_margin_logical_px > 0)
            ? scale_px(sp.min_margin_logical_px, res.clamped_dpi)
            : 0;
        res.widgets.push_back(std::move(sw));
    }

    // Deterministic pairwise non-overlap & margin enforcement pass
    for (std::size_t i = 0u; i < res.widgets.size(); ++i) {
        for (std::size_t j = i + 1u; j < res.widgets.size(); ++j) {
            auto& a = res.widgets[i];
            auto& b = res.widgets[j];
            const int32_t req_gap = std::min<int32_t>(a.applied_margin_px, b.applied_margin_px);

            if (!rects_overlap(a.physical_rect, b.physical_rect, req_gap)) {
                continue;
            }

            // Compute overlap depth along X and Y (including required gap)
            const int32_t dx_right = (a.physical_rect.right() + req_gap) - b.physical_rect.x;
            const int32_t dx_left  = (b.physical_rect.right() + req_gap) - a.physical_rect.x;
            const int32_t dy_down  = (a.physical_rect.bottom() + req_gap) - b.physical_rect.y;
            const int32_t dy_up    = (b.physical_rect.bottom() + req_gap) - a.physical_rect.y;

            const int32_t min_dx = std::min<int32_t>(dx_right, dx_left);
            const int32_t min_dy = std::min<int32_t>(dy_down, dy_up);

            if (min_dx <= min_dy) {
                // Separate horizontally along the smaller penetration axis
                if (a.physical_rect.x <= b.physical_rect.x) {
                    const int32_t target_bx = a.physical_rect.right() + req_gap;
                    if (target_bx + b.physical_rect.width <= res.canvas_rect.width) {
                        b.physical_rect.x = target_bx;
                    } else {
                        const int32_t trim = target_bx - b.physical_rect.x;
                        if (a.physical_rect.width > trim + 4) {
                            a.physical_rect.width -= trim;
                        } else if (b.physical_rect.width > trim + 4) {
                            b.physical_rect.x += trim;
                            b.physical_rect.width -= trim;
                        }
                    }
                } else {
                    const int32_t target_ax = b.physical_rect.right() + req_gap;
                    if (target_ax + a.physical_rect.width <= res.canvas_rect.width) {
                        a.physical_rect.x = target_ax;
                    } else {
                        const int32_t trim = target_ax - a.physical_rect.x;
                        if (b.physical_rect.width > trim + 4) {
                            b.physical_rect.width -= trim;
                        }
                    }
                }
            } else {
                // Separate vertically
                if (a.physical_rect.y <= b.physical_rect.y) {
                    const int32_t target_by = a.physical_rect.bottom() + req_gap;
                    if (target_by + b.physical_rect.height <= res.canvas_rect.height) {
                        b.physical_rect.y = target_by;
                    } else {
                        const int32_t trim = target_by - b.physical_rect.y;
                        if (a.physical_rect.height > trim + 4) {
                            a.physical_rect.height -= trim;
                        } else if (b.physical_rect.height > trim + 4) {
                            b.physical_rect.y += trim;
                            b.physical_rect.height -= trim;
                        }
                    }
                } else {
                    const int32_t target_ay = b.physical_rect.bottom() + req_gap;
                    if (target_ay + a.physical_rect.height <= res.canvas_rect.height) {
                        a.physical_rect.y = target_ay;
                    } else {
                        const int32_t trim = target_ay - a.physical_rect.y;
                        if (b.physical_rect.height > trim + 4) {
                            b.physical_rect.height -= trim;
                        }
                    }
                }
            }

            a.adjusted_for_overlap = true;
            b.adjusted_for_overlap = true;
            res.overlap_resolutions += 1u;
        }
    }

    // Final verification of strict zero pairwise overlap & canvas containment
    bool no_overlap = true;
    bool all_in = true;
    for (std::size_t i = 0u; i < res.widgets.size(); ++i) {
        if (!rect_inside_canvas(res.widgets[i].physical_rect, res.canvas_rect)) {
            all_in = false;
        }
        for (std::size_t j = i + 1u; j < res.widgets.size(); ++j) {
            if (rects_overlap(res.widgets[i].physical_rect, res.widgets[j].physical_rect, 0)) {
                no_overlap = false;
            }
        }
    }
    res.zero_pairwise_overlap = no_overlap;
    res.all_within_canvas = all_in;
    return res;
}

} // namespace vj::launcher

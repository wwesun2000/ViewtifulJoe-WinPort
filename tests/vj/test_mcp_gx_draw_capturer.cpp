#include "../../src/runtime/vj_mcp_gx_draw_capturer.hpp"

#include <cstdint>
#include <iostream>
#include <string>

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
    using namespace vj::mcp;

    VjMcpGxDrawCapturer cap(3u, 2u);
    std::string err;

    // 1. Lifecycle guardrails
    VJ_CHECK(!cap.is_capturing());
    VJ_CHECK(cap.last_completed_frame() == nullptr);
    VJ_CHECK(!cap.end_frame(err));
    VJ_CHECK(!cap.capture_draw(DrawCapInput{}, err));

    // 2. Frame 10 capture with 3D_Persp, 2D_Ortho, FMV_Quad, and drop cap (max=3)
    VJ_CHECK(cap.begin_frame(10u, err));
    VJ_CHECK(cap.is_capturing());
    VJ_CHECK(!cap.begin_frame(11u, err)); // nested begin rejected

    DrawCapInput bad_tev{};
    bad_tev.tev_stage_count = 0u;
    VJ_CHECK(!cap.capture_draw(bad_tev, err));

    DrawCapInput d0{};
    d0.matrix_class = DrawCapMatrixClass::Persp3D;
    d0.tev_stage_count = 3u;
    d0.vertex_count = 120u;
    d0.blend_flags.blend_enable = false;
    d0.texture_hash = 0x1122334455667788ull;
    d0.label = "hero_mesh";
    VJ_CHECK(cap.capture_draw(d0, err));

    DrawCapInput d1{};
    d1.matrix_class = DrawCapMatrixClass::Ortho2D;
    d1.tev_stage_count = 1u;
    d1.vertex_count = 6u;
    d1.blend_flags.blend_enable = true;
    d1.blend_flags.depth_write = false;
    d1.viewport = {0.0f, 0.0f, 1280.0f, 720.0f, 0.0f, 1.0f};
    d1.label = "hud_bar\"hp\"";
    VJ_CHECK(cap.capture_draw(d1, err));

    DrawCapInput d2{};
    d2.matrix_class = DrawCapMatrixClass::FmvQuad;
    d2.tev_stage_count = 2u;
    d2.vertex_count = 4u;
    d2.blend_flags.blend_enable = false;
    d2.label = "h4m_fmv_quad";
    VJ_CHECK(cap.capture_draw(d2, err));

    // 4th draw exceeds max_draws_per_frame=3 -> counted in summary, marked dropped
    DrawCapInput d3{};
    d3.matrix_class = DrawCapMatrixClass::Persp3D;
    d3.tev_stage_count = 4u;
    d3.vertex_count = 300u;
    d3.blend_flags.blend_enable = true;
    d3.label = "vfx_particles";
    VJ_CHECK(cap.capture_draw(d3, err));

    VJ_CHECK(cap.end_frame(err));
    VJ_CHECK(!cap.is_capturing());

    const auto* f10 = cap.last_completed_frame();
    VJ_CHECK(f10 != nullptr);
    VJ_CHECK(f10->summary.frame_index == 10u);
    VJ_CHECK(f10->summary.total_draws == 4u);
    VJ_CHECK(f10->summary.dropped_draws == 1u);
    VJ_CHECK(f10->summary.draws_3d_persp == 2u);
    VJ_CHECK(f10->summary.draws_2d_ortho == 1u);
    VJ_CHECK(f10->summary.draws_fmv_quad == 1u);
    VJ_CHECK(f10->summary.blended_draws == 2u);
    VJ_CHECK(f10->summary.peak_tev_stages == 4u);
    VJ_CHECK(f10->summary.total_vertices == 430ull);
    VJ_CHECK(f10->draws.size() == 3u);

    // 3. Frame isolation across Frame 11 & Frame 12 (history cap = 2 -> Frame 10 evicted)
    VJ_CHECK(cap.begin_frame(11u, err));
    VJ_CHECK(cap.capture_draw(d1, err));
    VJ_CHECK(cap.end_frame(err));
    VJ_CHECK(cap.find_completed_frame(10u) != nullptr);
    VJ_CHECK(cap.find_completed_frame(11u) != nullptr);
    VJ_CHECK(cap.find_completed_frame(11u)->summary.total_draws == 1u);
    VJ_CHECK(cap.find_completed_frame(11u)->summary.draws_3d_persp == 0u);

    VJ_CHECK(cap.begin_frame(12u, err));
    VJ_CHECK(cap.capture_draw(d0, err));
    VJ_CHECK(cap.capture_draw(d2, err));
    VJ_CHECK(cap.end_frame(err));
    VJ_CHECK(cap.completed_frames().size() == 2u);
    VJ_CHECK(cap.find_completed_frame(10u) == nullptr); // evicted
    VJ_CHECK(cap.find_completed_frame(12u) != nullptr);

    // 4. Filtering & JSON drawlist export
    const auto* f12 = cap.find_completed_frame(12u);
    DrawCapFilter flt_3d{};
    flt_3d.matrix_class = DrawCapMatrixClass::Persp3D;
    flt_3d.min_tev_stages = 2u;
    const auto only_3d = VjMcpGxDrawCapturer::filter_draws(*f12, flt_3d);
    VJ_CHECK(only_3d.size() == 1u);
    VJ_CHECK(only_3d[0].label == "hero_mesh");

    const std::string json_3d = VjMcpGxDrawCapturer::export_filtered_json(*f12, flt_3d);
    VJ_CHECK(json_3d.find("\"matrix_class\":\"3D_Persp\"") != std::string::npos);
    VJ_CHECK(json_3d.find("\"matched_count\":1") != std::string::npos);
    VJ_CHECK(json_3d.find("FMV_Quad") == std::string::npos);

    const auto* f11 = cap.find_completed_frame(11u);
    DrawCapFilter flt_blend{};
    flt_blend.require_blend_enabled = true;
    const std::string json_blend = VjMcpGxDrawCapturer::export_filtered_json(*f11, flt_blend);
    VJ_CHECK(json_blend.find("\"matrix_class\":\"2D_Ortho\"") != std::string::npos);
    VJ_CHECK(json_blend.find("hud_bar\\\"hp\\\"") != std::string::npos);
    VJ_CHECK(json_blend.find("\"blend_enable\":true") != std::string::npos);

    cap.reset();
    VJ_CHECK(cap.completed_frames().empty());

    std::cout << "VjMcpGxDrawCapturer tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}

#include "vj_mcp_gx_inspector.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <string>

namespace {

int g_passed = 0;
int g_failed = 0;

void check_impl(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define CHECK(expr) check_impl((expr), #expr, __LINE__)

void test_clean_frame_and_cel_classification() {
    using namespace vj::mcp;
    VjMcpGxInspector inspector(64u);
    inspector.set_safe_zone_2d({16.0f, 624.0f, 12.0f, 468.0f});
    inspector.begin_frame(42u, 640.0f, 480.0f);

    // 1) 3D character toon-shaded base pass
    GxDrawCallInput toon_draw;
    toon_draw.primitive_type  = GxPrimKind::TriangleStrip;
    toon_draw.vertex_count    = 120u;
    toon_draw.projection_tag  = GxProjTag::Perspective3D;
    toon_draw.persp_bounds    = {45.0f, 16.0f / 9.0f, 1.0f, 5000.0f, true};
    toon_draw.cull_mode       = GxCullMode::Back;
    toon_draw.tev_stage_count = 3u;
    toon_draw.has_texture     = true;
    toon_draw.texture_hash    = 0x1122334455667788ull;
    toon_draw.texture_width   = 128u;
    toon_draw.texture_height  = 128u;
    inspector.record_draw_call(toon_draw);

    // 2) 3D backface-extruded cel outline ink pass
    GxDrawCallInput outline_draw;
    outline_draw.primitive_type  = GxPrimKind::Triangles;
    outline_draw.vertex_count    = 90u;
    outline_draw.projection_tag  = GxProjTag::Perspective3D;
    outline_draw.persp_bounds    = {45.0f, 16.0f / 9.0f, 1.0f, 5000.0f, true};
    outline_draw.cull_mode       = GxCullMode::Front;
    outline_draw.tev_stage_count = 1u;
    outline_draw.has_texture     = false;
    inspector.record_draw_call(outline_draw);

    // 3) 2D HUD VFX gauge safely inside safe zone
    GxDrawCallInput hud_draw;
    hud_draw.primitive_type  = GxPrimKind::Quads;
    hud_draw.vertex_count    = 4u;
    hud_draw.projection_tag  = GxProjTag::Ortho2D;
    hud_draw.ortho_bounds    = {0.0f, 640.0f, 0.0f, 480.0f, 0.0f, 1.0f};
    hud_draw.hud_bounds_2d   = {true, 32.0f, 220.0f, 24.0f, 64.0f};
    hud_draw.tev_stage_count = 1u;
    hud_draw.has_texture     = true;
    hud_draw.texture_hash    = 0xAABBCCDDEEFF0011ull;
    inspector.record_draw_call(hud_draw);

    // 4) 2D VFX film mask overlay
    GxDrawCallInput film_draw;
    film_draw.primitive_type  = GxPrimKind::Quads;
    film_draw.vertex_count    = 8u;
    film_draw.projection_tag  = GxProjTag::Ortho2D;
    film_draw.ortho_bounds    = {0.0f, 640.0f, 0.0f, 480.0f, 0.0f, 1.0f};
    film_draw.blend_enabled   = true;
    film_draw.depth_write     = false;
    film_draw.has_texture     = false;
    film_draw.tev_stage_count = 1u;
    inspector.record_draw_call(film_draw);

    inspector.end_frame();

    const GxFrameCapture* cap = inspector.last_completed_frame();
    CHECK(cap != nullptr);
    CHECK(cap->frame_index == 42u);
    CHECK(cap->total_draws == 4u);
    CHECK(cap->dropped_draws == 0u);
    CHECK(cap->draws_3d == 2u);
    CHECK(cap->draws_2d == 2u);
    CHECK(cap->cel_outline_draws == 1u);
    CHECK(cap->unique_texture_count == 2u);
    CHECK(cap->total_vertices == 222ull);
    CHECK(cap->total_triangles == (118u + 30u + 2u + 4u));
    CHECK(cap->anomalies.empty());
    CHECK(!cap->has_nan_matrix && !cap->has_clipped_2d_hud);

    CHECK(cap->draws[0].cel_pass_guess == GxCelPassGuess::ToonRampShade);
    CHECK(cap->draws[1].cel_pass_guess == GxCelPassGuess::BackfaceOutlineInk);
    CHECK(cap->draws[2].cel_pass_guess == GxCelPassGuess::UiHud2D);
    CHECK(cap->draws[3].cel_pass_guess == GxCelPassGuess::VfxFilmOverlay);

    const std::string json = VjMcpGxInspector::export_frame_json(*cap);
    CHECK(json.find("\"cel_pass\":\"BACKFACE_OUTLINE_INK\"") != std::string::npos);
    CHECK(json.find("\"tex_hash\":\"0x1122334455667788\"") != std::string::npos);
    CHECK(json.find("\"has_nan_matrix\":false") != std::string::npos);
}

void test_anomaly_detection_clipped_hud_and_nan_matrices() {
    using namespace vj::mcp;
    VjMcpGxInspector inspector(64u);
    inspector.set_safe_zone_2d({16.0f, 624.0f, 12.0f, 468.0f});
    inspector.begin_frame(99u, 640.0f, 480.0f);

    // 1) Clipped 2D HUD outside safe zone (right edge = 650 > 624)
    GxDrawCallInput clipped_hud;
    clipped_hud.primitive_type  = GxPrimKind::Quads;
    clipped_hud.vertex_count    = 4u;
    clipped_hud.projection_tag  = GxProjTag::Ortho2D;
    clipped_hud.ortho_bounds    = {0.0f, 640.0f, 0.0f, 480.0f, 0.0f, 1.0f};
    clipped_hud.hud_bounds_2d   = {true, 580.0f, 650.0f, 20.0f, 80.0f};
    clipped_hud.tev_stage_count = 1u;
    inspector.record_draw_call(clipped_hud);

    // 2) NaN in proj_mtx row 2 AND Inf in pos_mtx row 1 + NaN fovy_deg -> JSON null
    GxDrawCallInput nan_draw;
    nan_draw.primitive_type  = GxPrimKind::Triangles;
    nan_draw.vertex_count    = 12u;
    nan_draw.projection_tag  = GxProjTag::Perspective3D;
    nan_draw.persp_bounds    = {std::numeric_limits<float>::quiet_NaN(), 4.0f / 3.0f, 1.0f, 1000.0f, false};
    nan_draw.proj_mtx[10]    = std::numeric_limits<float>::quiet_NaN(); // row 2, col 2
    nan_draw.has_pos_mtx     = true;
    nan_draw.pos_mtx[7]      = std::numeric_limits<float>::infinity();  // row 1, col 3
    nan_draw.tev_stage_count = 1u;
    inspector.record_draw_call(nan_draw);

    // 3) Zero-vertex draw + out-of-range TEV stage count + degenerate viewport
    GxDrawCallInput bad_state;
    bad_state.primitive_type  = GxPrimKind::Triangles;
    bad_state.vertex_count    = 0u;
    bad_state.projection_tag  = GxProjTag::Perspective3D;
    bad_state.persp_bounds    = {0.0f, 0.0f, 10.0f, 5.0f, false}; // degenerate
    bad_state.viewport        = {0.0f, 0.0f, 0.0f, 480.0f, 0.0f, 1.0f};
    bad_state.tev_stage_count = 17u;
    inspector.record_draw_call(bad_state);

    inspector.end_frame();

    const GxFrameCapture* cap = inspector.last_completed_frame();
    CHECK(cap != nullptr);
    CHECK(cap->has_clipped_2d_hud);
    CHECK(cap->has_nan_matrix);

    bool found_clipped = false;
    bool found_proj_nan_row2 = false;
    bool found_pos_inf_row1 = false;
    bool found_zero_vtx = false;
    bool found_tev_oor = false;
    bool found_bad_vp = false;
    bool found_degen_proj = false;

    for (const auto& a : cap->anomalies) {
        if (a.kind == GxAnomalyKind::Clipped2dHudOutsideSafeZone && a.draw_index == 0u) {
            found_clipped = true;
        }
        if (a.kind == GxAnomalyKind::NanOrInfProjMatrixRow && a.draw_index == 1u && a.row_index == 2) {
            found_proj_nan_row2 = true;
        }
        if (a.kind == GxAnomalyKind::NanOrInfPosMatrixRow && a.draw_index == 1u && a.row_index == 1) {
            found_pos_inf_row1 = true;
        }
        if (a.kind == GxAnomalyKind::ZeroVertexDraw && a.draw_index == 2u) {
            found_zero_vtx = true;
        }
        if (a.kind == GxAnomalyKind::TevStageOutOfRange && a.draw_index == 2u) {
            found_tev_oor = true;
        }
        if (a.kind == GxAnomalyKind::InvalidViewportOrScissor && a.draw_index == 2u) {
            found_bad_vp = true;
        }
        if (a.kind == GxAnomalyKind::DegenerateProjection && a.draw_index == 2u) {
            found_degen_proj = true;
        }
    }

    CHECK(found_clipped);
    CHECK(found_proj_nan_row2);
    CHECK(found_pos_inf_row1);
    CHECK(found_zero_vtx);
    CHECK(found_tev_oor);
    CHECK(found_bad_vp);
    CHECK(found_degen_proj);

    const std::string json = VjMcpGxInspector::export_frame_json(*cap);
    CHECK(json.find("\"CLIPPED_2D_HUD_OUTSIDE_SAFE_ZONE\"") != std::string::npos);
    CHECK(json.find("\"NAN_OR_INF_PROJ_MATRIX_ROW\"") != std::string::npos);
    CHECK(json.find("\"row_index\":2") != std::string::npos);
    CHECK(json.find("\"fovy\":null") != std::string::npos);
    CHECK(json.find(":nan") == std::string::npos);
    CHECK(json.find(":inf") == std::string::npos);
}

void test_bounded_draw_cap_and_history_ring() {
    using namespace vj::mcp;
    VjMcpGxInspector inspector(4u);

    for (uint32_t f = 1u; f <= 10u; ++f) {
        inspector.begin_frame(f, 640.0f, 480.0f);
        for (uint32_t d = 0u; d < 7u; ++d) {
            GxDrawCallInput dc;
            dc.primitive_type  = GxPrimKind::Triangles;
            dc.vertex_count    = 6u;
            dc.projection_tag  = GxProjTag::Perspective3D;
            dc.tev_stage_count = 1u;
            inspector.record_draw_call(dc);
        }
        inspector.end_frame();
    }

    CHECK(inspector.frame_history().size() == VjMcpGxInspector::kMaxFrameHistory);
    const GxFrameCapture* last = inspector.last_completed_frame();
    CHECK(last != nullptr);
    CHECK(last->frame_index == 10u);
    CHECK(last->total_draws == 7u);
    CHECK(last->draws.size() == 4u);
    CHECK(last->dropped_draws == 3u);

    const std::string summary = VjMcpGxInspector::export_summary_json(*last);
    CHECK(summary.find("\"dropped_draws\":3") != std::string::npos);
    CHECK(summary.find("\"recorded_draws\":4") != std::string::npos);
}

} // namespace

int main() {
    test_clean_frame_and_cel_classification();
    test_anomaly_detection_clipped_hud_and_nan_matrices();
    test_bounded_draw_cap_and_history_ring();

    std::cout << "test_mcp_gx_inspector: " << g_passed << " passed, " << g_failed << " failed\n";
    return g_failed == 0 ? 0 : 1;
}

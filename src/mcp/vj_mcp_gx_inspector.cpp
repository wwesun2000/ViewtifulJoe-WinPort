#include "vj_mcp_gx_inspector.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iomanip>
#include <sstream>

namespace vj::mcp {

VjMcpGxInspector::VjMcpGxInspector(size_t max_draws_per_frame) {
    set_max_draws_per_frame(max_draws_per_frame);
}

void VjMcpGxInspector::set_max_draws_per_frame(size_t limit) noexcept {
    if (limit == 0u) {
        max_draws_per_frame_ = 1u;
    } else if (limit > kHardMaxDrawsPerFrame) {
        max_draws_per_frame_ = kHardMaxDrawsPerFrame;
    } else {
        max_draws_per_frame_ = limit;
    }
}

void VjMcpGxInspector::reset() {
    in_frame_ = false;
    active_   = GxFrameCapture{};
    active_tex_hashes_.clear();
    history_.clear();
}

void VjMcpGxInspector::begin_frame(uint32_t frame_index, float target_width, float target_height) {
    in_frame_             = true;
    active_               = GxFrameCapture{};
    active_.frame_index   = frame_index;
    active_.target_width  = target_width;
    active_.target_height = target_height;
    active_.safe_zone     = safe_zone_;
    active_tex_hashes_.clear();
}

uint32_t VjMcpGxInspector::estimate_triangle_count(GxPrimKind prim, uint32_t vertex_count) noexcept {
    switch (prim) {
    case GxPrimKind::Quads:
        return (vertex_count / 4u) * 2u;
    case GxPrimKind::Triangles:
        return vertex_count / 3u;
    case GxPrimKind::TriangleStrip:
    case GxPrimKind::TriangleFan:
        return vertex_count >= 3u ? (vertex_count - 2u) : 0u;
    case GxPrimKind::Lines:
    case GxPrimKind::LineStrip:
    case GxPrimKind::Points:
    case GxPrimKind::Unknown:
        return 0u;
    }
    return 0u;
}

GxCelPassGuess VjMcpGxInspector::classify_cel_pass(const GxDrawCallInput& input) noexcept {
    if (input.projection_tag == GxProjTag::Ortho2D ||
        input.projection_tag == GxProjTag::FmvOrFixedCard) {
        if (input.blend_enabled && !input.depth_write && !input.has_texture &&
            input.primitive_type == GxPrimKind::Quads) {
            return GxCelPassGuess::VfxFilmOverlay;
        }
        return GxCelPassGuess::UiHud2D;
    }

    if (input.projection_tag == GxProjTag::Perspective3D) {
        // Viewtiful Joe extruded ink outline pass uses front-face culling (drawing backfaces)
        // typically without a diffuse texture and with 1 TEV stage.
        if (input.cull_mode == GxCullMode::Front && !input.has_texture && input.tev_stage_count <= 2u) {
            return GxCelPassGuess::BackfaceOutlineInk;
        }
        if (input.tev_stage_count >= 2u && input.has_texture) {
            return GxCelPassGuess::ToonRampShade;
        }
        return GxCelPassGuess::BaseColor3D;
    }
    return GxCelPassGuess::None;
}

void VjMcpGxInspector::push_anomaly(
    uint32_t draw_index,
    GxAnomalyKind kind,
    GxAnomalySeverity severity,
    int32_t row_index,
    const std::string& detail
) {
    if (kind == GxAnomalyKind::NanOrInfProjMatrixRow ||
        kind == GxAnomalyKind::NanOrInfPosMatrixRow) {
        active_.has_nan_matrix = true;
    }
    if (kind == GxAnomalyKind::Clipped2dHudOutsideSafeZone) {
        active_.has_clipped_2d_hud = true;
    }
    if (active_.anomalies.size() >= kMaxAnomaliesPerFrame) {
        return;
    }
    GxAnomalyRecord rec;
    rec.draw_index = draw_index;
    rec.kind       = kind;
    rec.severity   = severity;
    rec.row_index  = row_index;
    rec.detail     = detail;
    active_.anomalies.push_back(std::move(rec));
}

void VjMcpGxInspector::inspect_anomalies(
    uint32_t draw_index,
    const GxDrawCallInput& input,
    uint32_t& out_local_count
) {
    out_local_count = 0u;

    // 1) Zero-vertex draw
    if (input.vertex_count == 0u) {
        push_anomaly(draw_index, GxAnomalyKind::ZeroVertexDraw, GxAnomalySeverity::Warning, -1,
                     "draw call emitted with 0 vertices");
        ++out_local_count;
    }

    // 2) TEV stage count bounds (Flipper hardware supports 1..16 TEV stages)
    if (input.tev_stage_count == 0u || input.tev_stage_count > 16u) {
        push_anomaly(draw_index, GxAnomalyKind::TevStageOutOfRange, GxAnomalySeverity::Error, -1,
                     "tev_stage_count=" + std::to_string(input.tev_stage_count) + " outside [1, 16]");
        ++out_local_count;
    }

    // 3) NaN/Inf inspection across all 4 rows of projection matrix
    for (int32_t row = 0; row < 4; ++row) {
        bool bad_row = false;
        for (int32_t col = 0; col < 4; ++col) {
            const float val = input.proj_mtx[static_cast<size_t>(row * 4 + col)];
            if (!std::isfinite(val)) {
                bad_row = true;
                break;
            }
        }
        if (bad_row) {
            push_anomaly(draw_index, GxAnomalyKind::NanOrInfProjMatrixRow, GxAnomalySeverity::Error, row,
                         "non-finite value detected in proj_mtx row " + std::to_string(row));
            ++out_local_count;
        }
    }

    // 4) NaN/Inf inspection across all 3 rows of optional modelview/pos matrix
    if (input.has_pos_mtx) {
        for (int32_t row = 0; row < 3; ++row) {
            bool bad_row = false;
            for (int32_t col = 0; col < 4; ++col) {
                const float val = input.pos_mtx[static_cast<size_t>(row * 4 + col)];
                if (!std::isfinite(val)) {
                    bad_row = true;
                    break;
                }
            }
            if (bad_row) {
                push_anomaly(draw_index, GxAnomalyKind::NanOrInfPosMatrixRow, GxAnomalySeverity::Error, row,
                             "non-finite value detected in pos_mtx row " + std::to_string(row));
                ++out_local_count;
            }
        }
    }

    // 5) Viewport & Scissor sanity
    const bool vp_non_finite =
        !std::isfinite(input.viewport.x) || !std::isfinite(input.viewport.y) ||
        !std::isfinite(input.viewport.width) || !std::isfinite(input.viewport.height) ||
        !std::isfinite(input.viewport.near_z) || !std::isfinite(input.viewport.far_z);
    if (vp_non_finite || input.viewport.width <= 0.0f || input.viewport.height <= 0.0f ||
        input.scissor.width <= 0 || input.scissor.height <= 0) {
        push_anomaly(draw_index, GxAnomalyKind::InvalidViewportOrScissor, GxAnomalySeverity::Error, -1,
                     "viewport or scissor has non-positive or non-finite dimensions");
        ++out_local_count;
    }

    // 6) Projection parameter degeneracy
    if (input.projection_tag == GxProjTag::Ortho2D) {
        const auto& ob = input.ortho_bounds;
        if (!std::isfinite(ob.left) || !std::isfinite(ob.right) ||
            !std::isfinite(ob.top) || !std::isfinite(ob.bottom) ||
            std::fabs(ob.right - ob.left) < 1e-4f || std::fabs(ob.bottom - ob.top) < 1e-4f) {
            push_anomaly(draw_index, GxAnomalyKind::DegenerateProjection, GxAnomalySeverity::Error, -1,
                         "degenerate 2D orthographic bounds");
            ++out_local_count;
        }
    } else if (input.projection_tag == GxProjTag::Perspective3D) {
        const auto& pb = input.persp_bounds;
        if (!std::isfinite(pb.fovy_deg) || !std::isfinite(pb.aspect) ||
            !std::isfinite(pb.near_z) || !std::isfinite(pb.far_z) ||
            pb.fovy_deg <= 0.0f || pb.fovy_deg >= 180.0f ||
            pb.aspect <= 0.0f || pb.near_z <= 0.0f || pb.far_z <= pb.near_z) {
            push_anomaly(draw_index, GxAnomalyKind::DegenerateProjection, GxAnomalySeverity::Error, -1,
                         "degenerate 3D perspective parameters");
            ++out_local_count;
        }
    }

    // 7) 2D HUD safe-zone & scissor clipping check
    if (input.projection_tag == GxProjTag::Ortho2D && input.hud_bounds_2d.valid) {
        const auto& hb = input.hud_bounds_2d;
        const bool hb_finite =
            std::isfinite(hb.min_x) && std::isfinite(hb.max_x) &&
            std::isfinite(hb.min_y) && std::isfinite(hb.max_y);
        if (!hb_finite) {
            push_anomaly(draw_index, GxAnomalyKind::Clipped2dHudOutsideSafeZone, GxAnomalySeverity::Error, -1,
                         "2D HUD bounds contain non-finite coordinates");
            ++out_local_count;
        } else {
            const bool outside_safe =
                hb.min_x < active_.safe_zone.left ||
                hb.max_x > active_.safe_zone.right ||
                hb.min_y < active_.safe_zone.top ||
                hb.max_y > active_.safe_zone.bottom;

            const float sc_left   = static_cast<float>(input.scissor.x);
            const float sc_top    = static_cast<float>(input.scissor.y);
            const float sc_right  = static_cast<float>(input.scissor.x + input.scissor.width);
            const float sc_bottom = static_cast<float>(input.scissor.y + input.scissor.height);
            const bool clipped_by_scissor =
                hb.min_x < sc_left || hb.max_x > sc_right ||
                hb.min_y < sc_top  || hb.max_y > sc_bottom;

            if (outside_safe || clipped_by_scissor) {
                std::ostringstream msg;
                msg << std::fixed << std::setprecision(1)
                    << "2D HUD [" << hb.min_x << "," << hb.min_y << "]-["
                    << hb.max_x << "," << hb.max_y << "] ";
                if (outside_safe && clipped_by_scissor) {
                    msg << "exceeds safe zone and is clipped by scissor";
                } else if (outside_safe) {
                    msg << "exceeds safe zone [" << active_.safe_zone.left << ","
                        << active_.safe_zone.top << "]-[" << active_.safe_zone.right
                        << "," << active_.safe_zone.bottom << "]";
                } else {
                    msg << "is clipped by scissor [" << input.scissor.x << ","
                        << input.scissor.y << "," << input.scissor.width << "x"
                        << input.scissor.height << "]";
                }
                push_anomaly(draw_index, GxAnomalyKind::Clipped2dHudOutsideSafeZone,
                             GxAnomalySeverity::Warning, -1, msg.str());
                ++out_local_count;
            }
        }
    }
}

void VjMcpGxInspector::record_draw_call(const GxDrawCallInput& input) {
    if (!in_frame_) {
        begin_frame(0u);
    }

    const uint32_t draw_idx = active_.total_draws++;
    const uint32_t tris     = estimate_triangle_count(input.primitive_type, input.vertex_count);
    const GxCelPassGuess cel = classify_cel_pass(input);

    active_.total_vertices  += input.vertex_count;
    active_.total_triangles += tris;
    if (input.projection_tag == GxProjTag::Ortho2D ||
        input.projection_tag == GxProjTag::FmvOrFixedCard) {
        ++active_.draws_2d;
    } else if (input.projection_tag == GxProjTag::Perspective3D ||
               input.projection_tag == GxProjTag::ShadowOrLight ||
               input.projection_tag == GxProjTag::ReflectionOrMirrored) {
        ++active_.draws_3d;
    }
    if (cel == GxCelPassGuess::BackfaceOutlineInk) {
        ++active_.cel_outline_draws;
    }

    if (input.has_texture && input.texture_hash != 0ull) {
        if (std::find(active_tex_hashes_.begin(), active_tex_hashes_.end(), input.texture_hash) ==
            active_tex_hashes_.end()) {
            active_tex_hashes_.push_back(input.texture_hash);
            active_.unique_texture_count = static_cast<uint32_t>(active_tex_hashes_.size());
        }
    }

    uint32_t local_anomalies = 0u;
    inspect_anomalies(draw_idx, input, local_anomalies);

    if (active_.draws.size() >= max_draws_per_frame_) {
        ++active_.dropped_draws;
        return;
    }

    GxDrawCallSummary summary;
    summary.draw_index      = draw_idx;
    summary.primitive_type  = input.primitive_type;
    summary.vertex_count    = input.vertex_count;
    summary.triangle_count  = tris;
    summary.projection_tag  = input.projection_tag;
    summary.ortho_bounds    = input.ortho_bounds;
    summary.persp_bounds    = input.persp_bounds;
    summary.viewport        = input.viewport;
    summary.scissor         = input.scissor;
    summary.hud_bounds_2d   = input.hud_bounds_2d;
    summary.cel_pass_guess  = cel;
    summary.tev_stage_count = input.tev_stage_count;
    summary.has_texture     = input.has_texture;
    summary.texture_hash    = input.texture_hash;
    summary.texture_width   = input.texture_width;
    summary.texture_height  = input.texture_height;
    summary.anomaly_count   = local_anomalies;
    active_.draws.push_back(summary);
}

void VjMcpGxInspector::end_frame() {
    if (!in_frame_) {
        return;
    }
    in_frame_ = false;
    if (history_.size() >= kMaxFrameHistory) {
        history_.erase(history_.begin());
    }
    history_.push_back(active_);
}

const GxFrameCapture* VjMcpGxInspector::last_completed_frame() const noexcept {
    if (history_.empty()) {
        return nullptr;
    }
    return &history_.back();
}

const char* VjMcpGxInspector::prim_kind_name(GxPrimKind prim) noexcept {
    switch (prim) {
    case GxPrimKind::Quads:         return "QUADS";
    case GxPrimKind::Triangles:     return "TRIANGLES";
    case GxPrimKind::TriangleStrip: return "TRIANGLE_STRIP";
    case GxPrimKind::TriangleFan:   return "TRIANGLE_FAN";
    case GxPrimKind::Lines:         return "LINES";
    case GxPrimKind::LineStrip:     return "LINE_STRIP";
    case GxPrimKind::Points:        return "POINTS";
    case GxPrimKind::Unknown:       return "UNKNOWN";
    }
    return "UNKNOWN";
}

const char* VjMcpGxInspector::proj_tag_name(GxProjTag tag) noexcept {
    switch (tag) {
    case GxProjTag::Ortho2D:              return "ORTHO_2D";
    case GxProjTag::Perspective3D:        return "PERSP_3D";
    case GxProjTag::ShadowOrLight:        return "SHADOW_LIGHT";
    case GxProjTag::ReflectionOrMirrored: return "REFLECTION";
    case GxProjTag::FmvOrFixedCard:       return "FMV_FIXED_CARD";
    case GxProjTag::Unknown:              return "UNKNOWN";
    }
    return "UNKNOWN";
}

const char* VjMcpGxInspector::cel_pass_name(GxCelPassGuess pass) noexcept {
    switch (pass) {
    case GxCelPassGuess::None:               return "NONE";
    case GxCelPassGuess::BaseColor3D:        return "BASE_COLOR_3D";
    case GxCelPassGuess::BackfaceOutlineInk: return "BACKFACE_OUTLINE_INK";
    case GxCelPassGuess::ToonRampShade:      return "TOON_RAMP_SHADE";
    case GxCelPassGuess::VfxFilmOverlay:     return "VFX_FILM_OVERLAY";
    case GxCelPassGuess::UiHud2D:            return "UI_HUD_2D";
    }
    return "NONE";
}

const char* VjMcpGxInspector::anomaly_kind_name(GxAnomalyKind kind) noexcept {
    switch (kind) {
    case GxAnomalyKind::NanOrInfProjMatrixRow:       return "NAN_OR_INF_PROJ_MATRIX_ROW";
    case GxAnomalyKind::NanOrInfPosMatrixRow:        return "NAN_OR_INF_POS_MATRIX_ROW";
    case GxAnomalyKind::DegenerateProjection:        return "DEGENERATE_PROJECTION";
    case GxAnomalyKind::Clipped2dHudOutsideSafeZone: return "CLIPPED_2D_HUD_OUTSIDE_SAFE_ZONE";
    case GxAnomalyKind::InvalidViewportOrScissor:    return "INVALID_VIEWPORT_OR_SCISSOR";
    case GxAnomalyKind::ZeroVertexDraw:              return "ZERO_VERTEX_DRAW";
    case GxAnomalyKind::TevStageOutOfRange:          return "TEV_STAGE_OUT_OF_RANGE";
    }
    return "UNKNOWN";
}

const char* VjMcpGxInspector::anomaly_severity_name(GxAnomalySeverity sev) noexcept {
    return sev == GxAnomalySeverity::Error ? "ERROR" : "WARNING";
}

std::string VjMcpGxInspector::json_escape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 4u);
    for (const unsigned char c : s) {
        switch (c) {
        case '"':  out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20u) {
                char buf[8];
                std::snprintf(buf, sizeof(buf), "\\u%04X", static_cast<unsigned int>(c));
                out += buf;
            } else {
                out.push_back(static_cast<char>(c));
            }
            break;
        }
    }
    return out;
}

std::string VjMcpGxInspector::hex_u64(uint64_t val) {
    char buf[24];
    std::snprintf(buf, sizeof(buf), "0x%016llX", static_cast<unsigned long long>(val));
    return std::string(buf);
}

void VjMcpGxInspector::write_json_float(std::ostringstream& os, float v) {
    if (std::isfinite(v)) {
        os << v;
    } else {
        os << "null";
    }
}

std::string VjMcpGxInspector::export_summary_json(const GxFrameCapture& frame) {
    std::ostringstream os;
    os << std::fixed << std::setprecision(2);
    os << "{"
       << "\"frame_index\":" << frame.frame_index << ","
       << "\"target\":[" << frame.target_width << "," << frame.target_height << "],"
       << "\"total_draws\":" << frame.total_draws << ","
       << "\"recorded_draws\":" << frame.draws.size() << ","
       << "\"dropped_draws\":" << frame.dropped_draws << ","
       << "\"draws_3d\":" << frame.draws_3d << ","
       << "\"draws_2d\":" << frame.draws_2d << ","
       << "\"cel_outline_draws\":" << frame.cel_outline_draws << ","
       << "\"total_vertices\":" << frame.total_vertices << ","
       << "\"total_triangles\":" << frame.total_triangles << ","
       << "\"unique_texture_count\":" << frame.unique_texture_count << ","
       << "\"anomaly_count\":" << frame.anomalies.size() << ","
       << "\"has_nan_matrix\":" << (frame.has_nan_matrix ? "true" : "false") << ","
       << "\"has_clipped_2d_hud\":" << (frame.has_clipped_2d_hud ? "true" : "false")
       << "}";
    return os.str();
}

std::string VjMcpGxInspector::export_frame_json(
    const GxFrameCapture& frame,
    size_t max_draws,
    size_t max_anomalies
) {
    std::ostringstream os;
    os << std::fixed << std::setprecision(3);
    os << "{"
       << "\"frame_index\":" << frame.frame_index << ","
       << "\"target\":[" << frame.target_width << "," << frame.target_height << "],"
       << "\"safe_zone\":[" << frame.safe_zone.left << "," << frame.safe_zone.top << ","
                            << frame.safe_zone.right << "," << frame.safe_zone.bottom << "],"
       << "\"total_draws\":" << frame.total_draws << ","
       << "\"recorded_draws\":" << frame.draws.size() << ","
       << "\"dropped_draws\":" << frame.dropped_draws << ","
       << "\"draws_3d\":" << frame.draws_3d << ","
       << "\"draws_2d\":" << frame.draws_2d << ","
       << "\"cel_outline_draws\":" << frame.cel_outline_draws << ","
       << "\"total_vertices\":" << frame.total_vertices << ","
       << "\"total_triangles\":" << frame.total_triangles << ","
       << "\"unique_texture_count\":" << frame.unique_texture_count << ","
       << "\"has_nan_matrix\":" << (frame.has_nan_matrix ? "true" : "false") << ","
       << "\"has_clipped_2d_hud\":" << (frame.has_clipped_2d_hud ? "true" : "false") << ","
       << "\"anomalies\":[";

    const size_t anom_limit = std::min(frame.anomalies.size(), max_anomalies);
    for (size_t i = 0u; i < anom_limit; ++i) {
        const auto& a = frame.anomalies[i];
        if (i > 0u) {
            os << ",";
        }
        os << "{"
           << "\"draw_index\":" << a.draw_index << ","
           << "\"kind\":\"" << anomaly_kind_name(a.kind) << "\","
           << "\"severity\":\"" << anomaly_severity_name(a.severity) << "\","
           << "\"row_index\":" << a.row_index << ","
           << "\"detail\":\"" << json_escape(a.detail) << "\""
           << "}";
    }
    os << "],\"draws\":[";

    const size_t draw_limit = std::min(frame.draws.size(), max_draws);
    for (size_t i = 0u; i < draw_limit; ++i) {
        const auto& d = frame.draws[i];
        if (i > 0u) {
            os << ",";
        }
        os << "{"
           << "\"index\":" << d.draw_index << ","
           << "\"prim\":\"" << prim_kind_name(d.primitive_type) << "\","
           << "\"vtx_count\":" << d.vertex_count << ","
           << "\"tri_count\":" << d.triangle_count << ","
           << "\"proj_tag\":\"" << proj_tag_name(d.projection_tag) << "\","
           << "\"cel_pass\":\"" << cel_pass_name(d.cel_pass_guess) << "\","
           << "\"tev_stages\":" << static_cast<uint32_t>(d.tev_stage_count) << ","
           << "\"tex_hash\":\"" << hex_u64(d.texture_hash) << "\","
           << "\"anomaly_count\":" << d.anomaly_count << ",";
        if (d.projection_tag == GxProjTag::Ortho2D || d.projection_tag == GxProjTag::FmvOrFixedCard) {
            os << "\"ortho\":[";
            write_json_float(os, d.ortho_bounds.left);   os << ",";
            write_json_float(os, d.ortho_bounds.right);  os << ",";
            write_json_float(os, d.ortho_bounds.top);    os << ",";
            write_json_float(os, d.ortho_bounds.bottom);
            os << "]";
        } else {
            os << "\"persp\":{\"fovy\":";
            write_json_float(os, d.persp_bounds.fovy_deg);
            os << ",\"aspect\":";
            write_json_float(os, d.persp_bounds.aspect);
            os << ",\"near\":";
            write_json_float(os, d.persp_bounds.near_z);
            os << ",\"far\":";
            write_json_float(os, d.persp_bounds.far_z);
            os << ",\"widened\":" << (d.persp_bounds.widened ? "true" : "false") << "}";
        }
        os << "}";
    }
    os << "]}";
    return os.str();
}

} // namespace vj::mcp

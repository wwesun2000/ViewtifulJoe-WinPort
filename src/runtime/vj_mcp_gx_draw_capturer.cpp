#include "vj_mcp_gx_draw_capturer.hpp"

#include <cmath>
#include <cstdio>

namespace vj::mcp {

VjMcpGxDrawCapturer::VjMcpGxDrawCapturer(
    size_t max_draws_per_frame,
    size_t max_frame_history
)
    : max_draws_per_frame_(max_draws_per_frame > 0u ? max_draws_per_frame : 1u),
      max_frame_history_(max_frame_history > 0u ? max_frame_history : 1u) {}

void VjMcpGxDrawCapturer::reset() noexcept {
    capturing_    = false;
    active_frame_ = {};
    history_.clear();
}

bool VjMcpGxDrawCapturer::begin_frame(uint32_t frame_index, std::string& out_err) {
    out_err.clear();
    if (capturing_) {
        out_err = "frame capture already in progress";
        return false;
    }
    capturing_ = true;
    active_frame_ = {};
    active_frame_.summary.frame_index = frame_index;
    return true;
}

bool VjMcpGxDrawCapturer::capture_draw(const DrawCapInput& input, std::string& out_err) {
    out_err.clear();
    if (!capturing_) {
        out_err = "no active frame capture";
        return false;
    }
    if (input.tev_stage_count == 0u || input.tev_stage_count > 16u) {
        out_err = "tev_stage_count must be in [1, 16]";
        return false;
    }

    auto& sum = active_frame_.summary;
    const uint32_t draw_idx = sum.total_draws;
    sum.total_draws += 1u;
    sum.total_vertices += static_cast<uint64_t>(input.vertex_count);

    switch (input.matrix_class) {
        case DrawCapMatrixClass::Persp3D: sum.draws_3d_persp += 1u; break;
        case DrawCapMatrixClass::Ortho2D: sum.draws_2d_ortho += 1u; break;
        case DrawCapMatrixClass::FmvQuad: sum.draws_fmv_quad += 1u; break;
        default: break;
    }
    if (input.blend_flags.blend_enable) {
        sum.blended_draws += 1u;
    }
    if (input.tev_stage_count > sum.peak_tev_stages) {
        sum.peak_tev_stages = input.tev_stage_count;
    }

    if (active_frame_.draws.size() >= max_draws_per_frame_) {
        sum.dropped_draws += 1u;
        return true;
    }

    DrawCapSnapshot snap{};
    snap.draw_index      = draw_idx;
    snap.frame_index     = sum.frame_index;
    snap.matrix_class    = input.matrix_class;
    snap.tev_stage_count = input.tev_stage_count;
    snap.blend_flags     = input.blend_flags;
    snap.vertex_count    = input.vertex_count;
    snap.viewport        = input.viewport;
    snap.texture_hash    = input.texture_hash;
    snap.label           = input.label;
    active_frame_.draws.push_back(snap);
    return true;
}

bool VjMcpGxDrawCapturer::end_frame(std::string& out_err) {
    out_err.clear();
    if (!capturing_) {
        out_err = "no active frame capture to end";
        return false;
    }
    capturing_ = false;
    if (history_.size() >= max_frame_history_) {
        history_.erase(history_.begin());
    }
    history_.push_back(active_frame_);
    active_frame_ = {};
    return true;
}

const DrawCapFrameRecord* VjMcpGxDrawCapturer::last_completed_frame() const noexcept {
    if (history_.empty()) {
        return nullptr;
    }
    return &history_.back();
}

const DrawCapFrameRecord* VjMcpGxDrawCapturer::find_completed_frame(uint32_t frame_index) const noexcept {
    for (auto it = history_.rbegin(); it != history_.rend(); ++it) {
        if (it->summary.frame_index == frame_index) {
            return &(*it);
        }
    }
    return nullptr;
}

std::vector<DrawCapSnapshot> VjMcpGxDrawCapturer::filter_draws(
    const DrawCapFrameRecord& frame,
    const DrawCapFilter& filter
) {
    std::vector<DrawCapSnapshot> out;
    for (const auto& d : frame.draws) {
        if (filter.matrix_class.has_value() && d.matrix_class != *filter.matrix_class) {
            continue;
        }
        if (d.tev_stage_count < filter.min_tev_stages) {
            continue;
        }
        if (d.vertex_count < filter.min_vertices) {
            continue;
        }
        if (filter.require_blend_enabled && !d.blend_flags.blend_enable) {
            continue;
        }
        out.push_back(d);
        if (filter.max_results > 0u && out.size() >= filter.max_results) {
            break;
        }
    }
    return out;
}

std::string VjMcpGxDrawCapturer::matrix_class_to_string(DrawCapMatrixClass cls) noexcept {
    switch (cls) {
        case DrawCapMatrixClass::Persp3D: return "3D_Persp";
        case DrawCapMatrixClass::Ortho2D: return "2D_Ortho";
        case DrawCapMatrixClass::FmvQuad: return "FMV_Quad";
        default:                          return "Unknown";
    }
}

std::string VjMcpGxDrawCapturer::export_summary_json(const DrawCapBucketSummary& summary) {
    std::string out;
    out.reserve(256u);
    out += "{";
    out += "\"frame_index\":" + std::to_string(summary.frame_index) + ",";
    out += "\"total_draws\":" + std::to_string(summary.total_draws) + ",";
    out += "\"dropped_draws\":" + std::to_string(summary.dropped_draws) + ",";
    out += "\"draws_3d_persp\":" + std::to_string(summary.draws_3d_persp) + ",";
    out += "\"draws_2d_ortho\":" + std::to_string(summary.draws_2d_ortho) + ",";
    out += "\"draws_fmv_quad\":" + std::to_string(summary.draws_fmv_quad) + ",";
    out += "\"blended_draws\":" + std::to_string(summary.blended_draws) + ",";
    out += "\"peak_tev_stages\":" + std::to_string(static_cast<unsigned int>(summary.peak_tev_stages)) + ",";
    out += "\"total_vertices\":" + std::to_string(summary.total_vertices);
    out += "}";
    return out;
}

std::string VjMcpGxDrawCapturer::export_filtered_json(
    const DrawCapFrameRecord& frame,
    const DrawCapFilter& filter
) {
    const std::vector<DrawCapSnapshot> matched = filter_draws(frame, filter);
    std::string out;
    out.reserve(320u + matched.size() * 240u);
    out += "{";
    out += "\"summary\":" + export_summary_json(frame.summary) + ",";
    out += "\"matched_count\":" + std::to_string(matched.size()) + ",";
    out += "\"draws\":[";
    for (size_t i = 0u; i < matched.size(); ++i) {
        const auto& d = matched[i];
        if (i > 0u) {
            out += ",";
        }
        out += "{";
        out += "\"draw_index\":" + std::to_string(d.draw_index) + ",";
        out += "\"frame_index\":" + std::to_string(d.frame_index) + ",";
        out += "\"matrix_class\":\"" + matrix_class_to_string(d.matrix_class) + "\",";
        out += "\"tev_stage_count\":" + std::to_string(static_cast<unsigned int>(d.tev_stage_count)) + ",";
        out += "\"vertex_count\":" + std::to_string(d.vertex_count) + ",";
        out += "\"blend_flags\":{";
        out += "\"blend_enable\":" + std::string(d.blend_flags.blend_enable ? "true" : "false") + ",";
        out += "\"depth_test\":" + std::string(d.blend_flags.depth_test ? "true" : "false") + ",";
        out += "\"depth_write\":" + std::string(d.blend_flags.depth_write ? "true" : "false") + ",";
        out += "\"alpha_test\":" + std::string(d.blend_flags.alpha_test ? "true" : "false") + ",";
        out += "\"src_factor\":" + std::to_string(static_cast<unsigned int>(d.blend_flags.src_factor)) + ",";
        out += "\"dst_factor\":" + std::to_string(static_cast<unsigned int>(d.blend_flags.dst_factor));
        out += "},";
        out += "\"viewport\":{";
        out += "\"x\":" + format_float(d.viewport.x) + ",";
        out += "\"y\":" + format_float(d.viewport.y) + ",";
        out += "\"width\":" + format_float(d.viewport.width) + ",";
        out += "\"height\":" + format_float(d.viewport.height) + ",";
        out += "\"min_depth\":" + format_float(d.viewport.min_depth) + ",";
        out += "\"max_depth\":" + format_float(d.viewport.max_depth);
        out += "},";
        out += "\"texture_hash\":\"" + format_hex_u64(d.texture_hash) + "\",";
        out += "\"label\":\"" + json_escape(d.label) + "\"";
        out += "}";
    }
    out += "]}";
    return out;
}

std::string VjMcpGxDrawCapturer::json_escape(std::string_view raw) {
    std::string out;
    out.reserve(raw.size() + 8u);
    for (const char ch : raw) {
        switch (ch) {
            case '\"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b";  break;
            case '\f': out += "\\f";  break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default: {
                const unsigned char uch = static_cast<unsigned char>(ch);
                if (uch < 0x20u) {
                    char buf[8]{};
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(uch));
                    out += buf;
                } else {
                    out.push_back(ch);
                }
                break;
            }
        }
    }
    return out;
}

std::string VjMcpGxDrawCapturer::format_hex_u64(uint64_t val) {
    char buf[24]{};
    std::snprintf(buf, sizeof(buf), "0x%016llX", static_cast<unsigned long long>(val));
    return std::string(buf);
}

std::string VjMcpGxDrawCapturer::format_float(float val) {
    if (!std::isfinite(val)) {
        return "0.0";
    }
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%.3f", static_cast<double>(val));
    return std::string(buf);
}

} // namespace vj::mcp

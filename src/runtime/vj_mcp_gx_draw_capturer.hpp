#pragma once

// ============================================================================
// Viewtiful Joe WinPort — MCP Per-Frame GX Drawcall & Matrix Classification Capturer
// Standalone C++20, zero external JSON deps, zero Win32 header dependency.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vj::mcp {

enum class DrawCapMatrixClass : uint8_t {
    Persp3D = 0u,
    Ortho2D = 1u,
    FmvQuad = 2u
};

struct DrawCapViewport {
    float x         = 0.0f;
    float y         = 0.0f;
    float width     = 640.0f;
    float height    = 480.0f;
    float min_depth = 0.0f;
    float max_depth = 1.0f;
};

struct DrawCapBlendFlags {
    bool    blend_enable = false;
    bool    depth_test   = true;
    bool    depth_write  = true;
    bool    alpha_test   = false;
    uint8_t src_factor   = 4u;
    uint8_t dst_factor   = 5u;
};

struct DrawCapInput {
    DrawCapMatrixClass matrix_class    = DrawCapMatrixClass::Persp3D;
    uint8_t            tev_stage_count = 1u;
    DrawCapBlendFlags  blend_flags{};
    uint32_t           vertex_count    = 0u;
    DrawCapViewport    viewport{};
    uint64_t           texture_hash    = 0ull;
    std::string        label;
};

struct DrawCapSnapshot {
    uint32_t           draw_index      = 0u;
    uint32_t           frame_index     = 0u;
    DrawCapMatrixClass matrix_class    = DrawCapMatrixClass::Persp3D;
    uint8_t            tev_stage_count = 1u;
    DrawCapBlendFlags  blend_flags{};
    uint32_t           vertex_count    = 0u;
    DrawCapViewport    viewport{};
    uint64_t           texture_hash    = 0ull;
    std::string        label;
};

struct DrawCapFilter {
    std::optional<DrawCapMatrixClass> matrix_class;
    uint8_t                           min_tev_stages        = 0u;
    uint32_t                          min_vertices          = 0u;
    bool                              require_blend_enabled = false;
    size_t                            max_results           = 0u; // 0 = no limit
};

struct DrawCapBucketSummary {
    uint32_t frame_index     = 0u;
    uint32_t total_draws     = 0u;
    uint32_t dropped_draws   = 0u;
    uint32_t draws_3d_persp  = 0u;
    uint32_t draws_2d_ortho  = 0u;
    uint32_t draws_fmv_quad  = 0u;
    uint32_t blended_draws   = 0u;
    uint8_t  peak_tev_stages = 0u;
    uint64_t total_vertices  = 0ull;
};

struct DrawCapFrameRecord {
    DrawCapBucketSummary         summary{};
    std::vector<DrawCapSnapshot> draws;
};

class VjMcpGxDrawCapturer {
public:
    static constexpr size_t kDefaultMaxDrawsPerFrame = 1024u;
    static constexpr size_t kDefaultMaxFrameHistory  = 16u;

    explicit VjMcpGxDrawCapturer(
        size_t max_draws_per_frame = kDefaultMaxDrawsPerFrame,
        size_t max_frame_history   = kDefaultMaxFrameHistory
    );

    void reset() noexcept;

    // Frame isolation lifecycle
    bool begin_frame(uint32_t frame_index, std::string& out_err);
    bool capture_draw(const DrawCapInput& input, std::string& out_err);
    bool end_frame(std::string& out_err);

    [[nodiscard]] bool is_capturing() const noexcept { return capturing_; }
    [[nodiscard]] const DrawCapFrameRecord& active_frame() const noexcept { return active_frame_; }
    [[nodiscard]] const DrawCapFrameRecord* last_completed_frame() const noexcept;
    [[nodiscard]] const DrawCapFrameRecord* find_completed_frame(uint32_t frame_index) const noexcept;
    [[nodiscard]] const std::vector<DrawCapFrameRecord>& completed_frames() const noexcept {
        return history_;
    }

    // Filtering & JSON export
    [[nodiscard]] static std::vector<DrawCapSnapshot> filter_draws(
        const DrawCapFrameRecord& frame,
        const DrawCapFilter& filter
    );
    [[nodiscard]] static std::string matrix_class_to_string(DrawCapMatrixClass cls) noexcept;
    [[nodiscard]] static std::string export_summary_json(const DrawCapBucketSummary& summary);
    [[nodiscard]] static std::string export_filtered_json(
        const DrawCapFrameRecord& frame,
        const DrawCapFilter& filter
    );

private:
    static std::string json_escape(std::string_view raw);
    static std::string format_hex_u64(uint64_t val);
    static std::string format_float(float val);

    size_t                          max_draws_per_frame_ = kDefaultMaxDrawsPerFrame;
    size_t                          max_frame_history_   = kDefaultMaxFrameHistory;
    bool                            capturing_           = false;
    DrawCapFrameRecord              active_frame_{};
    std::vector<DrawCapFrameRecord> history_;
};

} // namespace vj::mcp

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace vj::mcp {

enum class GxPrimKind : uint8_t {
    Unknown       = 0x00u,
    Quads         = 0x80u,
    Triangles     = 0x90u,
    TriangleStrip = 0x98u,
    TriangleFan   = 0xA0u,
    Lines         = 0xA8u,
    LineStrip     = 0xB0u,
    Points        = 0xB8u
};

enum class GxProjTag : uint8_t {
    Ortho2D              = 0u,
    Perspective3D        = 1u,
    ShadowOrLight        = 2u,
    ReflectionOrMirrored = 3u,
    FmvOrFixedCard       = 4u,
    Unknown              = 5u
};

enum class GxCelPassGuess : uint8_t {
    None              = 0u,
    BaseColor3D       = 1u,
    BackfaceOutlineInk = 2u,
    ToonRampShade     = 3u,
    VfxFilmOverlay    = 4u,
    UiHud2D           = 5u
};

enum class GxCullMode : uint8_t {
    None  = 0u,
    Front = 1u,
    Back  = 2u,
    All   = 3u
};

enum class GxAnomalyKind : uint8_t {
    NanOrInfProjMatrixRow      = 0u,
    NanOrInfPosMatrixRow       = 1u,
    DegenerateProjection       = 2u,
    Clipped2dHudOutsideSafeZone = 3u,
    InvalidViewportOrScissor   = 4u,
    ZeroVertexDraw             = 5u,
    TevStageOutOfRange         = 6u
};

enum class GxAnomalySeverity : uint8_t {
    Warning = 0u,
    Error   = 1u
};

struct GxViewportRect {
    float x      = 0.0f;
    float y      = 0.0f;
    float width  = 640.0f;
    float height = 480.0f;
    float near_z = 0.0f;
    float far_z  = 1.0f;
};

struct GxScissorRect {
    int32_t x      = 0;
    int32_t y      = 0;
    int32_t width  = 640;
    int32_t height = 480;
};

struct GxOrthoBounds {
    float left   = 0.0f;
    float right  = 640.0f;
    float top    = 0.0f;
    float bottom = 480.0f;
    float near_z = 0.0f;
    float far_z  = 1.0f;
};

struct GxPerspBounds {
    float fovy_deg = 45.0f;
    float aspect   = 4.0f / 3.0f;
    float near_z   = 1.0f;
    float far_z    = 10000.0f;
    bool  widened  = false;
};

struct GxBounds2D {
    bool  valid = false;
    float min_x = 0.0f;
    float max_x = 0.0f;
    float min_y = 0.0f;
    float max_y = 0.0f;
};

struct GxSafeZone2D {
    float left   = 16.0f;
    float right  = 624.0f;
    float top    = 12.0f;
    float bottom = 468.0f;
};

struct GxDrawCallInput {
    GxPrimKind               primitive_type  = GxPrimKind::Triangles;
    uint32_t                 vertex_count    = 0u;
    GxProjTag                projection_tag  = GxProjTag::Unknown;
    GxOrthoBounds            ortho_bounds{};
    GxPerspBounds            persp_bounds{};
    std::array<float, 16>    proj_mtx{
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f
    };
    bool                     has_pos_mtx     = false;
    std::array<float, 12>    pos_mtx{
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f
    };
    GxViewportRect           viewport{};
    GxScissorRect            scissor{};
    GxBounds2D               hud_bounds_2d{};
    GxCullMode               cull_mode       = GxCullMode::Back;
    bool                     blend_enabled   = false;
    bool                     depth_write     = true;
    uint8_t                  tev_stage_count = 1u;
    bool                     has_texture     = false;
    uint64_t                 texture_hash    = 0ull;
    uint16_t                 texture_width   = 0u;
    uint16_t                 texture_height  = 0u;
};

struct GxAnomalyRecord {
    uint32_t          draw_index = 0u;
    GxAnomalyKind     kind       = GxAnomalyKind::ZeroVertexDraw;
    GxAnomalySeverity severity   = GxAnomalySeverity::Warning;
    int32_t           row_index  = -1; // 0..3 for proj_mtx, 0..2 for pos_mtx, -1 if N/A
    std::string       detail;
};

struct GxDrawCallSummary {
    uint32_t       draw_index      = 0u;
    GxPrimKind     primitive_type  = GxPrimKind::Unknown;
    uint32_t       vertex_count    = 0u;
    uint32_t       triangle_count  = 0u;
    GxProjTag      projection_tag  = GxProjTag::Unknown;
    GxOrthoBounds  ortho_bounds{};
    GxPerspBounds  persp_bounds{};
    GxViewportRect viewport{};
    GxScissorRect  scissor{};
    GxBounds2D     hud_bounds_2d{};
    GxCelPassGuess cel_pass_guess  = GxCelPassGuess::None;
    uint8_t        tev_stage_count = 1u;
    bool           has_texture     = false;
    uint64_t       texture_hash    = 0ull;
    uint16_t       texture_width   = 0u;
    uint16_t       texture_height  = 0u;
    uint32_t       anomaly_count   = 0u;
};

struct GxFrameCapture {
    uint32_t                       frame_index           = 0u;
    float                          target_width          = 640.0f;
    float                          target_height         = 480.0f;
    GxSafeZone2D                   safe_zone{};
    uint32_t                       total_draws           = 0u;
    uint32_t                       dropped_draws         = 0u;
    uint32_t                       draws_3d              = 0u;
    uint32_t                       draws_2d              = 0u;
    uint32_t                       cel_outline_draws     = 0u;
    uint64_t                       total_vertices        = 0ull;
    uint64_t                       total_triangles       = 0ull;
    uint32_t                       unique_texture_count  = 0u;
    bool                           has_nan_matrix        = false;
    bool                           has_clipped_2d_hud    = false;
    std::vector<GxDrawCallSummary> draws;
    std::vector<GxAnomalyRecord>   anomalies;
};

class VjMcpGxInspector {
public:
    static constexpr size_t kDefaultMaxDrawsPerFrame = 512u;
    static constexpr size_t kHardMaxDrawsPerFrame    = 4096u;
    static constexpr size_t kMaxAnomaliesPerFrame    = 256u;
    static constexpr size_t kMaxFrameHistory         = 8u;

    explicit VjMcpGxInspector(size_t max_draws_per_frame = kDefaultMaxDrawsPerFrame);

    void set_max_draws_per_frame(size_t limit) noexcept;
    size_t max_draws_per_frame() const noexcept { return max_draws_per_frame_; }

    void set_safe_zone_2d(const GxSafeZone2D& zone) noexcept { safe_zone_ = zone; }
    GxSafeZone2D safe_zone_2d() const noexcept { return safe_zone_; }

    void reset();

    // Read-only frame capture lifecycle
    void begin_frame(uint32_t frame_index, float target_width = 640.0f, float target_height = 480.0f);
    void record_draw_call(const GxDrawCallInput& input);
    void end_frame();

    bool frame_in_progress() const noexcept { return in_frame_; }
    const GxFrameCapture& active_frame() const noexcept { return active_; }
    const GxFrameCapture* last_completed_frame() const noexcept;
    const std::vector<GxFrameCapture>& frame_history() const noexcept { return history_; }

    // Pure classification & estimation helpers
    static uint32_t estimate_triangle_count(GxPrimKind prim, uint32_t vertex_count) noexcept;
    static GxCelPassGuess classify_cel_pass(const GxDrawCallInput& input) noexcept;
    static const char* prim_kind_name(GxPrimKind prim) noexcept;
    static const char* proj_tag_name(GxProjTag tag) noexcept;
    static const char* cel_pass_name(GxCelPassGuess pass) noexcept;
    static const char* anomaly_kind_name(GxAnomalyKind kind) noexcept;
    static const char* anomaly_severity_name(GxAnomalySeverity sev) noexcept;

    // Crisp JSON report exporters for MCP tools
    static std::string export_frame_json(
        const GxFrameCapture& frame,
        size_t max_draws = 128u,
        size_t max_anomalies = 64u
    );
    static std::string export_summary_json(const GxFrameCapture& frame);

private:
    void push_anomaly(
        uint32_t draw_index,
        GxAnomalyKind kind,
        GxAnomalySeverity severity,
        int32_t row_index,
        const std::string& detail
    );
    void inspect_anomalies(uint32_t draw_index, const GxDrawCallInput& input, uint32_t& out_local_count);

    static std::string json_escape(const std::string& s);
    static std::string hex_u64(uint64_t val);
    static void write_json_float(std::ostringstream& os, float v);

    size_t                      max_draws_per_frame_ = kDefaultMaxDrawsPerFrame;
    GxSafeZone2D                safe_zone_{};
    bool                        in_frame_            = false;
    GxFrameCapture              active_{};
    std::vector<uint64_t>       active_tex_hashes_;
    std::vector<GxFrameCapture> history_;
};

} // namespace vj::mcp

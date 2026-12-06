#pragma once

#include "vj_ppc_runtime.hpp"

#ifdef VJ_HAS_GFX
#include "vj_gx_types.hpp"
#include "vj_host_common.hpp"
#endif

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <unordered_map>
#include <vector>

namespace vj::runtime {

struct GxFifoStats {
    uint64_t bytes_parsed       = 0ull;
    uint64_t commands_parsed    = 0ull;
    uint64_t total_draw_calls   = 0ull;
    uint64_t total_vertices     = 0ull;
    uint64_t total_triangles    = 0ull;
    uint64_t display_list_calls = 0ull;
    uint64_t unknown_opcodes    = 0ull;
    uint32_t last_frame_batches           = 0u;
    uint32_t last_frame_tris              = 0u;
    uint64_t custom_3d_proj_widened       = 0ull;
    uint64_t shadow_or_light_proj_skipped = 0ull;
    uint64_t reflection_proj_skipped      = 0ull;
    uint64_t ortho_2d_proj_count          = 0ull;
    float    last_camera_fovy_deg         = 0.0f;
};

enum class GxProjectionClass : uint8_t {
    Ortho2DUI            = 0u,
    MainCamera3D         = 1u,
    ShadowOrLightMap     = 2u,
    ReflectionOrMirrored = 3u,
    FmvOrFixedCard       = 4u,
    AlreadyWidened3D     = 5u,
    Unknown              = 6u
};

struct GxProjectionAnalysis {
    GxProjectionClass kind            = GxProjectionClass::Unknown;
    uint32_t          proj_type       = 1u;
    float             fovy_deg        = 0.0f;
    float             inferred_aspect = 0.0f;
    float             near_z          = 0.0f;
    float             far_z           = 0.0f;
    bool              eligible_widen  = false;
    bool              widened         = false;
};

#ifdef VJ_HAS_GFX

// Decodes a GameCube tiled texture (I4/I8/IA4/IA8/RGB565/RGB5A3/RGBA8/C4/C8/CMPR)
// from guest MEM1 into linear RGBA8 (width * height * 4 bytes).
std::vector<uint8_t> decode_gc_texture_to_rgba8(
    const Memory& mem,
    const vj::GXBoundTexture& tex,
    const vj::GXTlutSlot& tlut
);

// Live streaming hardware Flipper GX FIFO command decoder -> vj::GXFrameData.
class VjGxFifoDecoder {
public:
    VjGxFifoDecoder();

    void reset();
    void clear_frame_geometry();

    // Feeds raw bytes written to 0xCC008000 (Flipper Write-Gather Pipe).
    void push_fifo_bytes(const uint8_t* data, size_t size, const Memory& mem);

    // Synchronizes texture/TLUT/scale state from HLE'd Dolphin GXTexture APIs in exact stream order.
    void set_bound_texture(
        uint32_t map_id,
        uint32_t data_vaddr,
        uint16_t width,
        uint16_t height,
        uint32_t format,
        uint8_t wrap_s,
        uint8_t wrap_t,
        uint32_t tlut_name,
        const Memory& mem
    );
    void set_tlut_slot(uint32_t tlut_name, uint32_t data_vaddr, uint32_t format, uint16_t num_entries, const Memory* mem = nullptr);
    void set_tex_coord_scale_manual(uint32_t coord, bool enabled, uint16_t s_scale, uint16_t t_scale);

    // DEC-022 True Widescreen 3D projection widening vs FMV/fixed-card isolation controls
    void set_target_aspect_ratio(float aspect) noexcept;
    float target_aspect_ratio() const noexcept { return target_aspect_; }
    void set_auto_widen_custom_3d_projection(bool enabled) noexcept { auto_widen_custom_3d_proj_ = enabled; }
    bool auto_widen_custom_3d_projection() const noexcept { return auto_widen_custom_3d_proj_; }
    void set_presentation_surface(vj::PresentationSurfaceKind surface) noexcept { presentation_surface_ = surface; }
    vj::PresentationSurfaceKind presentation_surface() const noexcept { return presentation_surface_; }
    void set_raw_projection_mtx44(const float mtx[4][4], uint32_t proj_type) noexcept;
    GxProjectionAnalysis last_projection_analysis() const noexcept { return last_proj_analysis_; }

    static GxProjectionAnalysis classify_projection_matrix(
        const float mtx[4][4],
        uint32_t proj_type,
        float target_aspect,
        vj::PresentationSurfaceKind surface,
        bool is_square_small_viewport = false
    ) noexcept;

    bool has_pending_draws() const noexcept { return !frame_.draw_batches.empty(); }
    const vj::GXFrameData& pending_frame() const noexcept { return frame_; }

    const vj::GXFrameData& pending_copy_frame(uint32_t clear_rgba_be) noexcept;

    // Moves accumulated frame geometry out for DualBackendHost::render_frame and clears per-frame buffers.
    vj::GXFrameData take_frame(uint32_t clear_rgba_be, uint32_t disp_gamma, vj::GXFrameData spare = {});

    GxFifoStats stats() const noexcept { return stats_; }

    // Read-only BP state accessors for diagnostics and unit verification.
    vj::GXAlphaCompareState alpha_compare() const noexcept { return alpha_compare_; }
    bool z_comp_loc() const noexcept { return z_comp_loc_; }
    bool blend_subtract() const noexcept { return blend_subtract_; }
    bool blend_logic_en() const noexcept { return blend_logic_en_; }
    uint32_t blend_logic_op() const noexcept { return blend_logic_op_; }
    bool color_update_enabled() const noexcept { return color_update_; }
    std::array<uint16_t, 4> disp_copy_src() const noexcept {
        return {disp_copy_src_[0], disp_copy_src_[1], disp_copy_src_[2], disp_copy_src_[3]};
    }
    std::array<float, 4> konst_color_slot(uint32_t idx) const noexcept {
        const uint32_t i = idx & 3u;
        return {konst_colors_[i][0], konst_colors_[i][1], konst_colors_[i][2], konst_colors_[i][3]};
    }

    struct TexCoordDiag {
        uint8_t  tex0_fmt     = 0u;
        uint8_t  tex0_shft    = 0u;
        bool     manual_en    = false;
        bool     bp_written   = false;
        uint16_t s_scale      = 1u;
        uint16_t t_scale      = 1u;
        uint32_t tex_mtx_idx  = 60u;
        uint32_t xf_texgen0   = 0u;
        bool     tex_mtx_used = false;
    };
    TexCoordDiag last_texcoord_diag() const noexcept { return last_texcoord_diag_; }

private:
    struct VertexAttrSpec {
        uint8_t cnt  = 0u;
        uint8_t fmt  = 0u;
        uint8_t shft = 0u;
    };

    // Only reused within a single synchronous display-list call and VAT.
    struct DisplayListVertexCache {
        struct Entry { const uint8_t* key; uint32_t vertex; };
        std::array<Entry, 128> entries;
        uint8_t vat = 0xff;
    };
    void drain_stream(const Memory& mem, uint32_t dl_depth);
    bool decode_buffer(const uint8_t* buf, size_t len, size_t& cursor, const Memory& mem, uint32_t dl_depth, DisplayListVertexCache* cache = nullptr);
    void handle_cp_reg(uint8_t reg, uint32_t val);
    void handle_xf_reg(uint16_t addr, uint32_t val);
    void handle_bp_reg(uint8_t reg, uint32_t val);
    void decode_draw_primitive(
        uint8_t prim_type,
        uint8_t vat_idx,
        uint16_t vtx_count,
        const uint8_t* vtx_data,
        size_t vtx_bytes,
        const Memory& mem, DisplayListVertexCache* cache, std::span<const uint16_t> primitive_sizes
    );

    size_t compute_vertex_byte_size(uint8_t vat_idx) const noexcept;
    VertexAttrSpec get_tex_vat(uint8_t vat_idx, uint32_t tex_idx) const noexcept;
    static uint32_t component_byte_size(uint8_t fmt) noexcept;
    static uint32_t color_byte_size(uint8_t fmt) noexcept;
    static float read_component_from_buf(const uint8_t* p, uint8_t fmt, uint8_t shft, bool byte_dequant) noexcept;
    static float read_component_from_mem(const Memory& mem, uint32_t va, uint8_t fmt, uint8_t shft, bool byte_dequant) noexcept;
    static void decode_color_bytes(const uint8_t* p, uint8_t fmt, float out_rgba[4]) noexcept;
    static void decode_color_mem(const Memory& mem, uint32_t va, uint8_t fmt, float out_rgba[4]) noexcept;
    static uint64_t hash_texture_content(const Memory& mem, uint32_t vaddr, uint16_t w, uint16_t h, uint32_t fmt) noexcept;

    bool build_projection_matrix(
        float out_mtx[4][4],
        uint32_t& out_type,
        GxProjectionAnalysis* out_analysis = nullptr
    ) const noexcept;
    void resolve_konst_color(uint8_t kcsel, uint8_t kasel, float out_rgba[4]) const noexcept;
    void resolve_tev_mode(uint32_t& out_mode, float out_tev_color[4], float& out_scale, bool& out_has_tex0) const noexcept;

    std::vector<uint8_t> stream_;
    size_t               cursor_ = 0u;
    vj::GXFrameData      frame_{};
    GxFifoStats          stats_{};

    // CP state
    uint32_t                  vcd_lo_ = 0u;
    uint32_t                  vcd_hi_ = 0u;
    std::array<uint32_t, 8>   vat_a_{};
    std::array<uint32_t, 8>   vat_b_{};
    std::array<uint32_t, 8>   vat_c_{};
    uint32_t                  cp_matidx_a_ = 0u;
    uint32_t                  cp_matidx_b_ = 0u;
    std::array<uint32_t, 16>  array_base_{};
    std::array<uint32_t, 16>  array_stride_{};

    // XF state
    struct XfLight {
        float color[4]{1.0f, 1.0f, 1.0f, 1.0f};
        float cos_att[3]{1.0f, 0.0f, 0.0f};
        float dist_att[3]{1.0f, 0.0f, 0.0f};
        float pos[3]{0.0f, 0.0f, 0.0f};
        float dir[3]{0.0f, 0.0f, -1.0f};
    };
    std::array<float, 256>    xf_pos_mtx_mem_{};
    std::array<bool, 64>      xf_pos_mtx_written_{};
    std::array<float, 96>     xf_nrm_mtx_mem_{};
    std::array<bool, 32>      xf_nrm_mtx_written_{};
    std::array<XfLight, 8>    xf_lights_{};
    std::array<float, 256>    xf_dual_mtx_mem_{};
    std::array<bool, 64>      xf_dual_mtx_written_{};
    uint32_t                  xf_mtx_idx_a_ = 0x3CF3CF00u; // PMIDX=0, T0..T3=60 (GX_IDENTITY)
    uint32_t                  xf_mtx_idx_b_ = 0x00F3CF3Cu; // T4..T7=60 (GX_IDENTITY)
    uint32_t                  xf_dualtex_en_ = 0u;
    std::array<uint32_t, 8>   xf_texgen_{};
    std::array<uint32_t, 8>   xf_dualtex_{};
    std::array<float, 6>      xf_vp_{};
    bool                      xf_vp_valid_ = false;
    std::array<float, 6>        xf_proj_{};
    float                       xf_proj_m32_   = -1.0f;
    float                       xf_proj_m33_   = 0.0f;
    uint32_t                    xf_proj_type_  = 1u; // default ortho until written
    bool                        xf_proj_valid_ = false;
    GxProjectionAnalysis        last_proj_analysis_{};
    float                       target_aspect_ = vj::kBase43AspectRatio;
    bool                        auto_widen_custom_3d_proj_ = true;
    vj::PresentationSurfaceKind presentation_surface_ = vj::PresentationSurfaceKind::Live3DGameplay;
    std::array<uint32_t, 2>   xf_mat_color_{0xFFFFFFFFu, 0xFFFFFFFFu};
    std::array<uint32_t, 2>   xf_amb_color_{0xFFFFFFFFu, 0xFFFFFFFFu};
    std::array<uint32_t, 4>   xf_chan_ctrl_{};

    // BP state
    uint32_t                  cull_mode_      = 0u;
    uint32_t                  num_tev_stages_ = 1u;
    bool                      z_enable_       = false;
    bool                      z_write_        = false;
    uint32_t                  z_func_         = 3u;
    bool                      z_comp_loc_     = true; // BP 0x43 bit 6 (default early-Z before tex)
    uint32_t                  blend_type_     = 1u;
    uint32_t                  blend_src_      = 4u;
    uint32_t                  blend_dst_      = 5u;
    bool                      blend_subtract_ = false; // BP 0x41 bit 11
    bool                      blend_logic_en_ = false; // BP 0x41 bit 1
    uint32_t                  blend_logic_op_ = 3u;    // BP 0x41 bits 12..15 (GX_LO_COPY)
    bool                      color_update_   = true;  // BP 0x41 bit 3
    bool                      alpha_update_   = true;  // BP 0x41 bit 4
    vj::GXAlphaCompareState   alpha_compare_{};        // BP 0xF3
    int32_t                   scissor_x0_     = 0;
    int32_t                   scissor_y0_     = 0;
    int32_t                   scissor_x1_     = 511;
    int32_t                   scissor_y1_     = 447;
    bool                      scissor_valid_  = false;
    uint16_t                  disp_copy_src_[4]{0u, 0u, vj::kGvfj08DefaultEfbWidth, vj::kGvfj08DefaultEfbHeight};

    // TEV order & stage 0/1 state
    uint32_t                  tev_texmap0_    = 0u;
    uint32_t                  tev_texcoord0_  = 0u;
    bool                      tev_enable0_    = false;
    bool                      tev_order_set_  = false;
    uint32_t                  tev_texmap1_    = 1u;
    uint32_t                  tev_texcoord1_  = 1u;
    bool                      tev_enable1_    = false;
    uint32_t                  tev_color_env0_ = 0u;
    bool                      tev_color_set_  = false;
    std::array<uint32_t, 4>   tev_color_envs_{};
    std::array<uint32_t, 4>   tev_alpha_envs_{};
    std::vector<uint64_t>     diag_3d_sigs_;
    std::vector<uint64_t>     diag_movieland_sigs_;
    uint32_t                  frames_taken_ = 0u;
    float                     tev_regs_[4][4]{
        {1.0f, 1.0f, 1.0f, 1.0f},
        {1.0f, 1.0f, 1.0f, 1.0f},
        {1.0f, 1.0f, 1.0f, 1.0f},
        {1.0f, 1.0f, 1.0f, 1.0f}
    };
    float                     konst_colors_[4][4]{
        {1.0f, 1.0f, 1.0f, 1.0f},
        {1.0f, 1.0f, 1.0f, 1.0f},
        {1.0f, 1.0f, 1.0f, 1.0f},
        {1.0f, 1.0f, 1.0f, 1.0f}
    };
    uint8_t                   tev_ksel_c0_    = 12u; // GX_TEV_KCSEL_K0
    uint8_t                   tev_ksel_a0_    = 28u; // GX_TEV_KASEL_K0_A

    // SU manual texcoord scale (BP 0x30..0x3F + HLE GXSetTexCoordScaleManually)
    std::array<bool, 8>       su_manual_enable_{};
    std::array<bool, 8>       su_bp_written_{};
    std::array<uint16_t, 8>   su_s_scale_{};
    std::array<uint16_t, 8>   su_t_scale_{};
    TexCoordDiag              last_texcoord_diag_{};

    // Bound textures (map 0..7) & TLUT table
    std::array<vj::GXBoundTexture, 8>       tex_slots_{};
    std::unordered_map<uint32_t, vj::GXTlutSlot> tlut_slots_;
    size_t                                  min_needed_bytes_ = 0u;
};

#endif // VJ_HAS_GFX

} // namespace vj::runtime

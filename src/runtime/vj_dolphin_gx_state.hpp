#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Flipper GX CP/XF/BP Shadow State Machine,
// 16-Stage TEV Pipeline Validator & Cel-Shading / VFX Pass Classifier
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace vj::runtime {

struct GxTevStageState {
    // BP 0xC0 + 2*i (color env)
    uint32_t raw_color_env = 0u;
    uint8_t  color_a       = 15u; // GX_CC_ZERO
    uint8_t  color_b       = 15u;
    uint8_t  color_c       = 15u;
    uint8_t  color_d       = 15u;
    uint8_t  color_op      = 0u;
    uint8_t  color_bias    = 0u;
    uint8_t  color_scale   = 0u;
    bool     color_clamp   = true;
    uint8_t  color_dest    = 0u;

    // BP 0xC1 + 2*i (alpha env)
    uint32_t raw_alpha_env = 0u;
    uint8_t  alpha_a       = 7u; // GX_CA_ZERO
    uint8_t  alpha_b       = 7u;
    uint8_t  alpha_c       = 7u;
    uint8_t  alpha_d       = 7u;
    uint8_t  alpha_op      = 0u;
    uint8_t  alpha_bias    = 0u;
    uint8_t  alpha_scale   = 0u;
    bool     alpha_clamp   = true;
    uint8_t  alpha_dest    = 0u;
    uint8_t  rswap         = 0u;
    uint8_t  tswap         = 0u;

    // BP 0x28..0x2F (TREV / TEV order)
    uint8_t  tex_map       = 0u;
    uint8_t  tex_coord     = 0u;
    bool     tex_enable    = false;
    uint8_t  color_chan    = 4u; // GX_COLOR0A0 / GX_COLOR_NULL

    // BP 0xF6..0xFD (KSEL)
    uint8_t  kcsel         = 12u; // GX_TEV_KCSEL_K0
    uint8_t  kasel         = 28u; // GX_TEV_KASEL_K0_A
};

struct GxIndMtxState {
    int16_t ma    = 0;
    int16_t mb    = 0;
    int16_t mc    = 0;
    int16_t md    = 0;
    int16_t me    = 0;
    int16_t mf    = 0;
    int8_t  scale = 0; // signed exponent (-17..+46 encoded across 3 regs)
    uint8_t s0    = 0u;
    uint8_t s1    = 0u;
    uint8_t s2    = 0u;
};

struct GxSuTexSize {
    uint16_t s_scale    = 1u;
    uint16_t t_scale    = 1u;
    bool     range_bias = false;
    bool     cyl_wrap   = false;
    bool     s_written  = false;
    bool     t_written  = false;
};

struct GxCMode0State {
    uint32_t raw            = 0u;
    bool     blend_enable   = false;
    bool     logicop_enable = false;
    bool     dither         = false;
    bool     color_update   = true;
    bool     alpha_update   = true;
    uint8_t  dst_factor     = 5u; // INVSRCALPHA
    uint8_t  src_factor     = 4u; // SRCALPHA
    bool     subtract       = false;
    uint8_t  logic_op       = 3u; // COPY
};

struct GxCMode1State {
    uint32_t raw                = 0u;
    uint8_t  const_alpha        = 0u;
    bool     const_alpha_enable = false;
};

struct GxZModeState {
    uint32_t raw           = 0u;
    bool     test_enable   = false;
    uint8_t  func          = 3u; // LEQUAL
    bool     update_enable = false;
};

struct GxAlphaCompare {
    uint32_t raw   = 0u;
    uint8_t  ref0  = 0u;
    uint8_t  ref1  = 0u;
    uint8_t  comp0 = 7u; // ALWAYS
    uint8_t  comp1 = 7u; // ALWAYS
    uint8_t  logic = 0u; // AND
};

struct GxViewportShadow {
    float half_w   = 320.0f;
    float half_h   = -240.0f;
    float z_range  = 16777215.0f;
    float x_origin = 662.0f; // 342 + 320
    float y_origin = 582.0f; // 342 + 240
    float far_z    = 16777215.0f;
    bool  valid    = false;

    [[nodiscard]] float x() const noexcept { return (x_origin - 342.0f) - (half_w >= 0.0f ? half_w : -half_w); }
    [[nodiscard]] float y() const noexcept { return (y_origin - 342.0f) - (half_h >= 0.0f ? half_h : -half_h); }
    [[nodiscard]] float width() const noexcept { return 2.0f * (half_w >= 0.0f ? half_w : -half_w); }
    [[nodiscard]] float height() const noexcept { return 2.0f * (half_h >= 0.0f ? half_h : -half_h); }
};

struct GxScissorShadow {
    int32_t x0    = 0;
    int32_t y0    = 0;
    int32_t x1    = 639;
    int32_t y1    = 479;
    bool    valid = false;

    [[nodiscard]] int32_t width() const noexcept { return (x1 >= x0) ? (x1 - x0 + 1) : 0; }
    [[nodiscard]] int32_t height() const noexcept { return (y1 >= y0) ? (y1 - y0 + 1) : 0; }
};

struct GxBoundTexHint {
    uint16_t width  = 0u;
    uint16_t height = 0u;
    uint8_t  format = 0u;
    bool     valid  = false;
};

enum class CelPassKind : uint8_t {
    Standard3D = 0u,
    ToonRampShading,
    BackfaceInkOutline,
    Vfx512x448Overlay,
    DepthClearMask,
    Ui2DOrtho
};

struct CelPassClassification {
    CelPassKind kind                = CelPassKind::Standard3D;
    bool        is_2d_ortho         = false;
    bool        is_backface_outline = false;
    bool        uses_toon_ramp      = false;
    bool        is_vfx_512x448      = false;
    bool        writes_color        = true;
    bool        writes_depth        = false;
    std::string reason;
};

struct TevValidationReport {
    bool                     valid               = true;
    uint32_t                 active_stage_count  = 1u;
    uint64_t                 pipeline_hash       = 0ull;
    std::vector<std::string> warnings;
};

class VjGxShadowState {
public:
    static constexpr size_t kMaxTevStages = 16u;
    static constexpr size_t kMaxTexCoords = 8u;
    static constexpr size_t kMaxIndMtx    = 3u;

    VjGxShadowState();
    void reset() noexcept;

    // Hardware register write entry points
    void write_cp_reg(uint8_t reg, uint32_t val) noexcept;
    void write_xf_reg(uint16_t addr, uint32_t val) noexcept;
    void write_bp_reg(uint8_t reg, uint32_t val) noexcept;

    // Optional texture dimension hint for 1D toon-ramp classification
    void set_texture_hint(uint32_t map_id, uint16_t width, uint16_t height, uint8_t format = 0u) noexcept;

    // State accessors
    [[nodiscard]] uint32_t vcd_lo() const noexcept { return vcd_lo_; }
    [[nodiscard]] uint32_t vcd_hi() const noexcept { return vcd_hi_; }
    [[nodiscard]] uint32_t vat_a(uint32_t idx) const noexcept { return vat_a_[idx & 7u]; }
    [[nodiscard]] uint32_t vat_b(uint32_t idx) const noexcept { return vat_b_[idx & 7u]; }
    [[nodiscard]] uint32_t vat_c(uint32_t idx) const noexcept { return vat_c_[idx & 7u]; }
    [[nodiscard]] uint32_t array_base(uint32_t idx) const noexcept { return array_base_[idx & 15u]; }
    [[nodiscard]] uint32_t array_stride(uint32_t idx) const noexcept { return array_stride_[idx & 15u]; }

    [[nodiscard]] uint32_t xf_texgen(uint32_t idx) const noexcept { return xf_texgen_[idx & 7u]; }
    [[nodiscard]] uint32_t xf_dualtex(uint32_t idx) const noexcept { return xf_dualtex_[idx & 7u]; }
    [[nodiscard]] const GxViewportShadow& viewport() const noexcept { return viewport_; }
    [[nodiscard]] const GxScissorShadow& scissor() const noexcept { return scissor_; }
    [[nodiscard]] uint32_t proj_type() const noexcept { return proj_type_; }
    [[nodiscard]] const std::array<std::array<float, 4>, 4>& projection_mtx44() const noexcept { return proj_mtx44_; }

    [[nodiscard]] uint32_t num_tev_stages() const noexcept { return num_tev_stages_; }
    [[nodiscard]] uint32_t num_ind_stages() const noexcept { return num_ind_stages_; }
    [[nodiscard]] uint32_t cull_mode() const noexcept { return cull_mode_; }
    [[nodiscard]] const GxTevStageState& tev_stage(uint32_t stage) const noexcept { return tev_stages_[stage & 15u]; }
    [[nodiscard]] const GxIndMtxState& ind_mtx(uint32_t idx) const noexcept { return ind_mtx_[idx % kMaxIndMtx]; }
    [[nodiscard]] const GxSuTexSize& su_tex_size(uint32_t coord) const noexcept { return su_tex_size_[coord & 7u]; }
    [[nodiscard]] const GxCMode0State& cmode0() const noexcept { return cmode0_; }
    [[nodiscard]] const GxCMode1State& cmode1() const noexcept { return cmode1_; }
    [[nodiscard]] const GxZModeState& zmode() const noexcept { return zmode_; }
    [[nodiscard]] const GxAlphaCompare& alpha_compare() const noexcept { return alpha_compare_; }
    [[nodiscard]] bool early_z() const noexcept { return early_z_; }
    [[nodiscard]] std::array<int16_t, 4> tev_reg(uint32_t idx) const noexcept { return tev_regs_[idx & 3u]; }
    [[nodiscard]] std::array<int16_t, 4> konst_reg(uint32_t idx) const noexcept { return konst_regs_[idx & 3u]; }

    // Pipeline hashing, TEV validation, and Cel/VFX pass classification
    [[nodiscard]] uint64_t compute_pipeline_hash() const noexcept;
    [[nodiscard]] TevValidationReport validate_tev_pipeline() const;
    [[nodiscard]] CelPassClassification detect_cel_pass() const;

private:
    void rebuild_projection_mtx44() noexcept;
    static float u32_as_float(uint32_t v) noexcept;
    static int16_t sign_extend_11(uint32_t v) noexcept;

    // CP shadow
    uint32_t                 vcd_lo_ = 0u;
    uint32_t                 vcd_hi_ = 0u;
    uint32_t                 cp_matidx_a_ = 0u;
    uint32_t                 cp_matidx_b_ = 0u;
    std::array<uint32_t, 8>  vat_a_{};
    std::array<uint32_t, 8>  vat_b_{};
    std::array<uint32_t, 8>  vat_c_{};
    std::array<uint32_t, 16> array_base_{};
    std::array<uint32_t, 16> array_stride_{};

    // XF shadow
    uint32_t                             xf_num_texgens_ = 0u;
    std::array<uint32_t, kMaxTexCoords>  xf_texgen_{};
    std::array<uint32_t, kMaxTexCoords>  xf_dualtex_{};
    std::array<uint32_t, 2>              xf_mat_color_{0xFFFFFFFFu, 0xFFFFFFFFu};
    std::array<uint32_t, 2>              xf_amb_color_{0xFFFFFFFFu, 0xFFFFFFFFu};
    std::array<uint32_t, 4>              xf_chan_ctrl_{};
    GxViewportShadow                     viewport_{};
    std::array<float, 6>                 proj_params_{};
    uint32_t                             proj_type_ = 1u; // 0 = perspective, 1 = ortho
    std::array<std::array<float, 4>, 4>  proj_mtx44_{};

    // BP shadow
    uint32_t                                num_tev_stages_ = 1u;
    uint32_t                                num_ind_stages_ = 0u;
    uint32_t                                cull_mode_      = 0u; // 0=None, 1=Front, 2=Back, 3=All
    std::array<GxTevStageState, kMaxTevStages> tev_stages_{};
    std::array<GxIndMtxState, kMaxIndMtx>   ind_mtx_{};
    std::array<GxSuTexSize, kMaxTexCoords>  su_tex_size_{};
    GxCMode0State                           cmode0_{};
    GxCMode1State                           cmode1_{};
    GxZModeState                            zmode_{};
    GxAlphaCompare                          alpha_compare_{};
    bool                                    early_z_ = true;
    GxScissorShadow                         scissor_{};
    std::array<std::array<int16_t, 4>, 4>   tev_regs_{};
    std::array<std::array<int16_t, 4>, 4>   konst_regs_{};
    std::array<GxBoundTexHint, kMaxTexCoords> tex_hints_{};
};

} // namespace vj::runtime

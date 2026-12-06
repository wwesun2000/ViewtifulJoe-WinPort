#include "decompiled/vj_lift_sdk_gx_perf_pixel_stubs.hpp"

#include <algorithm>
#include <bit>
#include <cmath>

namespace vj::decompiled {

namespace {

constexpr uint8_t kBpZMode      = 0x40u;
constexpr uint8_t kBpCMode0     = 0x41u;
constexpr uint8_t kBpCMode1     = 0x42u;
constexpr uint8_t kBpPeControl  = 0x43u;
constexpr uint8_t kBpFieldMask  = 0x44u;
constexpr uint8_t kBpFieldMode  = 0x68u;
constexpr uint8_t kBpFogRange   = 0xE8u;
constexpr uint8_t kBpFogParam0  = 0xEEu;
constexpr uint8_t kBpFogParam1  = 0xEFu;
constexpr uint8_t kBpFogParam2  = 0xF0u;
constexpr uint8_t kBpFogParam3  = 0xF1u;
constexpr uint8_t kBpFogColor   = 0xF2u;

uint32_t encode_fog_float_11bit(float val) noexcept {
    if (!std::isfinite(val)) {
        return 0u;
    }
    const uint32_t bits = std::bit_cast<uint32_t>(val);
    const uint32_t sign = (bits >> 31u) & 1u;
    const uint32_t exp  = (bits >> 23u) & 0xFFu;
    const uint32_t mant = (bits >> 12u) & 0x7FFu;
    return (sign << 19u) | (exp << 11u) | mant;
}

} // namespace

VjLiftSdkGxPerfPixelStubs::VjLiftSdkGxPerfPixelStubs() {
    gx_init_gx();
    bp_write_log_.clear();
}

void VjLiftSdkGxPerfPixelStubs::emit_bp(uint8_t reg, uint32_t value) noexcept {
    bp_write_log_.push_back(GxBpRegWrite{reg, value & 0x00FFFFFFu});
}

void VjLiftSdkGxPerfPixelStubs::rebuild_cmode0_raw() noexcept {
    uint32_t raw = 0u;
    raw |= (cmode0_.blend_enable ? 1u : 0u) << 0u;
    raw |= (cmode0_.logicop_enable ? 1u : 0u) << 1u;
    raw |= (cmode0_.dither ? 1u : 0u) << 2u;
    raw |= (cmode0_.color_update ? 1u : 0u) << 3u;
    raw |= (cmode0_.alpha_update ? 1u : 0u) << 4u;
    raw |= (static_cast<uint32_t>(cmode0_.dst_factor) & 0x7u) << 5u;
    raw |= (static_cast<uint32_t>(cmode0_.src_factor) & 0x7u) << 8u;
    raw |= (cmode0_.subtract ? 1u : 0u) << 11u;
    raw |= (static_cast<uint32_t>(cmode0_.logic_op) & 0xFu) << 12u;
    cmode0_.raw = raw;
    emit_bp(kBpCMode0, raw);
}

void VjLiftSdkGxPerfPixelStubs::rebuild_cmode1_raw() noexcept {
    const uint32_t raw =
        (static_cast<uint32_t>(cmode1_.const_alpha) & 0xFFu) |
        ((cmode1_.const_alpha_enable ? 1u : 0u) << 8u);
    cmode1_.raw = raw;
    emit_bp(kBpCMode1, raw);
}

void VjLiftSdkGxPerfPixelStubs::rebuild_zmode_raw() noexcept {
    uint32_t raw = 0u;
    raw |= (zmode_.test_enable ? 1u : 0u) << 0u;
    raw |= (static_cast<uint32_t>(zmode_.func) & 0x7u) << 1u;
    raw |= (zmode_.update_enable ? 1u : 0u) << 4u;
    zmode_.raw = raw;
    emit_bp(kBpZMode, raw);
}

void VjLiftSdkGxPerfPixelStubs::rebuild_pe_control_raw() noexcept {
    uint32_t raw = 0u;
    raw |= (static_cast<uint32_t>(pixel_ctrl_.pixel_fmt) & 0x7u) << 0u;
    raw |= (static_cast<uint32_t>(pixel_ctrl_.z_fmt16) & 0x7u) << 3u;
    raw |= (pixel_ctrl_.zcomp_before_tex ? 1u : 0u) << 6u;
    pixel_ctrl_.pe_control_raw = raw;
    emit_bp(kBpPeControl, raw);
}

void VjLiftSdkGxPerfPixelStubs::gx_init(uint32_t fifo_base, uint32_t fifo_size) noexcept {
    // GXInit non-break rule: preserve existing valid FIFO base/size if caller passes 0
    if (fifo_base != 0u) {
        fifo_base_ = fifo_base;
    }
    if (fifo_size != 0u) {
        fifo_size_ = fifo_size;
    }
    shutdown_called_ = false;
    initialized_ = true;
    gx_init_gx();
}

void VjLiftSdkGxPerfPixelStubs::gx_init_gx() noexcept {
    // Non-break rule: never zero dispatch counters or active FIFO binding
    cmode0_.blend_enable   = false;
    cmode0_.logicop_enable = false;
    cmode0_.dither         = true;
    cmode0_.color_update   = true;
    cmode0_.alpha_update   = true;
    cmode0_.src_factor     = 4u; // GX_BL_SRCALPHA
    cmode0_.dst_factor     = 5u; // GX_BL_INVSRCALPHA
    cmode0_.subtract       = false;
    cmode0_.logic_op       = 3u; // GX_LO_COPY
    rebuild_cmode0_raw();

    cmode1_.const_alpha        = 0u;
    cmode1_.const_alpha_enable = false;
    rebuild_cmode1_raw();

    zmode_.test_enable   = true;
    zmode_.func          = 3u; // GX_LEQUAL
    zmode_.update_enable = true;
    rebuild_zmode_raw();

    pixel_ctrl_.pixel_fmt        = 0u; // GX_PF_RGB8_Z24
    pixel_ctrl_.z_fmt16          = 0u; // GX_ZC_LINEAR
    pixel_ctrl_.zcomp_before_tex = true;
    rebuild_pe_control_raw();

    gx_set_field_mask(true, true);
    gx_set_field_mode(false, false);

    fog_ = GxFogState{};
    gx_set_fog(GxFogKind::None, 0.0f, 1.0f, 0.1f, 1000.0f, 0u, 0u, 0u, 255u);

    gx_clear_vtx_desc();
    gx_set_num_tex_gens(0u);
    gx_clear_gp_metric();
    initialized_ = true;
}

void VjLiftSdkGxPerfPixelStubs::gx_shutdown() noexcept {
    attr_.vcd_dirty = false;
    shutdown_called_ = true;
    initialized_ = false;
}

void VjLiftSdkGxPerfPixelStubs::gx_clear_vtx_desc() noexcept {
    attr_.vcd_lo = 0u;
    attr_.vcd_hi = 0u;
    attr_.vcd_dirty = true;
}

void VjLiftSdkGxPerfPixelStubs::gx_set_vcd(uint32_t vcd_lo, uint32_t vcd_hi) noexcept {
    attr_.vcd_lo = vcd_lo;
    attr_.vcd_hi = vcd_hi;
    attr_.vcd_dirty = false;
}

void VjLiftSdkGxPerfPixelStubs::gx_xf_vtx_specs(
    uint8_t num_colors,
    uint8_t num_normals,
    uint8_t num_texcoords
) noexcept {
    const uint32_t c = static_cast<uint32_t>((std::min)(num_colors, static_cast<uint8_t>(2u))) & 0x3u;
    const uint32_t n = static_cast<uint32_t>((std::min)(num_normals, static_cast<uint8_t>(2u))) & 0x3u;
    const uint32_t t = static_cast<uint32_t>((std::min)(num_texcoords, static_cast<uint8_t>(8u))) & 0xFu;
    attr_.xf_vtx_specs = c | (n << 2u) | (t << 4u);
}

void VjLiftSdkGxPerfPixelStubs::gx_set_array(
    uint8_t attr_index,
    uint32_t base_addr,
    uint8_t stride_bytes
) noexcept {
    const size_t idx = static_cast<size_t>(attr_index & 0xFu);
    attr_.array_base[idx] = base_addr & 0x03FFFFFFu;
    attr_.array_stride[idx] = static_cast<uint32_t>(stride_bytes);
}

void VjLiftSdkGxPerfPixelStubs::gx_invalidate_vtx_cache() noexcept {
    ++attr_.vtx_cache_invalidations;
}

void VjLiftSdkGxPerfPixelStubs::gx_set_num_tex_gens(uint8_t num_tex_gens) noexcept {
    attr_.num_tex_gens = static_cast<uint32_t>((std::min)(num_tex_gens, static_cast<uint8_t>(8u)));
}

void VjLiftSdkGxPerfPixelStubs::gx_set_blend_mode(
    GxBlendMode mode,
    uint8_t src_factor,
    uint8_t dst_factor,
    uint8_t logic_op
) noexcept {
    cmode0_.blend_enable   = (mode == GxBlendMode::Blend || mode == GxBlendMode::Subtract);
    cmode0_.subtract       = (mode == GxBlendMode::Subtract);
    cmode0_.logicop_enable = (mode == GxBlendMode::Logic);
    cmode0_.src_factor     = static_cast<uint8_t>(src_factor & 0x7u);
    cmode0_.dst_factor     = static_cast<uint8_t>(dst_factor & 0x7u);
    cmode0_.logic_op       = static_cast<uint8_t>(logic_op & 0xFu);
    rebuild_cmode0_raw();
}

void VjLiftSdkGxPerfPixelStubs::gx_set_color_update(bool enable) noexcept {
    cmode0_.color_update = enable;
    rebuild_cmode0_raw();
}

void VjLiftSdkGxPerfPixelStubs::gx_set_alpha_update(bool enable) noexcept {
    cmode0_.alpha_update = enable;
    rebuild_cmode0_raw();
}

void VjLiftSdkGxPerfPixelStubs::gx_set_dither(bool enable) noexcept {
    cmode0_.dither = enable;
    rebuild_cmode0_raw();
}

void VjLiftSdkGxPerfPixelStubs::gx_set_dst_alpha(bool enable, uint8_t const_alpha) noexcept {
    cmode1_.const_alpha_enable = enable;
    cmode1_.const_alpha        = const_alpha;
    rebuild_cmode1_raw();
}

void VjLiftSdkGxPerfPixelStubs::gx_set_z_mode(
    bool compare_enable,
    uint8_t compare_func,
    bool update_enable
) noexcept {
    zmode_.test_enable   = compare_enable;
    zmode_.func          = static_cast<uint8_t>(compare_func & 0x7u);
    zmode_.update_enable = update_enable;
    rebuild_zmode_raw();
}

void VjLiftSdkGxPerfPixelStubs::gx_set_z_comp_loc(bool before_tex) noexcept {
    pixel_ctrl_.zcomp_before_tex = before_tex;
    rebuild_pe_control_raw();
}

void VjLiftSdkGxPerfPixelStubs::gx_set_pixel_fmt(uint8_t pixel_fmt, uint8_t z_fmt16) noexcept {
    pixel_ctrl_.pixel_fmt = static_cast<uint8_t>(pixel_fmt & 0x7u);
    pixel_ctrl_.z_fmt16   = static_cast<uint8_t>(z_fmt16 & 0x7u);
    rebuild_pe_control_raw();
}

void VjLiftSdkGxPerfPixelStubs::gx_set_field_mask(bool odd_mask, bool even_mask) noexcept {
    pixel_ctrl_.odd_mask  = odd_mask;
    pixel_ctrl_.even_mask = even_mask;
    pixel_ctrl_.field_mask_raw = (even_mask ? 1u : 0u) | ((odd_mask ? 1u : 0u) << 1u);
    emit_bp(kBpFieldMask, pixel_ctrl_.field_mask_raw);
}

void VjLiftSdkGxPerfPixelStubs::gx_set_field_mode(bool field_mode, bool half_aspect) noexcept {
    pixel_ctrl_.field_mode  = field_mode;
    pixel_ctrl_.half_aspect = half_aspect;
    pixel_ctrl_.field_mode_raw = (field_mode ? 1u : 0u);
    emit_bp(kBpFieldMode, pixel_ctrl_.field_mode_raw);
}

void VjLiftSdkGxPerfPixelStubs::gx_set_fog(
    GxFogKind fog_type,
    float start_z,
    float end_z,
    float near_z_plane,
    float far_z_plane,
    uint8_t color_r,
    uint8_t color_g,
    uint8_t color_b,
    uint8_t color_a
) noexcept {
    fog_.fog_type     = fog_type;
    fog_.start_z      = start_z;
    fog_.end_z        = end_z;
    fog_.near_z_plane = near_z_plane;
    fog_.far_z_plane  = far_z_plane;
    fog_.color_r      = color_r;
    fog_.color_g      = color_g;
    fog_.color_b      = color_b;
    fog_.color_a      = color_a;

    float a_val = 0.0f;
    float c_val = 0.0f;
    uint32_t b_mant = 0u;
    uint32_t b_shift = 1u;

    const bool is_ortho = (static_cast<uint8_t>(fog_type) >= 8u);
    const float span_z = end_z - start_z;
    if (fog_type != GxFogKind::None && std::fabs(span_z) > 1e-6f && std::fabs(far_z_plane - near_z_plane) > 1e-6f) {
        if (is_ortho) {
            a_val = (far_z_plane - near_z_plane) / span_z;
            c_val = (start_z - near_z_plane) / span_z;
            b_mant = 0u;
            b_shift = 1u;
        } else {
            a_val = (far_z_plane * near_z_plane) / ((far_z_plane - near_z_plane) * span_z);
            const float b_raw = far_z_plane / (far_z_plane - near_z_plane);
            c_val = start_z / span_z;
            float b_scaled = std::fabs(b_raw);
            while (b_scaled > 1.0f && b_shift < 31u) {
                b_scaled *= 0.5f;
                ++b_shift;
            }
            b_mant = static_cast<uint32_t>(std::clamp(b_scaled * 8388638.0f, 0.0f, 16777215.0f));
        }
    }

    fog_.bp_ee = encode_fog_float_11bit(a_val) & 0x000FFFFFu;
    fog_.bp_ef = b_mant & 0x00FFFFFFu;
    fog_.bp_f0 = b_shift & 0x1Fu;
    fog_.bp_f1 = (encode_fog_float_11bit(c_val) & 0x000FFFFFu) |
                 ((static_cast<uint32_t>(fog_type) & 0x7u) << 21u);
    fog_.bp_f2 = (static_cast<uint32_t>(color_r) << 16u) |
                 (static_cast<uint32_t>(color_g) << 8u) |
                 static_cast<uint32_t>(color_b);

    emit_bp(kBpFogParam0, fog_.bp_ee);
    emit_bp(kBpFogParam1, fog_.bp_ef);
    emit_bp(kBpFogParam2, fog_.bp_f0);
    emit_bp(kBpFogParam3, fog_.bp_f1);
    emit_bp(kBpFogColor, fog_.bp_f2);
}

void VjLiftSdkGxPerfPixelStubs::gx_set_fog_range_adj(
    bool enable,
    uint16_t center,
    const std::array<uint16_t, 10>& table
) noexcept {
    fog_.range_adj_enable = enable;
    fog_.range_adj_center = static_cast<uint16_t>(center & 0x3FFu);
    fog_.range_adj_table  = table;

    const uint32_t range_ctrl =
        (static_cast<uint32_t>(fog_.range_adj_center) & 0x3FFu) |
        ((enable ? 1u : 0u) << 10u);
    emit_bp(kBpFogRange, range_ctrl);
    for (size_t i = 0u; i < 5u; ++i) {
        const uint32_t packed =
            (static_cast<uint32_t>(table[i * 2u] & 0xFFFu)) |
            (static_cast<uint32_t>(table[i * 2u + 1u] & 0xFFFu) << 12u);
        emit_bp(static_cast<uint8_t>(kBpFogRange + 1u + i), packed);
    }
}

void VjLiftSdkGxPerfPixelStubs::gx_clear_gp_metric() noexcept {
    perf_.gp0_metric_val = 0u;
    perf_.gp1_metric_val = 0u;
    perf_.xf_metric_val  = 0u;
    perf_.vcache_metric  = 0u;
    ++perf_.clear_count;
}

void VjLiftSdkGxPerfPixelStubs::record_perf_sample(
    uint32_t gp0,
    uint32_t gp1,
    uint32_t xf,
    uint32_t vcache
) noexcept {
    perf_.gp0_metric_val = gp0;
    perf_.gp1_metric_val = gp1;
    perf_.xf_metric_val  = xf;
    perf_.vcache_metric  = vcache;
}

void VjLiftSdkGxPerfPixelStubs::gx_set_range_stub(float near_z_val, float fg_side_x) noexcept {
    stub_near_z_    = near_z_val;
    stub_fg_side_x_ = fg_side_x;
}

// ---- Static Thunks ----
int32_t VjLiftSdkGxPerfPixelStubs::thunk_gx_shutdown(void* ctx, uint32_t, uint32_t) noexcept {
    if (!ctx) return -1;
    static_cast<VjLiftSdkGxPerfPixelStubs*>(ctx)->gx_shutdown();
    return 0;
}

int32_t VjLiftSdkGxPerfPixelStubs::thunk_gx_init(void* ctx, uint32_t arg0, uint32_t arg1) noexcept {
    if (!ctx) return -1;
    static_cast<VjLiftSdkGxPerfPixelStubs*>(ctx)->gx_init(arg0, arg1);
    return 0;
}

int32_t VjLiftSdkGxPerfPixelStubs::thunk_gx_init_gx(void* ctx, uint32_t, uint32_t) noexcept {
    if (!ctx) return -1;
    static_cast<VjLiftSdkGxPerfPixelStubs*>(ctx)->gx_init_gx();
    return 0;
}

int32_t VjLiftSdkGxPerfPixelStubs::thunk_gx_xf_vtx_specs(void* ctx, uint32_t arg0, uint32_t arg1) noexcept {
    if (!ctx) return -1;
    const auto colors = static_cast<uint8_t>(arg0 & 0xFFu);
    const auto norms  = static_cast<uint8_t>((arg0 >> 8u) & 0xFFu);
    const auto texs   = static_cast<uint8_t>(arg1 & 0xFFu);
    static_cast<VjLiftSdkGxPerfPixelStubs*>(ctx)->gx_xf_vtx_specs(colors, norms, texs);
    return 0;
}

int32_t VjLiftSdkGxPerfPixelStubs::thunk_gx_set_vcd(void* ctx, uint32_t arg0, uint32_t arg1) noexcept {
    if (!ctx) return -1;
    static_cast<VjLiftSdkGxPerfPixelStubs*>(ctx)->gx_set_vcd(arg0, arg1);
    return 0;
}

int32_t VjLiftSdkGxPerfPixelStubs::thunk_gx_clear_vtx_desc(void* ctx, uint32_t, uint32_t) noexcept {
    if (!ctx) return -1;
    static_cast<VjLiftSdkGxPerfPixelStubs*>(ctx)->gx_clear_vtx_desc();
    return 0;
}

int32_t VjLiftSdkGxPerfPixelStubs::thunk_gx_set_array(void* ctx, uint32_t arg0, uint32_t arg1) noexcept {
    if (!ctx) return -1;
    const auto attr_idx = static_cast<uint8_t>(arg0 & 0xFFu);
    const auto stride   = static_cast<uint8_t>((arg0 >> 8u) & 0xFFu);
    static_cast<VjLiftSdkGxPerfPixelStubs*>(ctx)->gx_set_array(attr_idx, arg1, stride);
    return 0;
}

int32_t VjLiftSdkGxPerfPixelStubs::thunk_gx_invalidate_vtx_cache(void* ctx, uint32_t, uint32_t) noexcept {
    if (!ctx) return -1;
    static_cast<VjLiftSdkGxPerfPixelStubs*>(ctx)->gx_invalidate_vtx_cache();
    return 0;
}

int32_t VjLiftSdkGxPerfPixelStubs::thunk_gx_set_num_tex_gens(void* ctx, uint32_t arg0, uint32_t) noexcept {
    if (!ctx) return -1;
    static_cast<VjLiftSdkGxPerfPixelStubs*>(ctx)->gx_set_num_tex_gens(static_cast<uint8_t>(arg0 & 0xFFu));
    return 0;
}

int32_t VjLiftSdkGxPerfPixelStubs::thunk_gx_set_fog(void* ctx, uint32_t arg0, uint32_t arg1) noexcept {
    if (!ctx) return -1;
    const auto kind = static_cast<GxFogKind>(arg0 & 0xFu);
    const auto r = static_cast<uint8_t>((arg1 >> 24u) & 0xFFu);
    const auto g = static_cast<uint8_t>((arg1 >> 16u) & 0xFFu);
    const auto b = static_cast<uint8_t>((arg1 >> 8u) & 0xFFu);
    const auto a = static_cast<uint8_t>(arg1 & 0xFFu);
    static_cast<VjLiftSdkGxPerfPixelStubs*>(ctx)->gx_set_fog(kind, 10.0f, 100.0f, 1.0f, 500.0f, r, g, b, a);
    return 0;
}

int32_t VjLiftSdkGxPerfPixelStubs::thunk_gx_set_fog_range_adj(void* ctx, uint32_t arg0, uint32_t arg1) noexcept {
    if (!ctx) return -1;
    std::array<uint16_t, 10> tbl{};
    tbl.fill(256u);
    static_cast<VjLiftSdkGxPerfPixelStubs*>(ctx)->gx_set_fog_range_adj(arg0 != 0u, static_cast<uint16_t>(arg1 & 0x3FFu), tbl);
    return 0;
}

int32_t VjLiftSdkGxPerfPixelStubs::thunk_gx_set_blend_mode(void* ctx, uint32_t arg0, uint32_t arg1) noexcept {
    if (!ctx) return -1;
    const auto mode = static_cast<GxBlendMode>(arg0 & 0x3u);
    const auto src  = static_cast<uint8_t>((arg0 >> 8u) & 0x7u);
    const auto dst  = static_cast<uint8_t>((arg0 >> 16u) & 0x7u);
    const auto lop  = static_cast<uint8_t>(arg1 & 0xFu);
    static_cast<VjLiftSdkGxPerfPixelStubs*>(ctx)->gx_set_blend_mode(mode, src, dst, lop);
    return 0;
}

int32_t VjLiftSdkGxPerfPixelStubs::thunk_gx_set_color_update(void* ctx, uint32_t arg0, uint32_t) noexcept {
    if (!ctx) return -1;
    static_cast<VjLiftSdkGxPerfPixelStubs*>(ctx)->gx_set_color_update(arg0 != 0u);
    return 0;
}

int32_t VjLiftSdkGxPerfPixelStubs::thunk_gx_set_alpha_update(void* ctx, uint32_t arg0, uint32_t) noexcept {
    if (!ctx) return -1;
    static_cast<VjLiftSdkGxPerfPixelStubs*>(ctx)->gx_set_alpha_update(arg0 != 0u);
    return 0;
}

int32_t VjLiftSdkGxPerfPixelStubs::thunk_gx_set_z_mode(void* ctx, uint32_t arg0, uint32_t arg1) noexcept {
    if (!ctx) return -1;
    static_cast<VjLiftSdkGxPerfPixelStubs*>(ctx)->gx_set_z_mode(
        (arg0 & 1u) != 0u,
        static_cast<uint8_t>((arg0 >> 8u) & 0x7u),
        arg1 != 0u
    );
    return 0;
}

int32_t VjLiftSdkGxPerfPixelStubs::thunk_gx_set_z_comp_loc(void* ctx, uint32_t arg0, uint32_t) noexcept {
    if (!ctx) return -1;
    static_cast<VjLiftSdkGxPerfPixelStubs*>(ctx)->gx_set_z_comp_loc(arg0 != 0u);
    return 0;
}

int32_t VjLiftSdkGxPerfPixelStubs::thunk_gx_set_pixel_fmt(void* ctx, uint32_t arg0, uint32_t arg1) noexcept {
    if (!ctx) return -1;
    static_cast<VjLiftSdkGxPerfPixelStubs*>(ctx)->gx_set_pixel_fmt(
        static_cast<uint8_t>(arg0 & 0x7u),
        static_cast<uint8_t>(arg1 & 0x7u)
    );
    return 0;
}

int32_t VjLiftSdkGxPerfPixelStubs::thunk_gx_set_dither(void* ctx, uint32_t arg0, uint32_t) noexcept {
    if (!ctx) return -1;
    static_cast<VjLiftSdkGxPerfPixelStubs*>(ctx)->gx_set_dither(arg0 != 0u);
    return 0;
}

int32_t VjLiftSdkGxPerfPixelStubs::thunk_gx_set_dst_alpha(void* ctx, uint32_t arg0, uint32_t arg1) noexcept {
    if (!ctx) return -1;
    static_cast<VjLiftSdkGxPerfPixelStubs*>(ctx)->gx_set_dst_alpha(arg0 != 0u, static_cast<uint8_t>(arg1 & 0xFFu));
    return 0;
}

int32_t VjLiftSdkGxPerfPixelStubs::thunk_gx_set_field_mask(void* ctx, uint32_t arg0, uint32_t arg1) noexcept {
    if (!ctx) return -1;
    static_cast<VjLiftSdkGxPerfPixelStubs*>(ctx)->gx_set_field_mask(arg0 != 0u, arg1 != 0u);
    return 0;
}

int32_t VjLiftSdkGxPerfPixelStubs::thunk_gx_set_field_mode(void* ctx, uint32_t arg0, uint32_t arg1) noexcept {
    if (!ctx) return -1;
    static_cast<VjLiftSdkGxPerfPixelStubs*>(ctx)->gx_set_field_mode(arg0 != 0u, arg1 != 0u);
    return 0;
}

int32_t VjLiftSdkGxPerfPixelStubs::thunk_gx_clear_gp_metric(void* ctx, uint32_t, uint32_t) noexcept {
    if (!ctx) return -1;
    static_cast<VjLiftSdkGxPerfPixelStubs*>(ctx)->gx_clear_gp_metric();
    return 0;
}

int32_t VjLiftSdkGxPerfPixelStubs::thunk_gx_set_range_stub(void* ctx, uint32_t arg0, uint32_t arg1) noexcept {
    if (!ctx) return -1;
    static_cast<VjLiftSdkGxPerfPixelStubs*>(ctx)->gx_set_range_stub(
        std::bit_cast<float>(arg0),
        std::bit_cast<float>(arg1)
    );
    return 0;
}

const std::array<GxSdkSymbolDescriptor, kGxPerfPixelSymbolCount>&
VjLiftSdkGxPerfPixelStubs::symbol_table() noexcept {
    static const std::array<GxSdkSymbolDescriptor, kGxPerfPixelSymbolCount> kTable{{
        {kAddrGxShutdown,           "GXInit.o",  "__GXShutdown",         &VjLiftSdkGxPerfPixelStubs::thunk_gx_shutdown},
        {kAddrGxInit,               "GXInit.o",  "GXInit",               &VjLiftSdkGxPerfPixelStubs::thunk_gx_init},
        {kAddrGxInitGx,             "GXInit.o",  "__GXInitGX",           &VjLiftSdkGxPerfPixelStubs::thunk_gx_init_gx},
        {kAddrGxXfVtxSpecs,         "GXAttr.o",  "__GXXfVtxSpecs",       &VjLiftSdkGxPerfPixelStubs::thunk_gx_xf_vtx_specs},
        {kAddrGxSetVcd,             "GXAttr.o",  "__GXSetVCD",           &VjLiftSdkGxPerfPixelStubs::thunk_gx_set_vcd},
        {kAddrGxClearVtxDesc,       "GXAttr.o",  "GXClearVtxDesc",       &VjLiftSdkGxPerfPixelStubs::thunk_gx_clear_vtx_desc},
        {kAddrGxSetArray,           "GXAttr.o",  "GXSetArray",           &VjLiftSdkGxPerfPixelStubs::thunk_gx_set_array},
        {kAddrGxInvalidateVtxCache, "GXAttr.o",  "GXInvalidateVtxCache", &VjLiftSdkGxPerfPixelStubs::thunk_gx_invalidate_vtx_cache},
        {kAddrGxSetNumTexGens,      "GXAttr.o",  "GXSetNumTexGens",      &VjLiftSdkGxPerfPixelStubs::thunk_gx_set_num_tex_gens},
        {kAddrGxSetFog,             "GXPixel.o", "GXSetFog",             &VjLiftSdkGxPerfPixelStubs::thunk_gx_set_fog},
        {kAddrGxSetFogRangeAdj,     "GXPixel.o", "GXSetFogRangeAdj",     &VjLiftSdkGxPerfPixelStubs::thunk_gx_set_fog_range_adj},
        {kAddrGxSetBlendMode,       "GXPixel.o", "GXSetBlendMode",       &VjLiftSdkGxPerfPixelStubs::thunk_gx_set_blend_mode},
        {kAddrGxSetColorUpdate,     "GXPixel.o", "GXSetColorUpdate",     &VjLiftSdkGxPerfPixelStubs::thunk_gx_set_color_update},
        {kAddrGxSetAlphaUpdate,     "GXPixel.o", "GXSetAlphaUpdate",     &VjLiftSdkGxPerfPixelStubs::thunk_gx_set_alpha_update},
        {kAddrGxSetZMode,           "GXPixel.o", "GXSetZMode",           &VjLiftSdkGxPerfPixelStubs::thunk_gx_set_z_mode},
        {kAddrGxSetZCompLoc,        "GXPixel.o", "GXSetZCompLoc",        &VjLiftSdkGxPerfPixelStubs::thunk_gx_set_z_comp_loc},
        {kAddrGxSetPixelFmt,        "GXPixel.o", "GXSetPixelFmt",        &VjLiftSdkGxPerfPixelStubs::thunk_gx_set_pixel_fmt},
        {kAddrGxSetDither,          "GXPixel.o", "GXSetDither",          &VjLiftSdkGxPerfPixelStubs::thunk_gx_set_dither},
        {kAddrGxSetDstAlpha,        "GXPixel.o", "GXSetDstAlpha",        &VjLiftSdkGxPerfPixelStubs::thunk_gx_set_dst_alpha},
        {kAddrGxSetFieldMask,       "GXPixel.o", "GXSetFieldMask",       &VjLiftSdkGxPerfPixelStubs::thunk_gx_set_field_mask},
        {kAddrGxSetFieldMode,       "GXPixel.o", "GXSetFieldMode",       &VjLiftSdkGxPerfPixelStubs::thunk_gx_set_field_mode},
        {kAddrGxClearGpMetric,      "GXPerf.o",  "GXClearGPMetric",      &VjLiftSdkGxPerfPixelStubs::thunk_gx_clear_gp_metric},
        {kAddrGxSetRangeStub,       "GXStubs.o", "__GXSetRange",         &VjLiftSdkGxPerfPixelStubs::thunk_gx_set_range_stub}
    }};
    return kTable;
}

bool VjLiftSdkGxPerfPixelStubs::is_verified_symbol(uint32_t ppc_va) noexcept {
    for (const auto& entry : symbol_table()) {
        if (entry.ppc_va == ppc_va) {
            return true;
        }
    }
    return false;
}

DispatchRegisterStatus VjLiftSdkGxPerfPixelStubs::dispatch(
    uint32_t ppc_va,
    uint32_t arg0,
    uint32_t arg1,
    int32_t& out_return_code
) noexcept {
    out_return_code = -1;
    if ((ppc_va & 3u) != 0u) {
        ++dispatch_rejects_;
        return DispatchRegisterStatus::UnalignedAddress;
    }
    if (ppc_va < kGxPerfPixelTextStart || ppc_va >= kGxPerfPixelTextEnd) {
        ++dispatch_rejects_;
        return DispatchRegisterStatus::OutOfTextSection;
    }
    for (const auto& entry : symbol_table()) {
        if (entry.ppc_va == ppc_va) {
            out_return_code = entry.handler(this, arg0, arg1);
            ++dispatch_calls_;
            return DispatchRegisterStatus::Ok;
        }
    }
    ++dispatch_rejects_;
    return DispatchRegisterStatus::NonEntryHookRejected;
}

} // namespace vj::decompiled

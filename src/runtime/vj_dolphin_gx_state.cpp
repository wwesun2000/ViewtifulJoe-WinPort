#include "vj_dolphin_gx_state.hpp"

#include <cmath>
#include <cstring>

namespace vj::runtime {

namespace {

constexpr uint64_t kFnvOffsetBasis = 14695981039346656037ull;
constexpr uint64_t kFnvPrime       = 1099511628211ull;

inline void fnv_mix_u32(uint64_t& h, uint32_t v) noexcept {
    h ^= static_cast<uint64_t>(v & 0xFFu);         h *= kFnvPrime;
    h ^= static_cast<uint64_t>((v >> 8u) & 0xFFu); h *= kFnvPrime;
    h ^= static_cast<uint64_t>((v >> 16u) & 0xFFu); h *= kFnvPrime;
    h ^= static_cast<uint64_t>((v >> 24u) & 0xFFu); h *= kFnvPrime;
}

} // namespace

VjGxShadowState::VjGxShadowState() {
    reset();
}

float VjGxShadowState::u32_as_float(uint32_t v) noexcept {
    float f = 0.0f;
    std::memcpy(&f, &v, sizeof(float));
    return f;
}

int16_t VjGxShadowState::sign_extend_11(uint32_t v) noexcept {
    const uint32_t masked = v & 0x7FFu;
    if ((masked & 0x400u) != 0u) {
        return static_cast<int16_t>(masked | 0xF800u);
    }
    return static_cast<int16_t>(masked);
}

void VjGxShadowState::reset() noexcept {
    vcd_lo_ = 0u;
    vcd_hi_ = 0u;
    cp_matidx_a_ = 0u;
    cp_matidx_b_ = 0u;
    vat_a_.fill(0u);
    vat_b_.fill(0u);
    vat_c_.fill(0u);
    array_base_.fill(0u);
    array_stride_.fill(0u);

    xf_num_texgens_ = 0u;
    xf_texgen_.fill(0u);
    xf_dualtex_.fill(0u);
    xf_mat_color_ = {0xFFFFFFFFu, 0xFFFFFFFFu};
    xf_amb_color_ = {0xFFFFFFFFu, 0xFFFFFFFFu};
    xf_chan_ctrl_.fill(0u);
    viewport_ = GxViewportShadow{};
    proj_params_ = {1.0f, 0.0f, 1.0f, 0.0f, -1.0f, 0.0f};
    proj_type_ = 1u;
    rebuild_projection_mtx44();

    num_tev_stages_ = 1u;
    num_ind_stages_ = 0u;
    cull_mode_ = 0u;
    tev_stages_.fill(GxTevStageState{});
    ind_mtx_.fill(GxIndMtxState{});
    su_tex_size_.fill(GxSuTexSize{});
    cmode0_ = GxCMode0State{};
    cmode1_ = GxCMode1State{};
    zmode_ = GxZModeState{};
    alpha_compare_ = GxAlphaCompare{};
    early_z_ = true;
    scissor_ = GxScissorShadow{};
    for (auto& r : tev_regs_) r = {255, 255, 255, 255};
    for (auto& k : konst_regs_) k = {255, 255, 255, 255};
    tex_hints_.fill(GxBoundTexHint{});
}

void VjGxShadowState::set_texture_hint(uint32_t map_id, uint16_t width, uint16_t height, uint8_t format) noexcept {
    auto& h = tex_hints_[map_id & 7u];
    h.width = width;
    h.height = height;
    h.format = format;
    h.valid = (width > 0u && height > 0u);
}

void VjGxShadowState::write_cp_reg(uint8_t reg, uint32_t val) noexcept {
    if (reg == 0x30u) { cp_matidx_a_ = val; return; }
    if (reg == 0x40u) { cp_matidx_b_ = val; return; }
    if (reg == 0x50u) { vcd_lo_ = val; return; }
    if (reg == 0x60u) { vcd_hi_ = val; return; }
    if (reg >= 0x70u && reg <= 0x77u) { vat_a_[reg - 0x70u] = val; return; }
    if (reg >= 0x80u && reg <= 0x87u) { vat_b_[reg - 0x80u] = val; return; }
    if (reg >= 0x90u && reg <= 0x97u) { vat_c_[reg - 0x90u] = val; return; }
    if (reg >= 0xA0u && reg <= 0xAFu) { array_base_[reg - 0xA0u] = val; return; }
    if (reg >= 0xB0u && reg <= 0xBFu) { array_stride_[reg - 0xB0u] = val; return; }
}

void VjGxShadowState::rebuild_projection_mtx44() noexcept {
    for (auto& row : proj_mtx44_) row.fill(0.0f);
    if (proj_type_ == 0u) {
        // Flipper perspective projection matrix:
        // [ p0  0  p1  0 ]
        // [  0 p2  p3  0 ]
        // [  0  0  p4 p5 ]
        // [  0  0  -1  0 ]
        proj_mtx44_[0][0] = proj_params_[0];
        proj_mtx44_[0][2] = proj_params_[1];
        proj_mtx44_[1][1] = proj_params_[2];
        proj_mtx44_[1][2] = proj_params_[3];
        proj_mtx44_[2][2] = proj_params_[4];
        proj_mtx44_[2][3] = proj_params_[5];
        proj_mtx44_[3][2] = -1.0f;
    } else {
        // Flipper orthographic projection matrix:
        // [ p0  0  0  p1 ]
        // [  0 p2  0  p3 ]
        // [  0  0 p4  p5 ]
        // [  0  0  0   1 ]
        proj_mtx44_[0][0] = proj_params_[0];
        proj_mtx44_[0][3] = proj_params_[1];
        proj_mtx44_[1][1] = proj_params_[2];
        proj_mtx44_[1][3] = proj_params_[3];
        proj_mtx44_[2][2] = proj_params_[4];
        proj_mtx44_[2][3] = proj_params_[5];
        proj_mtx44_[3][3] = 1.0f;
    }
}

void VjGxShadowState::write_xf_reg(uint16_t addr, uint32_t val) noexcept {
    if (addr == 0x100Au || addr == 0x100Bu) { xf_amb_color_[addr - 0x100Au] = val; return; }
    if (addr == 0x100Cu || addr == 0x100Du) { xf_mat_color_[addr - 0x100Cu] = val; return; }
    if (addr >= 0x100Eu && addr <= 0x1011u) { xf_chan_ctrl_[addr - 0x100Eu] = val; return; }

    if (addr >= 0x101Au && addr <= 0x101Fu) {
        const float f = u32_as_float(val);
        switch (addr) {
            case 0x101Au: viewport_.half_w   = f; break;
            case 0x101Bu: viewport_.half_h   = f; break;
            case 0x101Cu: viewport_.z_range  = f; break;
            case 0x101Du: viewport_.x_origin = f; break;
            case 0x101Eu: viewport_.y_origin = f; break;
            case 0x101Fu: viewport_.far_z    = f; break;
            default: break;
        }
        viewport_.valid = true;
        return;
    }

    if (addr >= 0x1020u && addr <= 0x1025u) {
        proj_params_[addr - 0x1020u] = u32_as_float(val);
        rebuild_projection_mtx44();
        return;
    }
    if (addr == 0x1026u) {
        proj_type_ = val & 1u;
        rebuild_projection_mtx44();
        return;
    }
    if (addr == 0x103Fu) {
        xf_num_texgens_ = val & 0xFu;
        return;
    }
    if (addr >= 0x1040u && addr <= 0x1047u) {
        xf_texgen_[addr - 0x1040u] = val;
        return;
    }
    if (addr >= 0x1050u && addr <= 0x1057u) {
        xf_dualtex_[addr - 0x1050u] = val;
        return;
    }
}

void VjGxShadowState::write_bp_reg(uint8_t reg, uint32_t val) noexcept {
    const uint32_t v24 = val & 0x00FFFFFFu;

    if (reg == 0x00u) { // GENMODE
        num_tev_stages_ = ((v24 >> 10u) & 0xFu) + 1u;
        cull_mode_      = (v24 >> 14u) & 0x3u;
        num_ind_stages_ = (v24 >> 16u) & 0x7u;
        return;
    }

    // IND_MTX 0..2 (0x06..0x0E)
    if (reg >= 0x06u && reg <= 0x0Eu) {
        const uint32_t off = reg - 0x06u;
        const uint32_t mtx_idx = off / 3u;
        const uint32_t sub = off % 3u;
        auto& m = ind_mtx_[mtx_idx];
        const int16_t c0 = sign_extend_11(v24 & 0x7FFu);
        const int16_t c1 = sign_extend_11((v24 >> 11u) & 0x7FFu);
        const uint8_t s_bits = static_cast<uint8_t>((v24 >> 22u) & 0x3u);
        if (sub == 0u) { m.ma = c0; m.mb = c1; m.s0 = s_bits; }
        else if (sub == 1u) { m.mc = c0; m.md = c1; m.s1 = s_bits; }
        else { m.me = c0; m.mf = c1; m.s2 = s_bits; }
        const int raw_scale = static_cast<int>((static_cast<uint32_t>(m.s2) << 4u) |
                                               (static_cast<uint32_t>(m.s1) << 2u) |
                                               static_cast<uint32_t>(m.s0));
        m.scale = static_cast<int8_t>(raw_scale - 17);
        return;
    }

    // Scissor TL/BR (0x20, 0x21)
    if (reg == 0x20u) {
        scissor_.y0 = static_cast<int32_t>(v24 & 0x7FFu) - 342;
        scissor_.x0 = static_cast<int32_t>((v24 >> 12u) & 0x7FFu) - 342;
        scissor_.valid = true;
        return;
    }
    if (reg == 0x21u) {
        scissor_.y1 = static_cast<int32_t>(v24 & 0x7FFu) - 342;
        scissor_.x1 = static_cast<int32_t>((v24 >> 12u) & 0x7FFu) - 342;
        scissor_.valid = true;
        return;
    }

    // TREV / TEV_ORDER (0x28..0x2F -> pairs of stages)
    if (reg >= 0x28u && reg <= 0x2Fu) {
        const uint32_t base = static_cast<uint32_t>(reg - 0x28u) * 2u;
        auto& st0 = tev_stages_[base];
        st0.tex_map    = static_cast<uint8_t>(v24 & 0x7u);
        st0.tex_coord  = static_cast<uint8_t>((v24 >> 3u) & 0x7u);
        st0.tex_enable = ((v24 >> 6u) & 1u) != 0u;
        st0.color_chan = static_cast<uint8_t>((v24 >> 7u) & 0x7u);

        auto& st1 = tev_stages_[base + 1u];
        st1.tex_map    = static_cast<uint8_t>((v24 >> 12u) & 0x7u);
        st1.tex_coord  = static_cast<uint8_t>((v24 >> 15u) & 0x7u);
        st1.tex_enable = ((v24 >> 18u) & 1u) != 0u;
        st1.color_chan = static_cast<uint8_t>((v24 >> 19u) & 0x7u);
        return;
    }

    // SU_SSIZE / SU_TSIZE (0x30..0x3F)
    if (reg >= 0x30u && reg <= 0x3Fu) {
        const uint32_t coord = static_cast<uint32_t>(reg - 0x30u) >> 1u;
        const bool is_t = ((reg - 0x30u) & 1u) != 0u;
        auto& su = su_tex_size_[coord];
        const uint16_t scale = static_cast<uint16_t>((v24 & 0xFFFFu) + 1u);
        if (!is_t) {
            su.s_scale    = scale;
            su.range_bias = ((v24 >> 16u) & 1u) != 0u;
            su.cyl_wrap   = ((v24 >> 17u) & 1u) != 0u;
            su.s_written  = true;
        } else {
            su.t_scale   = scale;
            su.t_written = true;
        }
        return;
    }

    // ZMODE (0x40)
    if (reg == 0x40u) {
        zmode_.raw           = v24;
        zmode_.test_enable   = (v24 & 1u) != 0u;
        zmode_.func          = static_cast<uint8_t>((v24 >> 1u) & 0x7u);
        zmode_.update_enable = ((v24 >> 4u) & 1u) != 0u;
        return;
    }

    // CMODE0 (0x41)
    if (reg == 0x41u) {
        cmode0_.raw            = v24;
        cmode0_.blend_enable   = (v24 & 1u) != 0u;
        cmode0_.logicop_enable = ((v24 >> 1u) & 1u) != 0u;
        cmode0_.dither         = ((v24 >> 2u) & 1u) != 0u;
        cmode0_.color_update   = ((v24 >> 3u) & 1u) != 0u;
        cmode0_.alpha_update   = ((v24 >> 4u) & 1u) != 0u;
        cmode0_.dst_factor     = static_cast<uint8_t>((v24 >> 5u) & 0x7u);
        cmode0_.src_factor     = static_cast<uint8_t>((v24 >> 8u) & 0x7u);
        cmode0_.subtract       = ((v24 >> 11u) & 1u) != 0u;
        cmode0_.logic_op       = static_cast<uint8_t>((v24 >> 12u) & 0xFu);
        return;
    }

    // CMODE1 (0x42)
    if (reg == 0x42u) {
        cmode1_.raw                = v24;
        cmode1_.const_alpha        = static_cast<uint8_t>(v24 & 0xFFu);
        cmode1_.const_alpha_enable = ((v24 >> 8u) & 1u) != 0u;
        return;
    }

    // PE_CONTROL (0x43)
    if (reg == 0x43u) {
        early_z_ = ((v24 >> 6u) & 1u) != 0u;
        return;
    }

    // TEV_COLOR_ENV (0xC0..0xDE even) and TEV_ALPHA_ENV (0xC1..0xDF odd)
    if (reg >= 0xC0u && reg <= 0xDFu) {
        const uint32_t stage = static_cast<uint32_t>(reg - 0xC0u) >> 1u;
        const bool is_alpha = ((reg - 0xC0u) & 1u) != 0u;
        auto& st = tev_stages_[stage];
        if (!is_alpha) {
            st.raw_color_env = v24;
            st.color_d       = static_cast<uint8_t>(v24 & 0xFu);
            st.color_c       = static_cast<uint8_t>((v24 >> 4u) & 0xFu);
            st.color_b       = static_cast<uint8_t>((v24 >> 8u) & 0xFu);
            st.color_a       = static_cast<uint8_t>((v24 >> 12u) & 0xFu);
            st.color_bias    = static_cast<uint8_t>((v24 >> 16u) & 0x3u);
            st.color_op      = static_cast<uint8_t>((v24 >> 18u) & 0x1u);
            st.color_clamp   = ((v24 >> 19u) & 1u) != 0u;
            st.color_scale   = static_cast<uint8_t>((v24 >> 20u) & 0x3u);
            st.color_dest    = static_cast<uint8_t>((v24 >> 22u) & 0x3u);
        } else {
            st.raw_alpha_env = v24;
            st.rswap         = static_cast<uint8_t>(v24 & 0x3u);
            st.tswap         = static_cast<uint8_t>((v24 >> 2u) & 0x3u);
            st.alpha_d       = static_cast<uint8_t>((v24 >> 4u) & 0x7u);
            st.alpha_c       = static_cast<uint8_t>((v24 >> 7u) & 0x7u);
            st.alpha_b       = static_cast<uint8_t>((v24 >> 10u) & 0x7u);
            st.alpha_a       = static_cast<uint8_t>((v24 >> 13u) & 0x7u);
            st.alpha_bias    = static_cast<uint8_t>((v24 >> 16u) & 0x3u);
            st.alpha_op      = static_cast<uint8_t>((v24 >> 18u) & 0x1u);
            st.alpha_clamp   = ((v24 >> 19u) & 1u) != 0u;
            st.alpha_scale   = static_cast<uint8_t>((v24 >> 20u) & 0x3u);
            st.alpha_dest    = static_cast<uint8_t>((v24 >> 22u) & 0x3u);
        }
        return;
    }

    // TEV_REGISTERL / TEV_REGISTERH (0xE0..0xE7)
    if (reg >= 0xE0u && reg <= 0xE7u) {
        const uint32_t idx = static_cast<uint32_t>(reg - 0xE0u) >> 1u;
        const bool is_high = ((reg - 0xE0u) & 1u) != 0u;
        const bool is_konst = ((v24 >> 23u) & 1u) != 0u;
        auto& target = is_konst ? konst_regs_[idx] : tev_regs_[idx];
        const int16_t lo11 = sign_extend_11(v24 & 0x7FFu);
        const int16_t hi11 = sign_extend_11((v24 >> 12u) & 0x7FFu);
        if (!is_high) {
            target[0] = lo11; // R
            target[3] = hi11; // A
        } else {
            target[2] = lo11; // B
            target[1] = hi11; // G
        }
        return;
    }

    // AlphaCompare (0xF3)
    if (reg == 0xF3u) {
        alpha_compare_.raw   = v24;
        alpha_compare_.ref0  = static_cast<uint8_t>(v24 & 0xFFu);
        alpha_compare_.ref1  = static_cast<uint8_t>((v24 >> 8u) & 0xFFu);
        alpha_compare_.comp0 = static_cast<uint8_t>((v24 >> 16u) & 0x7u);
        alpha_compare_.comp1 = static_cast<uint8_t>((v24 >> 19u) & 0x7u);
        alpha_compare_.logic = static_cast<uint8_t>((v24 >> 22u) & 0x3u);
        return;
    }

    // TEV_KSEL (0xF6..0xFD)
    if (reg >= 0xF6u && reg <= 0xFDu) {
        const uint32_t base = static_cast<uint32_t>(reg - 0xF6u) * 2u;
        tev_stages_[base].kcsel      = static_cast<uint8_t>((v24 >> 4u) & 0x1Fu);
        tev_stages_[base].kasel      = static_cast<uint8_t>((v24 >> 9u) & 0x1Fu);
        tev_stages_[base + 1u].kcsel = static_cast<uint8_t>((v24 >> 14u) & 0x1Fu);
        tev_stages_[base + 1u].kasel = static_cast<uint8_t>((v24 >> 19u) & 0x1Fu);
        return;
    }
}

uint64_t VjGxShadowState::compute_pipeline_hash() const noexcept {
    uint64_t h = kFnvOffsetBasis;
    fnv_mix_u32(h, num_tev_stages_);
    fnv_mix_u32(h, cull_mode_);
    fnv_mix_u32(h, cmode0_.raw);
    fnv_mix_u32(h, cmode1_.raw);
    fnv_mix_u32(h, zmode_.raw);
    fnv_mix_u32(h, alpha_compare_.raw);
    fnv_mix_u32(h, proj_type_);
    for (uint32_t i = 0u; i < num_tev_stages_ && i < kMaxTevStages; ++i) {
        const auto& st = tev_stages_[i];
        fnv_mix_u32(h, st.raw_color_env);
        fnv_mix_u32(h, st.raw_alpha_env);
        const uint32_t order_pack = static_cast<uint32_t>(st.tex_map) |
                                    (static_cast<uint32_t>(st.tex_coord) << 4u) |
                                    (st.tex_enable ? 0x100u : 0u) |
                                    (static_cast<uint32_t>(st.kcsel) << 12u) |
                                    (static_cast<uint32_t>(st.kasel) << 20u);
        fnv_mix_u32(h, order_pack);
    }
    return h;
}

TevValidationReport VjGxShadowState::validate_tev_pipeline() const {
    TevValidationReport rep{};
    rep.active_stage_count = num_tev_stages_;
    rep.pipeline_hash = compute_pipeline_hash();

    if (num_tev_stages_ == 0u || num_tev_stages_ > kMaxTevStages) {
        rep.valid = false;
        rep.warnings.push_back("Active TEV stage count out of [1..16] range.");
        return rep;
    }

    // Final active stage should write to GX_TEVPREV (0) for color & alpha
    const auto& last = tev_stages_[num_tev_stages_ - 1u];
    if (last.color_dest != 0u) {
        rep.warnings.push_back("Final active TEV stage does not write color output to GX_TEVPREV (reg 0).");
    }
    if (last.alpha_dest != 0u) {
        rep.warnings.push_back("Final active TEV stage does not write alpha output to GX_TEVPREV (reg 0).");
    }

    // Check stages referencing texture color (GX_CC_TEXC=8 / GX_CC_TEXA=9) without tex_enable
    for (uint32_t i = 0u; i < num_tev_stages_; ++i) {
        const auto& st = tev_stages_[i];
        const bool uses_tex_c =
            (st.color_a == 8u || st.color_b == 8u || st.color_c == 8u || st.color_d == 8u ||
             st.color_a == 9u || st.color_b == 9u || st.color_c == 9u || st.color_d == 9u);
        if (uses_tex_c && !st.tex_enable) {
            rep.warnings.push_back("TEV stage " + std::to_string(i) + " samples TEXC/TEXA while tex_enable is false.");
        }
    }
    return rep;
}

CelPassClassification VjGxShadowState::detect_cel_pass() const {
    CelPassClassification out{};
    out.is_2d_ortho  = (proj_type_ == 1u);
    out.writes_color = cmode0_.color_update;
    out.writes_depth = zmode_.update_enable;

    // 1. Depth-clear / depth-prime mask quad: ZMODE GX_ALWAYS (7) + Z write + color write disabled
    if (zmode_.test_enable && zmode_.func == 7u && zmode_.update_enable && !cmode0_.color_update) {
        out.kind = CelPassKind::DepthClearMask;
        out.reason = "ZMODE GX_ALWAYS with z_update=1 and CMODE0 color_update=0 (depth clear/mask quad)";
        return out;
    }

    // 2. 512x448 VFX overlay pass (Slow / Mach / Zoom / Film border) under ortho projection
    const bool vp_512x448 = viewport_.valid &&
        std::fabs(viewport_.width() - 512.0f) <= 2.0f &&
        std::fabs(viewport_.height() - 448.0f) <= 2.0f;
    const bool sc_512x448 = scissor_.valid &&
        scissor_.width() == 512 &&
        scissor_.height() == 448;
    if (out.is_2d_ortho && (vp_512x448 || sc_512x448) && (cmode0_.blend_enable || cmode0_.subtract)) {
        out.kind = CelPassKind::Vfx512x448Overlay;
        out.is_vfx_512x448 = true;
        out.reason = "Ortho 512x448 blended/subtractive fullscreen VFX film overlay";
        return out;
    }

    // 3. Regular 2D Ortho UI / HUD pass
    if (out.is_2d_ortho) {
        out.kind = CelPassKind::Ui2DOrtho;
        out.reason = "Orthographic 2D UI / HUD draw";
        return out;
    }

    // 4. 3D Backface Ink Outline pass (inverted-hull cel outline: GX_CULL_FRONT == 1)
    if (cull_mode_ == 1u) {
        bool any_tex = false;
        for (uint32_t i = 0u; i < num_tev_stages_ && i < kMaxTevStages; ++i) {
            if (tev_stages_[i].tex_enable) {
                any_tex = true;
                break;
            }
        }
        if (!any_tex || num_tev_stages_ == 1u) {
            out.kind = CelPassKind::BackfaceInkOutline;
            out.is_backface_outline = true;
            out.reason = "3D GX_CULL_FRONT backface inverted-hull ink outline pass";
            return out;
        }
    }

    // 5. Toon Ramp Cel-Shading pass:
    //    - 1D/narrow toon ramp texture hint (height <= 4, width >= 16) bound to an active TEV stage, OR
    //    - Multi-stage TEV (>= 2 stages) with lighting/konst ramp modulation
    bool has_toon_ramp_tex = false;
    uint32_t tex_stage_count = 0u;
    for (uint32_t i = 0u; i < num_tev_stages_ && i < kMaxTevStages; ++i) {
        const auto& st = tev_stages_[i];
        if (!st.tex_enable) continue;
        ++tex_stage_count;
        const auto& hint = tex_hints_[st.tex_map & 7u];
        if (hint.valid && hint.height <= 4u && hint.width >= 16u) {
            has_toon_ramp_tex = true;
        }
    }
    if (has_toon_ramp_tex || (num_tev_stages_ >= 2u && tex_stage_count >= 1u)) {
        out.kind = CelPassKind::ToonRampShading;
        out.uses_toon_ramp = true;
        out.reason = has_toon_ramp_tex
            ? "3D pass sampling 1D toon-ramp LUT texture"
            : "3D multi-stage TEV cel/toon lighting ramp pass";
        return out;
    }

    out.kind = CelPassKind::Standard3D;
    out.reason = "Standard 3D perspective geometry pass";
    return out;
}

} // namespace vj::runtime

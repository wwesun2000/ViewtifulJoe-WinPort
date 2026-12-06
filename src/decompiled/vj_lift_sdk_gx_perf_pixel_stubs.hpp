#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Lifted Dolphin GX SDK Units:
// GXAttr.o, GXInit.o, GXPixel.o, GXPerf.o & GXStubs.o Hardware Parity
// Standalone C++20 (/std:c++20 /W4 /utf-8), zero <windows.h> dependency.
// Every 0x80xxxxxx address is verified verbatim from re_data/vj_sdk_matches.json
// and re_data/vj_text_symbols.json (GVFJ08 rev 0).
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

#include "decompiled/vj_decomp_dispatch_registry.hpp"
#include "runtime/vj_dolphin_gx_state.hpp"

namespace vj::decompiled {

// Verified GVFJ08 .text bounds from re_data/vj_text_symbols.json
inline constexpr uint32_t kGxPerfPixelTextStart = 0x80003100u;
inline constexpr uint32_t kGxPerfPixelTextEnd   = 0x801F6760u;

// Verified SDK entry-point addresses from re_data/vj_sdk_matches.json
inline constexpr uint32_t kAddrGxShutdown            = 0x801E684Cu; // GXInit.o: __GXShutdown
inline constexpr uint32_t kAddrGxInit                = 0x801E69DCu; // GXInit.o: GXInit
inline constexpr uint32_t kAddrGxInitGx              = 0x801E726Cu; // GXInit.o: __GXInitGX
inline constexpr uint32_t kAddrGxXfVtxSpecs          = 0x801E82B8u; // GXAttr.o: __GXXfVtxSpecs
inline constexpr uint32_t kAddrGxSetVcd              = 0x801E8AD4u; // GXAttr.o: __GXSetVCD
inline constexpr uint32_t kAddrGxClearVtxDesc        = 0x801E8E00u; // GXAttr.o: GXClearVtxDesc
inline constexpr uint32_t kAddrGxSetArray            = 0x801E9824u; // GXAttr.o: GXSetArray
inline constexpr uint32_t kAddrGxInvalidateVtxCache  = 0x801E98B0u; // GXAttr.o: GXInvalidateVtxCache
inline constexpr uint32_t kAddrGxSetNumTexGens       = 0x801E9B90u; // GXAttr.o: GXSetNumTexGens
inline constexpr uint32_t kAddrGxSetFog              = 0x801ED334u; // GXPixel.o: GXSetFog
inline constexpr uint32_t kAddrGxSetFogRangeAdj      = 0x801ED550u; // GXPixel.o: GXSetFogRangeAdj
inline constexpr uint32_t kAddrGxSetBlendMode        = 0x801ED650u; // GXPixel.o: GXSetBlendMode
inline constexpr uint32_t kAddrGxSetColorUpdate      = 0x801ED6A4u; // GXPixel.o: GXSetColorUpdate
inline constexpr uint32_t kAddrGxSetAlphaUpdate      = 0x801ED6D0u; // GXPixel.o: GXSetAlphaUpdate
inline constexpr uint32_t kAddrGxSetZMode            = 0x801ED6FCu; // GXPixel.o: GXSetZMode
inline constexpr uint32_t kAddrGxSetZCompLoc         = 0x801ED730u; // GXPixel.o: GXSetZCompLoc
inline constexpr uint32_t kAddrGxSetPixelFmt         = 0x801ED768u; // GXPixel.o: GXSetPixelFmt
inline constexpr uint32_t kAddrGxSetDither           = 0x801ED850u; // GXPixel.o: GXSetDither
inline constexpr uint32_t kAddrGxSetDstAlpha         = 0x801ED87Cu; // GXPixel.o: GXSetDstAlpha
inline constexpr uint32_t kAddrGxSetFieldMask        = 0x801ED8B8u; // GXPixel.o: GXSetFieldMask
inline constexpr uint32_t kAddrGxSetFieldMode        = 0x801ED8F0u; // GXPixel.o: GXSetFieldMode
inline constexpr uint32_t kAddrGxClearGpMetric       = 0x801EEB7Cu; // GXPerf.o: GXClearGPMetric
inline constexpr uint32_t kAddrGxSetRangeStub        = 0x801EEB8Cu; // GXStubs.o: __GXSetRange

inline constexpr size_t kGxPerfPixelSymbolCount = 23u;

enum class GxBlendMode : uint8_t {
    None     = 0u,
    Blend    = 1u,
    Logic    = 2u,
    Subtract = 3u
};

enum class GxFogKind : uint8_t {
    None         = 0u,
    PerspLin     = 2u,
    PerspExp     = 4u,
    PerspExp2    = 5u,
    PerspRevExp  = 6u,
    PerspRevExp2 = 7u,
    OrthoLin     = 10u,
    OrthoExp     = 12u,
    OrthoExp2    = 13u,
    OrthoRevExp  = 14u,
    OrthoRevExp2 = 15u
};

struct GxBpRegWrite {
    uint8_t  reg   = 0u;
    uint32_t value = 0u;
};

struct GxFogState {
    GxFogKind fog_type     = GxFogKind::None;
    float     start_z      = 0.0f;
    float     end_z        = 1.0f;
    float     near_z_plane = 0.1f;
    float     far_z_plane  = 1000.0f;
    uint8_t   color_r      = 0u;
    uint8_t   color_g      = 0u;
    uint8_t   color_b      = 0u;
    uint8_t   color_a      = 255u;
    uint32_t  bp_ee        = 0u;
    uint32_t  bp_ef        = 0u;
    uint32_t  bp_f0        = 0u;
    uint32_t  bp_f1        = 0u;
    uint32_t  bp_f2        = 0u;
    bool      range_adj_enable = false;
    uint16_t  range_adj_center = 320u;
    std::array<uint16_t, 10> range_adj_table{};
};

struct GxPixelControlState {
    uint32_t pe_control_raw = 0u; // BP 0x43
    uint8_t  pixel_fmt      = 0u; // RGB8_Z24
    uint8_t  z_fmt16        = 0u; // LINEAR
    bool     zcomp_before_tex = true;
    uint32_t field_mask_raw = 0x00000003u; // BP 0x44 (even + odd enabled)
    bool     even_mask      = true;
    bool     odd_mask       = true;
    uint32_t field_mode_raw = 0u; // BP 0x68
    bool     field_mode     = false;
    bool     half_aspect    = false;
};

struct GxAttrShadowState {
    uint32_t vcd_lo            = 0u;
    uint32_t vcd_hi            = 0u;
    uint32_t xf_vtx_specs      = 0u; // XF 0x1008
    uint32_t num_tex_gens      = 0u; // XF 0x103F
    bool     vcd_dirty         = false;
    uint64_t vtx_cache_invalidations = 0ull;
    std::array<uint32_t, 16> array_base{};
    std::array<uint32_t, 16> array_stride{};
};

struct GxPerfCounters {
    uint32_t gp0_metric_val  = 0u;
    uint32_t gp1_metric_val  = 0u;
    uint32_t xf_metric_val   = 0u;
    uint32_t vcache_metric   = 0u;
    uint64_t clear_count     = 0ull;
};

struct GxSdkSymbolDescriptor {
    uint32_t         ppc_va = 0u;
    std::string_view unit_name{};
    std::string_view symbol_name{};
    LiftedDispatchFn handler = nullptr;
};

class VjLiftSdkGxPerfPixelStubs {
public:
    VjLiftSdkGxPerfPixelStubs();

    // ---- GXInit.o (respects GXInit non-break rules: preserves active FIFO metadata) ----
    void gx_init(uint32_t fifo_base, uint32_t fifo_size) noexcept;
    void gx_init_gx() noexcept;
    void gx_shutdown() noexcept;

    // ---- GXAttr.o ----
    void gx_clear_vtx_desc() noexcept;
    void gx_set_vcd(uint32_t vcd_lo, uint32_t vcd_hi) noexcept;
    void gx_xf_vtx_specs(uint8_t num_colors, uint8_t num_normals, uint8_t num_texcoords) noexcept;
    void gx_set_array(uint8_t attr_index, uint32_t base_addr, uint8_t stride_bytes) noexcept;
    void gx_invalidate_vtx_cache() noexcept;
    void gx_set_num_tex_gens(uint8_t num_tex_gens) noexcept;

    // ---- GXPixel.o (exact Flipper BP CMODE0 / CMODE1 / ZMODE / PE_CONTROL / FOG parity) ----
    void gx_set_blend_mode(GxBlendMode mode, uint8_t src_factor, uint8_t dst_factor, uint8_t logic_op) noexcept;
    void gx_set_color_update(bool enable) noexcept;
    void gx_set_alpha_update(bool enable) noexcept;
    void gx_set_dither(bool enable) noexcept;
    void gx_set_dst_alpha(bool enable, uint8_t const_alpha) noexcept;
    void gx_set_z_mode(bool compare_enable, uint8_t compare_func, bool update_enable) noexcept;
    void gx_set_z_comp_loc(bool before_tex) noexcept;
    void gx_set_pixel_fmt(uint8_t pixel_fmt, uint8_t z_fmt16) noexcept;
    void gx_set_field_mask(bool odd_mask, bool even_mask) noexcept;
    void gx_set_field_mode(bool field_mode, bool half_aspect) noexcept;
    void gx_set_fog(
        GxFogKind fog_type,
        float start_z,
        float end_z,
        float near_z_plane,
        float far_z_plane,
        uint8_t color_r,
        uint8_t color_g,
        uint8_t color_b,
        uint8_t color_a
    ) noexcept;
    void gx_set_fog_range_adj(bool enable, uint16_t center, const std::array<uint16_t, 10>& table) noexcept;

    // ---- GXPerf.o ----
    void gx_clear_gp_metric() noexcept;
    void record_perf_sample(uint32_t gp0, uint32_t gp1, uint32_t xf, uint32_t vcache) noexcept;

    // ---- GXStubs.o ----
    void gx_set_range_stub(float near_z_val, float fg_side_x) noexcept;

    // ---- Verified Dispatch & Registry Integration ----
    [[nodiscard]] static const std::array<GxSdkSymbolDescriptor, kGxPerfPixelSymbolCount>& symbol_table() noexcept;
    [[nodiscard]] static bool is_verified_symbol(uint32_t ppc_va) noexcept;

    [[nodiscard]] DispatchRegisterStatus dispatch(
        uint32_t ppc_va,
        uint32_t arg0,
        uint32_t arg1,
        int32_t& out_return_code
    ) noexcept;

    template <typename RegistryT>
    size_t register_into(RegistryT& registry, bool register_entry_points = true) const {
        size_t registered = 0u;
        for (const auto& sym : symbol_table()) {
            if (register_entry_points) {
                (void)registry.register_known_entry_point(sym.ppc_va, sym.symbol_name);
            }
            const auto st = registry.register_handler(sym.ppc_va, sym.symbol_name, sym.handler, true);
            if (st == DispatchRegisterStatus::Ok) {
                ++registered;
            }
        }
        return registered;
    }

    template <typename ShadowStateT>
    size_t replay_bp_writes_to(ShadowStateT& shadow_state) const noexcept {
        for (const auto& w : bp_write_log_) {
            shadow_state.write_bp_reg(w.reg, w.value);
        }
        return bp_write_log_.size();
    }

    // ---- State Accessors ----
    [[nodiscard]] bool initialized() const noexcept { return initialized_; }
    [[nodiscard]] bool shutdown_called() const noexcept { return shutdown_called_; }
    [[nodiscard]] uint32_t fifo_base() const noexcept { return fifo_base_; }
    [[nodiscard]] uint32_t fifo_size() const noexcept { return fifo_size_; }
    [[nodiscard]] const vj::runtime::GxCMode0State& cmode0() const noexcept { return cmode0_; }
    [[nodiscard]] const vj::runtime::GxCMode1State& cmode1() const noexcept { return cmode1_; }
    [[nodiscard]] const vj::runtime::GxZModeState& zmode() const noexcept { return zmode_; }
    [[nodiscard]] const GxPixelControlState& pixel_control() const noexcept { return pixel_ctrl_; }
    [[nodiscard]] const GxFogState& fog() const noexcept { return fog_; }
    [[nodiscard]] const GxAttrShadowState& attr() const noexcept { return attr_; }
    [[nodiscard]] const GxPerfCounters& perf() const noexcept { return perf_; }
    [[nodiscard]] float stub_near_z() const noexcept { return stub_near_z_; }
    [[nodiscard]] float stub_fg_side_x() const noexcept { return stub_fg_side_x_; }
    [[nodiscard]] uint64_t dispatch_call_count() const noexcept { return dispatch_calls_; }
    [[nodiscard]] uint64_t dispatch_reject_count() const noexcept { return dispatch_rejects_; }
    [[nodiscard]] const std::vector<GxBpRegWrite>& bp_write_log() const noexcept { return bp_write_log_; }
    void clear_bp_write_log() noexcept { bp_write_log_.clear(); }

private:
    void rebuild_cmode0_raw() noexcept;
    void rebuild_cmode1_raw() noexcept;
    void rebuild_zmode_raw() noexcept;
    void rebuild_pe_control_raw() noexcept;
    void emit_bp(uint8_t reg, uint32_t value) noexcept;

    // Static LiftedDispatchFn trampolines for all 23 verified addresses
    static int32_t thunk_gx_shutdown(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_gx_init(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_gx_init_gx(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_gx_xf_vtx_specs(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_gx_set_vcd(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_gx_clear_vtx_desc(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_gx_set_array(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_gx_invalidate_vtx_cache(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_gx_set_num_tex_gens(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_gx_set_fog(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_gx_set_fog_range_adj(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_gx_set_blend_mode(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_gx_set_color_update(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_gx_set_alpha_update(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_gx_set_z_mode(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_gx_set_z_comp_loc(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_gx_set_pixel_fmt(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_gx_set_dither(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_gx_set_dst_alpha(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_gx_set_field_mask(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_gx_set_field_mode(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_gx_clear_gp_metric(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;
    static int32_t thunk_gx_set_range_stub(void* ctx, uint32_t arg0, uint32_t arg1) noexcept;

    bool                         initialized_     = false;
    bool                         shutdown_called_ = false;
    uint32_t                     fifo_base_       = 0u;
    uint32_t                     fifo_size_       = 0u;
    vj::runtime::GxCMode0State   cmode0_{};
    vj::runtime::GxCMode1State   cmode1_{};
    vj::runtime::GxZModeState    zmode_{};
    GxPixelControlState          pixel_ctrl_{};
    GxFogState                   fog_{};
    GxAttrShadowState            attr_{};
    GxPerfCounters               perf_{};
    float                        stub_near_z_     = 0.0f;
    float                        stub_fg_side_x_  = 0.0f;
    uint64_t                     dispatch_calls_  = 0ull;
    uint64_t                     dispatch_rejects_ = 0ull;
    std::vector<GxBpRegWrite>    bp_write_log_{};
};

} // namespace vj::decompiled

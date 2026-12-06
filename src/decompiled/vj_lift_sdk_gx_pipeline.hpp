#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Lifted Dolphin GX Pipeline SDK
// Covers verified GVFJ08 Rev 0 units:
//   GXAttr.o / GXBump.o / GXDisplayList.o / GXGeometry.o / GXLight.o /
//   GXPixel.o / GXTev.o / GXTexture.o / GXTransform.o
// Every 0x80xxxxxx address is verified verbatim against
// re_data/vj_sdk_matches.json and re_data/vj_text_symbols.json.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>

#include "decompiled/vj_decomp_dispatch_registry.hpp"
#include "runtime/vj_ppc_runtime.hpp"

namespace vj::decompiled {

namespace gx_pipeline_addrs {

// GXAttr.o (6 verified entries)
inline constexpr uint32_t kGXXfVtxSpecs        = 0x801E82B8u;
inline constexpr uint32_t kGXSetVCD            = 0x801E8AD4u;
inline constexpr uint32_t kGXClearVtxDesc      = 0x801E8E00u;
inline constexpr uint32_t kGXSetArray          = 0x801E9824u;
inline constexpr uint32_t kGXInvalidateVtxCache = 0x801E98B0u;
inline constexpr uint32_t kGXSetNumTexGens     = 0x801E9B90u;

// GXGeometry.o (9 verified entries)
inline constexpr uint32_t kGXSetDirtyState     = 0x801EA394u;
inline constexpr uint32_t kGXBegin             = 0x801EA434u;
inline constexpr uint32_t kGXSendFlushPrim     = 0x801EA524u;
inline constexpr uint32_t kGXSetLineWidth      = 0x801EA5ACu;
inline constexpr uint32_t kGXSetPointSize      = 0x801EA5F4u;
inline constexpr uint32_t kGXEnableTexOffsets  = 0x801EA63Cu;
inline constexpr uint32_t kGXSetCullMode       = 0x801EA698u;
inline constexpr uint32_t kGXSetCoPlanar       = 0x801EA6E4u;
inline constexpr uint32_t kGXSetGenMode        = 0x801EA720u;

// GXLight.o (6 verified entries)
inline constexpr uint32_t kGXInitLightAttn     = 0x801EB108u;
inline constexpr uint32_t kGXInitLightDir      = 0x801EB2C4u;
inline constexpr uint32_t kGXLoadLightObjImm   = 0x801EB2ECu;
inline constexpr uint32_t kGXSetChanAmbColor   = 0x801EB368u;
inline constexpr uint32_t kGXSetChanMatColor   = 0x801EB45Cu;
inline constexpr uint32_t kGXSetNumChans       = 0x801EB550u;

// GXTexture.o (14 verified entries)
inline constexpr uint32_t kGXInitTexObjCI          = 0x801EBB5Cu;
inline constexpr uint32_t kGXInitTexObjLOD         = 0x801EBBA4u;
inline constexpr uint32_t kGXLoadTexObjPreLoaded   = 0x801EBD40u;
inline constexpr uint32_t kGXLoadTexObj            = 0x801EBED8u;
inline constexpr uint32_t kGXInitTlutObj           = 0x801EBF2Cu;
inline constexpr uint32_t kGXLoadTlut              = 0x801EBF74u;
inline constexpr uint32_t kGXInitTexCacheRegion    = 0x801EC010u;
inline constexpr uint32_t kGXInitTlutRegion        = 0x801EC130u;
inline constexpr uint32_t kGXInvalidateTexAll      = 0x801EC178u;
inline constexpr uint32_t kGXSetTexRegionCallback  = 0x801EC1C0u;
inline constexpr uint32_t kGXSetTlutRegionCallback = 0x801EC1D4u;
inline constexpr uint32_t kSetSURegs               = 0x801EC1E8u;
inline constexpr uint32_t kGXSetSUTexRegs          = 0x801EC2A0u;
inline constexpr uint32_t kGXSetTmemConfig         = 0x801EC41Cu;

// GXBump.o (9 verified entries)
inline constexpr uint32_t kGXSetTevIndirect      = 0x801EC65Cu;
inline constexpr uint32_t kGXSetIndTexMtx        = 0x801EC6F8u;
inline constexpr uint32_t kGXSetIndTexCoordScale = 0x801EC858u;
inline constexpr uint32_t kGXSetIndTexOrder      = 0x801EC9D4u;
inline constexpr uint32_t kGXSetNumIndStages     = 0x801ECAE8u;
inline constexpr uint32_t kGXSetTevDirect        = 0x801ECB10u;
inline constexpr uint32_t kGXSetTevIndWarp       = 0x801ECB58u;
inline constexpr uint32_t kGXUpdateBPMask        = 0x801ECBBCu;
inline constexpr uint32_t kGXFlushTextureState   = 0x801ECC88u;

// GXTev.o (13 verified entries)
inline constexpr uint32_t kGXSetTevOp            = 0x801ECCACu;
inline constexpr uint32_t kGXSetTevColorIn       = 0x801ECD38u;
inline constexpr uint32_t kGXSetTevAlphaIn       = 0x801ECD7Cu;
inline constexpr uint32_t kGXSetTevColorOp       = 0x801ECDC0u;
inline constexpr uint32_t kGXSetTevAlphaOp       = 0x801ECE28u;
inline constexpr uint32_t kGXSetTevKColorSel     = 0x801ECE90u;
inline constexpr uint32_t kGXSetTevKAlphaSel     = 0x801ECEFCu;
inline constexpr uint32_t kGXSetTevSwapMode      = 0x801ECF68u;
inline constexpr uint32_t kGXSetTevSwapModeTable = 0x801ECFBCu;
inline constexpr uint32_t kGXSetAlphaCompare     = 0x801ED054u;
inline constexpr uint32_t kGXSetZTexture         = 0x801ED0A8u;
inline constexpr uint32_t kGXSetTevOrder         = 0x801ED12Cu;
inline constexpr uint32_t kGXSetNumTevStages     = 0x801ED304u;

// GXPixel.o (12 verified entries)
inline constexpr uint32_t kGXSetFog          = 0x801ED334u;
inline constexpr uint32_t kGXSetFogRangeAdj  = 0x801ED550u;
inline constexpr uint32_t kGXSetBlendMode    = 0x801ED650u;
inline constexpr uint32_t kGXSetColorUpdate  = 0x801ED6A4u;
inline constexpr uint32_t kGXSetAlphaUpdate  = 0x801ED6D0u;
inline constexpr uint32_t kGXSetZMode        = 0x801ED6FCu;
inline constexpr uint32_t kGXSetZCompLoc     = 0x801ED730u;
inline constexpr uint32_t kGXSetPixelFmt     = 0x801ED768u;
inline constexpr uint32_t kGXSetDither       = 0x801ED850u;
inline constexpr uint32_t kGXSetDstAlpha     = 0x801ED87Cu;
inline constexpr uint32_t kGXSetFieldMask    = 0x801ED8B8u;
inline constexpr uint32_t kGXSetFieldMode    = 0x801ED8F0u;

// GXDisplayList.o (1 verified entry)
inline constexpr uint32_t kGXCallDisplayList = 0x801ED96Cu;

// GXTransform.o (15 verified entries)
inline constexpr uint32_t kGXProject             = 0x801ED9DCu;
inline constexpr uint32_t kGXSetProjection       = 0x801EDB50u;
inline constexpr uint32_t kGXSetProjectionv      = 0x801EDC04u;
inline constexpr uint32_t kGXGetProjectionv      = 0x801EDCC4u;
inline constexpr uint32_t kGXLoadPosMtxImm       = 0x801EDD24u;
inline constexpr uint32_t kGXLoadNrmMtxImm       = 0x801EDD74u;
inline constexpr uint32_t kGXSetCurrentMtx       = 0x801EDDC4u;
inline constexpr uint32_t kGXLoadTexMtxImm       = 0x801EDDFCu;
inline constexpr uint32_t kGXSetViewportJitter   = 0x801EDEB0u;
inline constexpr uint32_t kGXSetViewport         = 0x801EDFB4u;
inline constexpr uint32_t kGXGetViewportv        = 0x801EDFD8u;
inline constexpr uint32_t kGXSetScissor          = 0x801EE010u;
inline constexpr uint32_t kGXSetScissorBoxOffset = 0x801EE0A0u;
inline constexpr uint32_t kGXSetClipMode         = 0x801EE0E0u;
inline constexpr uint32_t kGXSetMatrixIndex      = 0x801EE108u;

} // namespace gx_pipeline_addrs

struct GxVtxArraySlot {
    uint32_t base_va = 0u;
    uint8_t  stride  = 0u;
};

struct GxLightSlot {
    uint32_t color_rgba = 0u;
    float    a0 = 1.0f;
    float    a1 = 0.0f;
    float    a2 = 0.0f;
    float    k0 = 1.0f;
    float    k1 = 0.0f;
    float    k2 = 0.0f;
    float    pos_x = 0.0f;
    float    pos_y = 0.0f;
    float    pos_z = 0.0f;
    float    dir_x = 0.0f;
    float    dir_y = 0.0f;
    float    dir_z = -1.0f;
    uint64_t load_count = 0u;
};

struct GxTexSlot {
    uint32_t tex_obj_va = 0u;
    uint32_t region_va  = 0u;
    uint32_t image_va   = 0u;
    uint16_t width      = 0u;
    uint16_t height     = 0u;
    uint8_t  format     = 0u;
    uint32_t tlut_name  = 0u;
    uint64_t load_count = 0u;
};

struct GxTevStageState {
    uint8_t color_a = 0u;
    uint8_t color_b = 0u;
    uint8_t color_c = 0u;
    uint8_t color_d = 0u;
    uint8_t alpha_a = 0u;
    uint8_t alpha_b = 0u;
    uint8_t alpha_c = 0u;
    uint8_t alpha_d = 0u;
    uint8_t color_op = 0u;
    uint8_t color_bias = 0u;
    uint8_t color_scale = 0u;
    bool    color_clamp = true;
    uint8_t color_reg_id = 0u;
    uint8_t alpha_op = 0u;
    uint8_t alpha_bias = 0u;
    uint8_t alpha_scale = 0u;
    bool    alpha_clamp = true;
    uint8_t alpha_reg_id = 0u;
    uint8_t kcolor_sel = 0u;
    uint8_t kalpha_sel = 0u;
    uint8_t ras_swap = 0u;
    uint8_t tex_swap = 0u;
    uint8_t tex_coord = 0xFFu;
    uint8_t tex_map   = 0xFFu;
    uint8_t chan_id   = 0xFFu;
    uint8_t ind_stage = 0u;
    uint8_t ind_format = 0u;
    uint8_t ind_bias = 0u;
    uint8_t ind_mtx_id = 0u;
    uint8_t ind_wrap_s = 0u;
    uint8_t ind_wrap_t = 0u;
    bool    ind_add_prev = false;
    bool    ind_utc_lod = false;
    uint8_t ind_alpha_sel = 0u;
};

struct GxPipelineState {
    // GXAttr
    uint32_t vcd_lo = 0u;
    uint32_t vcd_hi = 0u;
    uint32_t dirty_state = 0u;
    uint8_t  num_tex_gens = 0u;
    uint32_t vtx_cache_invalidations = 0u;
    uint32_t xf_vtx_specs_updates = 0u;
    std::array<GxVtxArraySlot, 26u> vtx_arrays{};

    // GXGeometry
    uint8_t  last_prim_type = 0u;
    uint8_t  last_vtx_fmt   = 0u;
    uint16_t last_vtx_count = 0u;
    uint64_t begin_count    = 0u;
    uint32_t flush_prim_count = 0u;
    uint8_t  line_width     = 6u;
    uint8_t  line_tex_off   = 0u;
    uint8_t  point_size     = 6u;
    uint8_t  point_tex_off  = 0u;
    uint8_t  cull_mode      = 0u;
    bool     coplanar       = false;
    uint32_t gen_mode_updates = 0u;
    std::array<uint8_t, 8u> tex_line_offsets{};
    std::array<uint8_t, 8u> tex_point_offsets{};

    // GXLight
    uint8_t  num_chans = 0u;
    std::array<uint32_t, 4u> chan_amb_rgba{};
    std::array<uint32_t, 4u> chan_mat_rgba{};
    std::array<GxLightSlot, 8u> lights{};

    // GXTexture
    std::array<GxTexSlot, 8u> bound_textures{};
    std::array<uint32_t, 20u> bound_tluts{};
    uint32_t tex_region_cb_va  = 0u;
    uint32_t tlut_region_cb_va = 0u;
    uint32_t tex_invalidate_count = 0u;
    uint32_t su_reg_updates = 0u;
    uint32_t tmem_config = 0u;

    // GXBump
    uint8_t  num_ind_stages = 0u;
    std::array<std::array<float, 6u>, 3u> ind_mtx{};
    std::array<int8_t, 3u> ind_mtx_scale_exp{};
    std::array<uint8_t, 4u> ind_scale_s{};
    std::array<uint8_t, 4u> ind_scale_t{};
    std::array<uint8_t, 4u> ind_tex_coord{};
    std::array<uint8_t, 4u> ind_tex_map{};
    uint32_t bp_mask = 0xFFFFFFu;
    uint32_t tex_state_flushes = 0u;

    // GXTev
    uint8_t  num_tev_stages = 1u;
    std::array<GxTevStageState, 16u> tev_stages{};
    std::array<std::array<uint8_t, 4u>, 4u> swap_tables{};
    uint8_t  alpha_comp0 = 7u;
    uint8_t  alpha_ref0  = 0u;
    uint8_t  alpha_op    = 0u;
    uint8_t  alpha_comp1 = 7u;
    uint8_t  alpha_ref1  = 0u;
    uint8_t  ztex_op     = 0u;
    uint8_t  ztex_fmt    = 0u;
    uint32_t ztex_bias   = 0u;

    // GXPixel
    uint8_t  fog_type    = 0u;
    float    fog_startz  = 0.0f;
    float    fog_endz    = 0.0f;
    float    fog_nearz   = 0.0f;
    float    fog_farz    = 0.0f;
    uint32_t fog_color   = 0u;
    bool     fog_range_adj_enable = false;
    uint16_t fog_range_center = 0u;
    uint8_t  blend_type  = 0u;
    uint8_t  blend_src   = 1u;
    uint8_t  blend_dst   = 0u;
    uint8_t  blend_logic = 0u;
    bool     color_update = true;
    bool     alpha_update = false;
    bool     z_compare_enable = true;
    uint8_t  z_func = 3u;
    bool     z_update_enable = true;
    bool     z_before_tex = true;
    uint8_t  pixel_fmt = 0u;
    uint8_t  z_fmt     = 0u;
    bool     dither_enable = false;
    bool     dst_alpha_enable = false;
    uint8_t  dst_alpha_val = 0u;
    bool     odd_field_mask = true;
    bool     even_field_mask = true;
    bool     field_mode = false;
    bool     half_aspect = false;

    // GXDisplayList
    uint64_t display_list_calls = 0u;
    uint64_t display_list_bytes = 0u;
    uint32_t last_display_list_va = 0u;

    // GXTransform
    uint32_t proj_type = 0u;
    std::array<float, 7u> projectionv{};
    uint32_t current_mtx_id = 0u;
    std::array<std::array<float, 12u>, 10u> pos_mtx{};
    std::array<std::array<float, 9u>, 10u>  nrm_mtx{};
    std::array<std::array<float, 12u>, 10u> tex_mtx{};
    std::array<float, 6u> viewportv{0.0f, 0.0f, 640.0f, 480.0f, 0.0f, 1.0f};
    uint32_t scissor_x = 0u;
    uint32_t scissor_y = 0u;
    uint32_t scissor_w = 640u;
    uint32_t scissor_h = 480u;
    int32_t  scissor_offset_x = 0;
    int32_t  scissor_offset_y = 0;
    uint32_t clip_mode = 0u;
    uint32_t matrix_index_updates = 0u;

    uint64_t total_dispatched_calls = 0u;

    void reset() noexcept { *this = GxPipelineState{}; }
};

struct GxPipelineLiftContext {
    vj::runtime::PPCContext* cpu   = nullptr;
    vj::runtime::Memory*     mem   = nullptr;
    GxPipelineState*         state = nullptr;
};

struct GxPipelineRegistrationResult {
    size_t registered_count = 0u;
    size_t failed_count     = 0u;
    size_t total_attempted  = 0u;
};

// Registers all 85 verified GX pipeline SDK entry-point hooks into `reg`.
[[nodiscard]] GxPipelineRegistrationResult register_gx_pipeline_hooks(
    DecompDispatchRegistry& reg,
    bool allow_override = false);

// Helper returning the exact verified entry-point table (zero fabricated addresses).
struct GxVerifiedSymbolEntry {
    uint32_t    ppc_va;
    const char* unit_name;
    const char* symbol_name;
};

[[nodiscard]] const GxVerifiedSymbolEntry* gx_pipeline_verified_symbols(size_t& out_count) noexcept;

} // namespace vj::decompiled

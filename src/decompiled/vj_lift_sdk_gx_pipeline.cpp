#include "decompiled/vj_lift_sdk_gx_pipeline.hpp"

#include <algorithm>
#include <cmath>

namespace vj::decompiled {

namespace {

inline bool validate_ctx(void* user_ctx, GxPipelineLiftContext*& out_ctx) noexcept {
    if (!user_ctx) return false;
    auto* ctx = static_cast<GxPipelineLiftContext*>(user_ctx);
    if (!ctx->cpu || !ctx->mem || !ctx->state) return false;
    out_ctx = ctx;
    return true;
}

inline int32_t finish_call(GxPipelineLiftContext* ctx, int32_t rc = 0) noexcept {
    ++ctx->state->total_dispatched_calls;
    ctx->cpu->pc = ctx->cpu->lr & 0xFFFFFFFCu;
    return rc;
}

inline size_t light_id_to_index(uint32_t light_id) noexcept {
    if (light_id == 0u) return 0u;
    for (size_t i = 0u; i < 8u; ++i) {
        if ((light_id & (1u << i)) != 0u) return i;
    }
    return light_id & 7u;
}

// ============================================================================
// GXAttr.o Handlers
// ============================================================================

int32_t h_GXXfVtxSpecs(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ++ctx->state->xf_vtx_specs_updates;
    return finish_call(ctx);
}

int32_t h_GXSetVCD(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ctx->state->dirty_state &= ~0x00000001u;
    return finish_call(ctx);
}

int32_t h_GXClearVtxDesc(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ctx->state->vcd_lo = 0u;
    ctx->state->vcd_hi = 0u;
    ctx->state->dirty_state |= 0x00000008u;
    return finish_call(ctx);
}

int32_t h_GXSetArray(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t attr = ctx->cpu->r[3];
    const uint32_t base_va = ctx->cpu->r[4];
    const uint8_t stride = static_cast<uint8_t>(ctx->cpu->r[5] & 0xFFu);
    if (attr < ctx->state->vtx_arrays.size()) {
        ctx->state->vtx_arrays[attr].base_va = base_va;
        ctx->state->vtx_arrays[attr].stride = stride;
    }
    return finish_call(ctx);
}

int32_t h_GXInvalidateVtxCache(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ++ctx->state->vtx_cache_invalidations;
    ctx->mem->write_u8(vj::runtime::kGcFifoAddr, 0x48u);
    return finish_call(ctx);
}

int32_t h_GXSetNumTexGens(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ctx->state->num_tex_gens = static_cast<uint8_t>(ctx->cpu->r[3] & 0x0Fu);
    ctx->state->dirty_state |= 0x00000004u;
    return finish_call(ctx);
}

// ============================================================================
// GXGeometry.o Handlers
// ============================================================================

int32_t h_GXSetDirtyState(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ctx->state->dirty_state = 0u;
    return finish_call(ctx);
}

int32_t h_GXBegin(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint8_t prim = static_cast<uint8_t>(ctx->cpu->r[3] & 0xF8u);
    const uint8_t vtxfmt = static_cast<uint8_t>(ctx->cpu->r[4] & 0x07u);
    const uint16_t nverts = static_cast<uint16_t>(ctx->cpu->r[5] & 0xFFFFu);
    ctx->state->last_prim_type = prim;
    ctx->state->last_vtx_fmt = vtxfmt;
    ctx->state->last_vtx_count = nverts;
    ++ctx->state->begin_count;
    ctx->state->dirty_state = 0u;
    ctx->mem->write_u8(vj::runtime::kGcFifoAddr, static_cast<uint8_t>(prim | vtxfmt));
    ctx->mem->write_u16(vj::runtime::kGcFifoAddr, nverts);
    return finish_call(ctx);
}

int32_t h_GXSendFlushPrim(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ++ctx->state->flush_prim_count;
    return finish_call(ctx);
}

int32_t h_GXSetLineWidth(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ctx->state->line_width = static_cast<uint8_t>(ctx->cpu->r[3] & 0xFFu);
    ctx->state->line_tex_off = static_cast<uint8_t>(ctx->cpu->r[4] & 0x07u);
    return finish_call(ctx);
}

int32_t h_GXSetPointSize(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ctx->state->point_size = static_cast<uint8_t>(ctx->cpu->r[3] & 0xFFu);
    ctx->state->point_tex_off = static_cast<uint8_t>(ctx->cpu->r[4] & 0x07u);
    return finish_call(ctx);
}

int32_t h_GXEnableTexOffsets(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t coord = ctx->cpu->r[3] & 7u;
    ctx->state->tex_line_offsets[coord] = static_cast<uint8_t>(ctx->cpu->r[4] != 0u ? 1u : 0u);
    ctx->state->tex_point_offsets[coord] = static_cast<uint8_t>(ctx->cpu->r[5] != 0u ? 1u : 0u);
    return finish_call(ctx);
}

int32_t h_GXSetCullMode(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ctx->state->cull_mode = static_cast<uint8_t>(ctx->cpu->r[3] & 0x03u);
    ctx->state->dirty_state |= 0x00000004u;
    return finish_call(ctx);
}

int32_t h_GXSetCoPlanar(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ctx->state->coplanar = (ctx->cpu->r[3] != 0u);
    return finish_call(ctx);
}

int32_t h_GXSetGenMode(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ++ctx->state->gen_mode_updates;
    return finish_call(ctx);
}

// ============================================================================
// GXLight.o Handlers
// ============================================================================

int32_t h_GXInitLightAttn(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t obj_va = ctx->cpu->r[3];
    if (!ctx->mem->is_valid_range(obj_va, 64u)) return finish_call(ctx, -2);
    // Dolphin GXLightObj layout: +0x10..+0x24 = a0, a1, a2, k0, k1, k2 (BE floats)
    for (uint32_t i = 0u; i < 6u; ++i) {
        ctx->mem->write_f32(obj_va + 0x10u + i * 4u, static_cast<float>(ctx->cpu->f[1u + i]));
    }
    return finish_call(ctx);
}

int32_t h_GXInitLightDir(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t obj_va = ctx->cpu->r[3];
    if (!ctx->mem->is_valid_range(obj_va, 64u)) return finish_call(ctx, -2);
    // Dolphin GXInitLightDir stores negated direction at +0x34, +0x38, +0x3C
    ctx->mem->write_f32(obj_va + 0x34u, -static_cast<float>(ctx->cpu->f[1]));
    ctx->mem->write_f32(obj_va + 0x38u, -static_cast<float>(ctx->cpu->f[2]));
    ctx->mem->write_f32(obj_va + 0x3Cu, -static_cast<float>(ctx->cpu->f[3]));
    return finish_call(ctx);
}

int32_t h_GXLoadLightObjImm(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t obj_va = ctx->cpu->r[3];
    const size_t idx = light_id_to_index(ctx->cpu->r[4]);
    if (!ctx->mem->is_valid_range(obj_va, 64u)) return finish_call(ctx, -2);
    GxLightSlot& slot = ctx->state->lights[idx];
    slot.color_rgba = ctx->mem->read_u32(obj_va + 0x0Cu);
    slot.a0 = ctx->mem->read_f32(obj_va + 0x10u);
    slot.a1 = ctx->mem->read_f32(obj_va + 0x14u);
    slot.a2 = ctx->mem->read_f32(obj_va + 0x18u);
    slot.k0 = ctx->mem->read_f32(obj_va + 0x1Cu);
    slot.k1 = ctx->mem->read_f32(obj_va + 0x20u);
    slot.k2 = ctx->mem->read_f32(obj_va + 0x24u);
    slot.pos_x = ctx->mem->read_f32(obj_va + 0x28u);
    slot.pos_y = ctx->mem->read_f32(obj_va + 0x2Cu);
    slot.pos_z = ctx->mem->read_f32(obj_va + 0x30u);
    slot.dir_x = ctx->mem->read_f32(obj_va + 0x34u);
    slot.dir_y = ctx->mem->read_f32(obj_va + 0x38u);
    slot.dir_z = ctx->mem->read_f32(obj_va + 0x3Cu);
    ++slot.load_count;
    return finish_call(ctx);
}

int32_t h_GXSetChanAmbColor(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t chan = ctx->cpu->r[3] & 3u;
    ctx->state->chan_amb_rgba[chan] = ctx->cpu->r[4];
    return finish_call(ctx);
}

int32_t h_GXSetChanMatColor(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t chan = ctx->cpu->r[3] & 3u;
    ctx->state->chan_mat_rgba[chan] = ctx->cpu->r[4];
    return finish_call(ctx);
}

int32_t h_GXSetNumChans(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ctx->state->num_chans = static_cast<uint8_t>(ctx->cpu->r[3] & 0x03u);
    ctx->state->dirty_state |= 0x00000004u;
    return finish_call(ctx);
}

// ============================================================================
// GXTexture.o Handlers
// ============================================================================

int32_t h_GXInitTexObjCI(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t obj_va = ctx->cpu->r[3];
    if (!ctx->mem->is_valid_range(obj_va, 32u)) return finish_call(ctx, -2);
    const uint32_t image_va = ctx->cpu->r[4];
    const uint16_t width = static_cast<uint16_t>(ctx->cpu->r[5] & 0xFFFFu);
    const uint16_t height = static_cast<uint16_t>(ctx->cpu->r[6] & 0xFFFFu);
    const uint32_t format = ctx->cpu->r[7] & 0xFFu;
    const uint32_t wrap_s = ctx->cpu->r[8] & 0x03u;
    const uint32_t wrap_t = ctx->cpu->r[9] & 0x03u;
    const uint32_t tlut_name = ctx->cpu->r[10];
    const uint32_t mode0 = wrap_s | (wrap_t << 2u);
    const uint32_t img0 = (static_cast<uint32_t>(width - 1u) & 0x3FFu) |
                          ((static_cast<uint32_t>(height - 1u) & 0x3FFu) << 10u) |
                          ((format & 0x0Fu) << 20u);
    const uint32_t img3 = (image_va & 0x03FFFFFFu) >> 5u;
    ctx->mem->write_u32(obj_va + 0x00u, mode0);
    ctx->mem->write_u32(obj_va + 0x08u, img0);
    ctx->mem->write_u32(obj_va + 0x0Cu, img3);
    ctx->mem->write_u32(obj_va + 0x10u, tlut_name);
    ctx->mem->write_u32(obj_va + 0x14u, format);
    return finish_call(ctx);
}

int32_t h_GXInitTexObjLOD(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t obj_va = ctx->cpu->r[3];
    if (!ctx->mem->is_valid_range(obj_va, 32u)) return finish_call(ctx, -2);
    const float min_lod = std::clamp<float>(static_cast<float>(ctx->cpu->f[1]), 0.0f, 10.0f);
    const float max_lod = std::clamp<float>(static_cast<float>(ctx->cpu->f[2]), 0.0f, 10.0f);
    const uint32_t min_q = static_cast<uint32_t>(min_lod * 16.0f) & 0xFFu;
    const uint32_t max_q = static_cast<uint32_t>(max_lod * 16.0f) & 0xFFu;
    ctx->mem->write_u32(obj_va + 0x04u, min_q | (max_q << 8u));
    return finish_call(ctx);
}

int32_t h_GXLoadTexObjPreLoaded(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t obj_va = ctx->cpu->r[3];
    const uint32_t region_va = ctx->cpu->r[4];
    const uint32_t map_id = ctx->cpu->r[5] & 7u;
    if (!ctx->mem->is_valid_range(obj_va, 32u)) return finish_call(ctx, -2);
    const uint32_t img0 = ctx->mem->read_u32(obj_va + 0x08u);
    const uint32_t img3 = ctx->mem->read_u32(obj_va + 0x0Cu);
    GxTexSlot& slot = ctx->state->bound_textures[map_id];
    slot.tex_obj_va = obj_va;
    slot.region_va = region_va;
    slot.width = static_cast<uint16_t>((img0 & 0x3FFu) + 1u);
    slot.height = static_cast<uint16_t>(((img0 >> 10u) & 0x3FFu) + 1u);
    slot.format = static_cast<uint8_t>((img0 >> 20u) & 0x0Fu);
    slot.image_va = vj::runtime::kGcRamBase | ((img3 & 0x001FFFFFu) << 5u);
    slot.tlut_name = ctx->mem->read_u32(obj_va + 0x10u);
    ++slot.load_count;
    return finish_call(ctx);
}

int32_t h_GXLoadTexObj(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t obj_va = ctx->cpu->r[3];
    const uint32_t map_id = ctx->cpu->r[4] & 7u;
    if (!ctx->mem->is_valid_range(obj_va, 32u)) return finish_call(ctx, -2);
    const uint32_t img0 = ctx->mem->read_u32(obj_va + 0x08u);
    const uint32_t img3 = ctx->mem->read_u32(obj_va + 0x0Cu);
    GxTexSlot& slot = ctx->state->bound_textures[map_id];
    slot.tex_obj_va = obj_va;
    slot.width = static_cast<uint16_t>((img0 & 0x3FFu) + 1u);
    slot.height = static_cast<uint16_t>(((img0 >> 10u) & 0x3FFu) + 1u);
    slot.format = static_cast<uint8_t>((img0 >> 20u) & 0x0Fu);
    slot.image_va = vj::runtime::kGcRamBase | ((img3 & 0x001FFFFFu) << 5u);
    slot.tlut_name = ctx->mem->read_u32(obj_va + 0x10u);
    ++slot.load_count;
    return finish_call(ctx);
}

int32_t h_GXInitTlutObj(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t obj_va = ctx->cpu->r[3];
    if (!ctx->mem->is_valid_range(obj_va, 12u)) return finish_call(ctx, -2);
    const uint32_t lut_va = ctx->cpu->r[4];
    const uint32_t fmt = ctx->cpu->r[5] & 0x03u;
    const uint16_t n_entries = static_cast<uint16_t>(ctx->cpu->r[6] & 0xFFFFu);
    ctx->mem->write_u32(obj_va + 0x00u, fmt);
    ctx->mem->write_u32(obj_va + 0x04u, (lut_va & 0x03FFFFFFu) >> 5u);
    ctx->mem->write_u16(obj_va + 0x08u, n_entries);
    return finish_call(ctx);
}

int32_t h_GXLoadTlut(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t obj_va = ctx->cpu->r[3];
    const uint32_t tlut_name = ctx->cpu->r[4];
    if (tlut_name < ctx->state->bound_tluts.size()) {
        ctx->state->bound_tluts[tlut_name] = obj_va;
    }
    return finish_call(ctx);
}

int32_t h_GXInitTexCacheRegion(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t reg_va = ctx->cpu->r[3];
    if (!ctx->mem->is_valid_range(reg_va, 16u)) return finish_call(ctx, -2);
    ctx->mem->write_u32(reg_va + 0x00u, ctx->cpu->r[4]);
    ctx->mem->write_u32(reg_va + 0x04u, ctx->cpu->r[5]);
    ctx->mem->write_u32(reg_va + 0x08u, ctx->cpu->r[6]);
    ctx->mem->write_u32(reg_va + 0x0Cu, ctx->cpu->r[7]);
    return finish_call(ctx);
}

int32_t h_GXInitTlutRegion(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t reg_va = ctx->cpu->r[3];
    if (!ctx->mem->is_valid_range(reg_va, 16u)) return finish_call(ctx, -2);
    ctx->mem->write_u32(reg_va + 0x00u, ctx->cpu->r[4]);
    ctx->mem->write_u32(reg_va + 0x04u, ctx->cpu->r[5]);
    return finish_call(ctx);
}

int32_t h_GXInvalidateTexAll(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ++ctx->state->tex_invalidate_count;
    return finish_call(ctx);
}

int32_t h_GXSetTexRegionCallback(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t prev = ctx->state->tex_region_cb_va;
    ctx->state->tex_region_cb_va = ctx->cpu->r[3];
    ctx->cpu->r[3] = prev;
    return finish_call(ctx);
}

int32_t h_GXSetTlutRegionCallback(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t prev = ctx->state->tlut_region_cb_va;
    ctx->state->tlut_region_cb_va = ctx->cpu->r[3];
    ctx->cpu->r[3] = prev;
    return finish_call(ctx);
}

int32_t h_SetSURegs(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ++ctx->state->su_reg_updates;
    return finish_call(ctx);
}

int32_t h_GXSetSUTexRegs(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ++ctx->state->su_reg_updates;
    return finish_call(ctx);
}

int32_t h_GXSetTmemConfig(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ctx->state->tmem_config = ctx->cpu->r[3];
    return finish_call(ctx);
}

// ============================================================================
// GXBump.o Handlers
// ============================================================================

int32_t h_GXSetTevIndirect(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t stage = ctx->cpu->r[3] & 0x0Fu;
    GxTevStageState& st = ctx->state->tev_stages[stage];
    st.ind_stage = static_cast<uint8_t>(ctx->cpu->r[4] & 3u);
    st.ind_format = static_cast<uint8_t>(ctx->cpu->r[5] & 3u);
    st.ind_bias = static_cast<uint8_t>(ctx->cpu->r[6] & 7u);
    st.ind_mtx_id = static_cast<uint8_t>(ctx->cpu->r[7] & 0x0Fu);
    st.ind_wrap_s = static_cast<uint8_t>(ctx->cpu->r[8] & 7u);
    st.ind_wrap_t = static_cast<uint8_t>(ctx->cpu->r[9] & 7u);
    st.ind_add_prev = (ctx->cpu->r[10] != 0u);
    return finish_call(ctx);
}

int32_t h_GXSetIndTexMtx(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t mtx_id = ctx->cpu->r[3];
    const uint32_t offset_va = ctx->cpu->r[4];
    const int8_t scale_exp = static_cast<int8_t>(ctx->cpu->r[5] & 0xFFu);
    if (mtx_id >= 1u && mtx_id <= 3u && ctx->mem->is_valid_range(offset_va, 24u)) {
        const size_t slot = static_cast<size_t>(mtx_id - 1u);
        for (size_t i = 0u; i < 6u; ++i) {
            ctx->state->ind_mtx[slot][i] = ctx->mem->read_f32(offset_va + static_cast<uint32_t>(i * 4u));
        }
        ctx->state->ind_mtx_scale_exp[slot] = scale_exp;
    }
    return finish_call(ctx);
}

int32_t h_GXSetIndTexCoordScale(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t stage = ctx->cpu->r[3] & 3u;
    ctx->state->ind_scale_s[stage] = static_cast<uint8_t>(ctx->cpu->r[4] & 0x0Fu);
    ctx->state->ind_scale_t[stage] = static_cast<uint8_t>(ctx->cpu->r[5] & 0x0Fu);
    return finish_call(ctx);
}

int32_t h_GXSetIndTexOrder(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t stage = ctx->cpu->r[3] & 3u;
    ctx->state->ind_tex_coord[stage] = static_cast<uint8_t>(ctx->cpu->r[4] & 7u);
    ctx->state->ind_tex_map[stage] = static_cast<uint8_t>(ctx->cpu->r[5] & 7u);
    return finish_call(ctx);
}

int32_t h_GXSetNumIndStages(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ctx->state->num_ind_stages = static_cast<uint8_t>(ctx->cpu->r[3] & 7u);
    return finish_call(ctx);
}

int32_t h_GXSetTevDirect(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t stage = ctx->cpu->r[3] & 0x0Fu;
    GxTevStageState& st = ctx->state->tev_stages[stage];
    st.ind_stage = 0u;
    st.ind_format = 0u;
    st.ind_bias = 0u;
    st.ind_mtx_id = 0u;
    st.ind_wrap_s = 0u;
    st.ind_wrap_t = 0u;
    st.ind_add_prev = false;
    st.ind_utc_lod = false;
    st.ind_alpha_sel = 0u;
    return finish_call(ctx);
}

int32_t h_GXSetTevIndWarp(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t stage = ctx->cpu->r[3] & 0x0Fu;
    GxTevStageState& st = ctx->state->tev_stages[stage];
    st.ind_stage = static_cast<uint8_t>(ctx->cpu->r[4] & 3u);
    st.ind_bias = (ctx->cpu->r[5] != 0u) ? 7u : 0u;
    st.ind_wrap_s = (ctx->cpu->r[6] != 0u) ? 6u : 0u;
    st.ind_wrap_t = (ctx->cpu->r[6] != 0u) ? 6u : 0u;
    st.ind_mtx_id = static_cast<uint8_t>(ctx->cpu->r[7] & 0x0Fu);
    return finish_call(ctx);
}

int32_t h_GXUpdateBPMask(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ctx->state->bp_mask = ctx->cpu->r[3] & 0x00FFFFFFu;
    return finish_call(ctx);
}

int32_t h_GXFlushTextureState(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ++ctx->state->tex_state_flushes;
    return finish_call(ctx);
}

// ============================================================================
// GXTev.o Handlers
// ============================================================================

int32_t h_GXSetTevOp(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t stage = ctx->cpu->r[3] & 0x0Fu;
    const uint32_t mode = ctx->cpu->r[4];
    GxTevStageState& st = ctx->state->tev_stages[stage];
    const uint8_t ras_c = (stage == 0u) ? 10u : 0u; // GX_CC_RASC vs GX_CC_CPREV
    const uint8_t ras_a = (stage == 0u) ? 5u : 0u;  // GX_CA_RASA vs GX_CA_APREV
    switch (mode) {
        case 0u: // GX_MODULATE
            st.color_a = 15u; st.color_b = ras_c; st.color_c = 8u; st.color_d = 15u;
            st.alpha_a = 7u;  st.alpha_b = ras_a; st.alpha_c = 4u; st.alpha_d = 7u;
            break;
        case 1u: // GX_DECAL
            st.color_a = ras_c; st.color_b = 8u; st.color_c = 9u; st.color_d = 15u;
            st.alpha_a = 7u;    st.alpha_b = 7u; st.alpha_c = 7u; st.alpha_d = ras_a;
            break;
        case 2u: // GX_BLEND
            st.color_a = ras_c; st.color_b = 12u; st.color_c = 8u; st.color_d = 15u;
            st.alpha_a = 7u;    st.alpha_b = ras_a; st.alpha_c = 4u; st.alpha_d = 7u;
            break;
        case 3u: // GX_REPLACE
            st.color_a = 15u; st.color_b = 15u; st.color_c = 15u; st.color_d = 8u;
            st.alpha_a = 7u;  st.alpha_b = 7u;  st.alpha_c = 7u;  st.alpha_d = 4u;
            break;
        default: // GX_PASSCLR
            st.color_a = 15u; st.color_b = 15u; st.color_c = 15u; st.color_d = ras_c;
            st.alpha_a = 7u;  st.alpha_b = 7u;  st.alpha_c = 7u;  st.alpha_d = ras_a;
            break;
    }
    st.color_op = 0u;
    st.alpha_op = 0u;
    st.color_clamp = true;
    st.alpha_clamp = true;
    return finish_call(ctx);
}

int32_t h_GXSetTevColorIn(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t stage = ctx->cpu->r[3] & 0x0Fu;
    GxTevStageState& st = ctx->state->tev_stages[stage];
    st.color_a = static_cast<uint8_t>(ctx->cpu->r[4] & 0x0Fu);
    st.color_b = static_cast<uint8_t>(ctx->cpu->r[5] & 0x0Fu);
    st.color_c = static_cast<uint8_t>(ctx->cpu->r[6] & 0x0Fu);
    st.color_d = static_cast<uint8_t>(ctx->cpu->r[7] & 0x0Fu);
    return finish_call(ctx);
}

int32_t h_GXSetTevAlphaIn(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t stage = ctx->cpu->r[3] & 0x0Fu;
    GxTevStageState& st = ctx->state->tev_stages[stage];
    st.alpha_a = static_cast<uint8_t>(ctx->cpu->r[4] & 0x07u);
    st.alpha_b = static_cast<uint8_t>(ctx->cpu->r[5] & 0x07u);
    st.alpha_c = static_cast<uint8_t>(ctx->cpu->r[6] & 0x07u);
    st.alpha_d = static_cast<uint8_t>(ctx->cpu->r[7] & 0x07u);
    return finish_call(ctx);
}

int32_t h_GXSetTevColorOp(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t stage = ctx->cpu->r[3] & 0x0Fu;
    GxTevStageState& st = ctx->state->tev_stages[stage];
    st.color_op = static_cast<uint8_t>(ctx->cpu->r[4] & 0x0Fu);
    st.color_bias = static_cast<uint8_t>(ctx->cpu->r[5] & 0x03u);
    st.color_scale = static_cast<uint8_t>(ctx->cpu->r[6] & 0x03u);
    st.color_clamp = (ctx->cpu->r[7] != 0u);
    st.color_reg_id = static_cast<uint8_t>(ctx->cpu->r[8] & 0x03u);
    return finish_call(ctx);
}

int32_t h_GXSetTevAlphaOp(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t stage = ctx->cpu->r[3] & 0x0Fu;
    GxTevStageState& st = ctx->state->tev_stages[stage];
    st.alpha_op = static_cast<uint8_t>(ctx->cpu->r[4] & 0x0Fu);
    st.alpha_bias = static_cast<uint8_t>(ctx->cpu->r[5] & 0x03u);
    st.alpha_scale = static_cast<uint8_t>(ctx->cpu->r[6] & 0x03u);
    st.alpha_clamp = (ctx->cpu->r[7] != 0u);
    st.alpha_reg_id = static_cast<uint8_t>(ctx->cpu->r[8] & 0x03u);
    return finish_call(ctx);
}

int32_t h_GXSetTevKColorSel(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t stage = ctx->cpu->r[3] & 0x0Fu;
    ctx->state->tev_stages[stage].kcolor_sel = static_cast<uint8_t>(ctx->cpu->r[4] & 0x1Fu);
    return finish_call(ctx);
}

int32_t h_GXSetTevKAlphaSel(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t stage = ctx->cpu->r[3] & 0x0Fu;
    ctx->state->tev_stages[stage].kalpha_sel = static_cast<uint8_t>(ctx->cpu->r[4] & 0x1Fu);
    return finish_call(ctx);
}

int32_t h_GXSetTevSwapMode(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t stage = ctx->cpu->r[3] & 0x0Fu;
    ctx->state->tev_stages[stage].ras_swap = static_cast<uint8_t>(ctx->cpu->r[4] & 3u);
    ctx->state->tev_stages[stage].tex_swap = static_cast<uint8_t>(ctx->cpu->r[5] & 3u);
    return finish_call(ctx);
}

int32_t h_GXSetTevSwapModeTable(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t table = ctx->cpu->r[3] & 3u;
    ctx->state->swap_tables[table][0] = static_cast<uint8_t>(ctx->cpu->r[4] & 3u);
    ctx->state->swap_tables[table][1] = static_cast<uint8_t>(ctx->cpu->r[5] & 3u);
    ctx->state->swap_tables[table][2] = static_cast<uint8_t>(ctx->cpu->r[6] & 3u);
    ctx->state->swap_tables[table][3] = static_cast<uint8_t>(ctx->cpu->r[7] & 3u);
    return finish_call(ctx);
}

int32_t h_GXSetAlphaCompare(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ctx->state->alpha_comp0 = static_cast<uint8_t>(ctx->cpu->r[3] & 7u);
    ctx->state->alpha_ref0  = static_cast<uint8_t>(ctx->cpu->r[4] & 0xFFu);
    ctx->state->alpha_op    = static_cast<uint8_t>(ctx->cpu->r[5] & 3u);
    ctx->state->alpha_comp1 = static_cast<uint8_t>(ctx->cpu->r[6] & 7u);
    ctx->state->alpha_ref1  = static_cast<uint8_t>(ctx->cpu->r[7] & 0xFFu);
    return finish_call(ctx);
}

int32_t h_GXSetZTexture(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ctx->state->ztex_op   = static_cast<uint8_t>(ctx->cpu->r[3] & 3u);
    ctx->state->ztex_fmt  = static_cast<uint8_t>(ctx->cpu->r[4] & 3u);
    ctx->state->ztex_bias = ctx->cpu->r[5] & 0x00FFFFFFu;
    return finish_call(ctx);
}

int32_t h_GXSetTevOrder(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t stage = ctx->cpu->r[3] & 0x0Fu;
    ctx->state->tev_stages[stage].tex_coord = static_cast<uint8_t>(ctx->cpu->r[4] & 0xFFu);
    ctx->state->tev_stages[stage].tex_map   = static_cast<uint8_t>(ctx->cpu->r[5] & 0xFFu);
    ctx->state->tev_stages[stage].chan_id   = static_cast<uint8_t>(ctx->cpu->r[6] & 0xFFu);
    return finish_call(ctx);
}

int32_t h_GXSetNumTevStages(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint8_t n = static_cast<uint8_t>(std::clamp<uint32_t>(ctx->cpu->r[3], 1u, 16u));
    ctx->state->num_tev_stages = n;
    ctx->state->dirty_state |= 0x00000004u;
    return finish_call(ctx);
}

// ============================================================================
// GXPixel.o Handlers
// ============================================================================

int32_t h_GXSetFog(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ctx->state->fog_type   = static_cast<uint8_t>(ctx->cpu->r[3] & 0x0Fu);
    ctx->state->fog_startz = static_cast<float>(ctx->cpu->f[1]);
    ctx->state->fog_endz   = static_cast<float>(ctx->cpu->f[2]);
    ctx->state->fog_nearz  = static_cast<float>(ctx->cpu->f[3]);
    ctx->state->fog_farz   = static_cast<float>(ctx->cpu->f[4]);
    ctx->state->fog_color  = ctx->cpu->r[4];
    return finish_call(ctx);
}

int32_t h_GXSetFogRangeAdj(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ctx->state->fog_range_adj_enable = (ctx->cpu->r[3] != 0u);
    ctx->state->fog_range_center = static_cast<uint16_t>(ctx->cpu->r[4] & 0xFFFFu);
    return finish_call(ctx);
}

int32_t h_GXSetBlendMode(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ctx->state->blend_type  = static_cast<uint8_t>(ctx->cpu->r[3] & 3u);
    ctx->state->blend_src   = static_cast<uint8_t>(ctx->cpu->r[4] & 7u);
    ctx->state->blend_dst   = static_cast<uint8_t>(ctx->cpu->r[5] & 7u);
    ctx->state->blend_logic = static_cast<uint8_t>(ctx->cpu->r[6] & 0x0Fu);
    return finish_call(ctx);
}

int32_t h_GXSetColorUpdate(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ctx->state->color_update = (ctx->cpu->r[3] != 0u);
    return finish_call(ctx);
}

int32_t h_GXSetAlphaUpdate(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ctx->state->alpha_update = (ctx->cpu->r[3] != 0u);
    return finish_call(ctx);
}

int32_t h_GXSetZMode(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ctx->state->z_compare_enable = (ctx->cpu->r[3] != 0u);
    ctx->state->z_func           = static_cast<uint8_t>(ctx->cpu->r[4] & 7u);
    ctx->state->z_update_enable  = (ctx->cpu->r[5] != 0u);
    return finish_call(ctx);
}

int32_t h_GXSetZCompLoc(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ctx->state->z_before_tex = (ctx->cpu->r[3] != 0u);
    return finish_call(ctx);
}

int32_t h_GXSetPixelFmt(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ctx->state->pixel_fmt = static_cast<uint8_t>(ctx->cpu->r[3] & 7u);
    ctx->state->z_fmt     = static_cast<uint8_t>(ctx->cpu->r[4] & 7u);
    return finish_call(ctx);
}

int32_t h_GXSetDither(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ctx->state->dither_enable = (ctx->cpu->r[3] != 0u);
    return finish_call(ctx);
}

int32_t h_GXSetDstAlpha(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ctx->state->dst_alpha_enable = (ctx->cpu->r[3] != 0u);
    ctx->state->dst_alpha_val    = static_cast<uint8_t>(ctx->cpu->r[4] & 0xFFu);
    return finish_call(ctx);
}

int32_t h_GXSetFieldMask(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ctx->state->odd_field_mask  = (ctx->cpu->r[3] != 0u);
    ctx->state->even_field_mask = (ctx->cpu->r[4] != 0u);
    return finish_call(ctx);
}

int32_t h_GXSetFieldMode(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ctx->state->field_mode  = (ctx->cpu->r[3] != 0u);
    ctx->state->half_aspect = (ctx->cpu->r[4] != 0u);
    return finish_call(ctx);
}

// ============================================================================
// GXDisplayList.o Handlers
// ============================================================================

int32_t h_GXCallDisplayList(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t list_va = ctx->cpu->r[3];
    const uint32_t nbytes  = ctx->cpu->r[4];
    if (nbytes > 0u && !ctx->mem->is_valid_range(list_va, nbytes)) {
        return finish_call(ctx, -2);
    }
    ctx->state->last_display_list_va = list_va;
    ++ctx->state->display_list_calls;
    ctx->state->display_list_bytes += nbytes;
    // Emit GX_CMD_CALL_DL (0x40) + physical address + byte count to FIFO
    ctx->mem->write_u8(vj::runtime::kGcFifoAddr, 0x40u);
    ctx->mem->write_u32(vj::runtime::kGcFifoAddr, list_va & 0x03FFFFFFu);
    ctx->mem->write_u32(vj::runtime::kGcFifoAddr, nbytes);
    return finish_call(ctx);
}

// ============================================================================
// GXTransform.o Handlers
// ============================================================================

int32_t h_GXProject(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    // PPC ABI: f1=x, f2=y, f3=z; r3=mtx(3x4), r4=pm(7 floats), r5=vp(6 floats), r6=sx, r7=sy, r8=sz
    const float x = static_cast<float>(ctx->cpu->f[1]);
    const float y = static_cast<float>(ctx->cpu->f[2]);
    const float z = static_cast<float>(ctx->cpu->f[3]);
    const uint32_t mtx_va = ctx->cpu->r[3];
    const uint32_t pm_va  = ctx->cpu->r[4];
    const uint32_t vp_va  = ctx->cpu->r[5];
    const uint32_t sx_va  = ctx->cpu->r[6];
    const uint32_t sy_va  = ctx->cpu->r[7];
    const uint32_t sz_va  = ctx->cpu->r[8];
    if (!ctx->mem->is_valid_range(mtx_va, 48u) ||
        !ctx->mem->is_valid_range(pm_va, 28u) ||
        !ctx->mem->is_valid_range(vp_va, 24u)) {
        return finish_call(ctx, -2);
    }
    const float ex = ctx->mem->read_f32(mtx_va + 0u) * x + ctx->mem->read_f32(mtx_va + 4u) * y +
                     ctx->mem->read_f32(mtx_va + 8u) * z + ctx->mem->read_f32(mtx_va + 12u);
    const float ey = ctx->mem->read_f32(mtx_va + 16u) * x + ctx->mem->read_f32(mtx_va + 20u) * y +
                     ctx->mem->read_f32(mtx_va + 24u) * z + ctx->mem->read_f32(mtx_va + 28u);
    const float ez = ctx->mem->read_f32(mtx_va + 32u) * x + ctx->mem->read_f32(mtx_va + 36u) * y +
                     ctx->mem->read_f32(mtx_va + 40u) * z + ctx->mem->read_f32(mtx_va + 44u);

    const float ptype = ctx->mem->read_f32(pm_va + 0u);
    const float p1 = ctx->mem->read_f32(pm_va + 4u);
    const float p2 = ctx->mem->read_f32(pm_va + 8u);
    const float p3 = ctx->mem->read_f32(pm_va + 12u);
    const float p4 = ctx->mem->read_f32(pm_va + 16u);
    const float p5 = ctx->mem->read_f32(pm_va + 20u);
    const float p6 = ctx->mem->read_f32(pm_va + 24u);

    float ndc_x = 0.0f;
    float ndc_y = 0.0f;
    float ndc_z = 0.0f;
    if (ptype == 0.0f) { // Perspective
        const float denom = (std::fabs(ez) > 1e-7f) ? (-1.0f / ez) : 1.0f;
        ndc_x = (ex * p1 + ez * p2) * denom;
        ndc_y = (ey * p3 + ez * p4) * denom;
        ndc_z = (ez * p5 + p6) * denom;
    } else { // Orthographic
        ndc_x = ex * p1 + p2;
        ndc_y = ey * p3 + p4;
        ndc_z = ez * p5 + p6;
    }

    const float vp_x = ctx->mem->read_f32(vp_va + 0u);
    const float vp_y = ctx->mem->read_f32(vp_va + 4u);
    const float vp_w = ctx->mem->read_f32(vp_va + 8u);
    const float vp_h = ctx->mem->read_f32(vp_va + 12u);
    const float vp_n = ctx->mem->read_f32(vp_va + 16u);
    const float vp_f = ctx->mem->read_f32(vp_va + 20u);

    const float out_sx = vp_x + vp_w * 0.5f * (1.0f + ndc_x);
    const float out_sy = vp_y + vp_h * 0.5f * (1.0f - ndc_y);
    const float out_sz = vp_f + ndc_z * (vp_f - vp_n);

    if (sx_va != 0u && ctx->mem->is_valid_range(sx_va, 4u)) ctx->mem->write_f32(sx_va, out_sx);
    if (sy_va != 0u && ctx->mem->is_valid_range(sy_va, 4u)) ctx->mem->write_f32(sy_va, out_sy);
    if (sz_va != 0u && ctx->mem->is_valid_range(sz_va, 4u)) ctx->mem->write_f32(sz_va, out_sz);
    return finish_call(ctx);
}

int32_t h_GXSetProjection(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t mtx_va = ctx->cpu->r[3];
    const uint32_t ptype  = ctx->cpu->r[4];
    if (!ctx->mem->is_valid_range(mtx_va, 64u)) return finish_call(ctx, -2);
    ctx->state->proj_type = ptype;
    ctx->state->projectionv[0] = static_cast<float>(ptype);
    ctx->state->projectionv[1] = ctx->mem->read_f32(mtx_va + 0u);
    ctx->state->projectionv[3] = ctx->mem->read_f32(mtx_va + 20u);
    ctx->state->projectionv[5] = ctx->mem->read_f32(mtx_va + 40u);
    ctx->state->projectionv[6] = ctx->mem->read_f32(mtx_va + 44u);
    if (ptype == 0u) {
        ctx->state->projectionv[2] = ctx->mem->read_f32(mtx_va + 8u);
        ctx->state->projectionv[4] = ctx->mem->read_f32(mtx_va + 24u);
    } else {
        ctx->state->projectionv[2] = ctx->mem->read_f32(mtx_va + 12u);
        ctx->state->projectionv[4] = ctx->mem->read_f32(mtx_va + 28u);
    }
    return finish_call(ctx);
}

int32_t h_GXSetProjectionv(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t ptr_va = ctx->cpu->r[3];
    if (!ctx->mem->is_valid_range(ptr_va, 28u)) return finish_call(ctx, -2);
    for (size_t i = 0u; i < 7u; ++i) {
        ctx->state->projectionv[i] = ctx->mem->read_f32(ptr_va + static_cast<uint32_t>(i * 4u));
    }
    ctx->state->proj_type = (ctx->state->projectionv[0] != 0.0f) ? 1u : 0u;
    return finish_call(ctx);
}

int32_t h_GXGetProjectionv(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t ptr_va = ctx->cpu->r[3];
    if (!ctx->mem->is_valid_range(ptr_va, 28u)) return finish_call(ctx, -2);
    for (size_t i = 0u; i < 7u; ++i) {
        ctx->mem->write_f32(ptr_va + static_cast<uint32_t>(i * 4u), ctx->state->projectionv[i]);
    }
    return finish_call(ctx);
}

int32_t h_GXLoadPosMtxImm(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t mtx_va = ctx->cpu->r[3];
    const uint32_t id = ctx->cpu->r[4];
    const size_t slot = (id / 3u) % 10u;
    if (!ctx->mem->is_valid_range(mtx_va, 48u)) return finish_call(ctx, -2);
    for (size_t i = 0u; i < 12u; ++i) {
        ctx->state->pos_mtx[slot][i] = ctx->mem->read_f32(mtx_va + static_cast<uint32_t>(i * 4u));
    }
    return finish_call(ctx);
}

int32_t h_GXLoadNrmMtxImm(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t mtx_va = ctx->cpu->r[3];
    const uint32_t id = ctx->cpu->r[4];
    const size_t slot = (id / 3u) % 10u;
    if (!ctx->mem->is_valid_range(mtx_va, 48u)) return finish_call(ctx, -2);
    for (size_t r = 0u; r < 3u; ++r) {
        for (size_t c = 0u; c < 3u; ++c) {
            ctx->state->nrm_mtx[slot][r * 3u + c] =
                ctx->mem->read_f32(mtx_va + static_cast<uint32_t>((r * 4u + c) * 4u));
        }
    }
    return finish_call(ctx);
}

int32_t h_GXSetCurrentMtx(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ctx->state->current_mtx_id = ctx->cpu->r[3];
    return finish_call(ctx);
}

int32_t h_GXLoadTexMtxImm(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t mtx_va = ctx->cpu->r[3];
    const uint32_t id = ctx->cpu->r[4];
    const uint32_t mtype = ctx->cpu->r[5];
    const size_t count = (mtype == 1u) ? 8u : 12u;
    if (!ctx->mem->is_valid_range(mtx_va, count * 4u)) return finish_call(ctx, -2);
    const size_t slot = (id >= 30u) ? ((id - 30u) / 3u) % 10u : (id % 10u);
    for (size_t i = 0u; i < count; ++i) {
        ctx->state->tex_mtx[slot][i] = ctx->mem->read_f32(mtx_va + static_cast<uint32_t>(i * 4u));
    }
    return finish_call(ctx);
}

int32_t h_GXSetViewportJitter(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const float jitter_y = (ctx->cpu->r[3] == 0u) ? -0.5f : 0.0f;
    ctx->state->viewportv[0] = static_cast<float>(ctx->cpu->f[1]);
    ctx->state->viewportv[1] = static_cast<float>(ctx->cpu->f[2]) + jitter_y;
    ctx->state->viewportv[2] = static_cast<float>(ctx->cpu->f[3]);
    ctx->state->viewportv[3] = static_cast<float>(ctx->cpu->f[4]);
    ctx->state->viewportv[4] = static_cast<float>(ctx->cpu->f[5]);
    ctx->state->viewportv[5] = static_cast<float>(ctx->cpu->f[6]);
    return finish_call(ctx);
}

int32_t h_GXSetViewport(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ctx->state->viewportv[0] = static_cast<float>(ctx->cpu->f[1]);
    ctx->state->viewportv[1] = static_cast<float>(ctx->cpu->f[2]);
    ctx->state->viewportv[2] = static_cast<float>(ctx->cpu->f[3]);
    ctx->state->viewportv[3] = static_cast<float>(ctx->cpu->f[4]);
    ctx->state->viewportv[4] = static_cast<float>(ctx->cpu->f[5]);
    ctx->state->viewportv[5] = static_cast<float>(ctx->cpu->f[6]);
    return finish_call(ctx);
}

int32_t h_GXGetViewportv(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    const uint32_t vp_va = ctx->cpu->r[3];
    if (!ctx->mem->is_valid_range(vp_va, 24u)) return finish_call(ctx, -2);
    for (size_t i = 0u; i < 6u; ++i) {
        ctx->mem->write_f32(vp_va + static_cast<uint32_t>(i * 4u), ctx->state->viewportv[i]);
    }
    return finish_call(ctx);
}

int32_t h_GXSetScissor(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ctx->state->scissor_x = ctx->cpu->r[3];
    ctx->state->scissor_y = ctx->cpu->r[4];
    ctx->state->scissor_w = ctx->cpu->r[5];
    ctx->state->scissor_h = ctx->cpu->r[6];
    return finish_call(ctx);
}

int32_t h_GXSetScissorBoxOffset(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ctx->state->scissor_offset_x = static_cast<int32_t>(ctx->cpu->r[3]);
    ctx->state->scissor_offset_y = static_cast<int32_t>(ctx->cpu->r[4]);
    return finish_call(ctx);
}

int32_t h_GXSetClipMode(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ctx->state->clip_mode = ctx->cpu->r[3] & 1u;
    return finish_call(ctx);
}

int32_t h_GXSetMatrixIndex(void* user_ctx, uint32_t, uint32_t) noexcept {
    GxPipelineLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    ++ctx->state->matrix_index_updates;
    return finish_call(ctx);
}

struct HookBinding {
    uint32_t         ppc_va;
    const char*      unit_name;
    const char*      symbol_name;
    LiftedDispatchFn fn;
};

constexpr HookBinding kGxBindings[] = {
    // GXAttr.o
    { gx_pipeline_addrs::kGXXfVtxSpecs,           "GXAttr.o",        "__GXXfVtxSpecs",        &h_GXXfVtxSpecs },
    { gx_pipeline_addrs::kGXSetVCD,               "GXAttr.o",        "__GXSetVCD",            &h_GXSetVCD },
    { gx_pipeline_addrs::kGXClearVtxDesc,         "GXAttr.o",        "GXClearVtxDesc",        &h_GXClearVtxDesc },
    { gx_pipeline_addrs::kGXSetArray,             "GXAttr.o",        "GXSetArray",            &h_GXSetArray },
    { gx_pipeline_addrs::kGXInvalidateVtxCache,   "GXAttr.o",        "GXInvalidateVtxCache",  &h_GXInvalidateVtxCache },
    { gx_pipeline_addrs::kGXSetNumTexGens,        "GXAttr.o",        "GXSetNumTexGens",       &h_GXSetNumTexGens },
    // GXGeometry.o
    { gx_pipeline_addrs::kGXSetDirtyState,        "GXGeometry.o",    "__GXSetDirtyState",     &h_GXSetDirtyState },
    { gx_pipeline_addrs::kGXBegin,                "GXGeometry.o",    "GXBegin",               &h_GXBegin },
    { gx_pipeline_addrs::kGXSendFlushPrim,        "GXGeometry.o",    "__GXSendFlushPrim",     &h_GXSendFlushPrim },
    { gx_pipeline_addrs::kGXSetLineWidth,         "GXGeometry.o",    "GXSetLineWidth",        &h_GXSetLineWidth },
    { gx_pipeline_addrs::kGXSetPointSize,         "GXGeometry.o",    "GXSetPointSize",        &h_GXSetPointSize },
    { gx_pipeline_addrs::kGXEnableTexOffsets,     "GXGeometry.o",    "GXEnableTexOffsets",    &h_GXEnableTexOffsets },
    { gx_pipeline_addrs::kGXSetCullMode,          "GXGeometry.o",    "GXSetCullMode",         &h_GXSetCullMode },
    { gx_pipeline_addrs::kGXSetCoPlanar,          "GXGeometry.o",    "GXSetCoPlanar",         &h_GXSetCoPlanar },
    { gx_pipeline_addrs::kGXSetGenMode,           "GXGeometry.o",    "__GXSetGenMode",        &h_GXSetGenMode },
    // GXLight.o
    { gx_pipeline_addrs::kGXInitLightAttn,        "GXLight.o",       "GXInitLightAttn",       &h_GXInitLightAttn },
    { gx_pipeline_addrs::kGXInitLightDir,         "GXLight.o",       "GXInitLightDir",        &h_GXInitLightDir },
    { gx_pipeline_addrs::kGXLoadLightObjImm,      "GXLight.o",       "GXLoadLightObjImm",     &h_GXLoadLightObjImm },
    { gx_pipeline_addrs::kGXSetChanAmbColor,      "GXLight.o",       "GXSetChanAmbColor",     &h_GXSetChanAmbColor },
    { gx_pipeline_addrs::kGXSetChanMatColor,      "GXLight.o",       "GXSetChanMatColor",     &h_GXSetChanMatColor },
    { gx_pipeline_addrs::kGXSetNumChans,          "GXLight.o",       "GXSetNumChans",         &h_GXSetNumChans },
    // GXTexture.o
    { gx_pipeline_addrs::kGXInitTexObjCI,         "GXTexture.o",     "GXInitTexObjCI",        &h_GXInitTexObjCI },
    { gx_pipeline_addrs::kGXInitTexObjLOD,        "GXTexture.o",     "GXInitTexObjLOD",       &h_GXInitTexObjLOD },
    { gx_pipeline_addrs::kGXLoadTexObjPreLoaded,  "GXTexture.o",     "GXLoadTexObjPreLoaded", &h_GXLoadTexObjPreLoaded },
    { gx_pipeline_addrs::kGXLoadTexObj,           "GXTexture.o",     "GXLoadTexObj",          &h_GXLoadTexObj },
    { gx_pipeline_addrs::kGXInitTlutObj,          "GXTexture.o",     "GXInitTlutObj",         &h_GXInitTlutObj },
    { gx_pipeline_addrs::kGXLoadTlut,             "GXTexture.o",     "GXLoadTlut",            &h_GXLoadTlut },
    { gx_pipeline_addrs::kGXInitTexCacheRegion,   "GXTexture.o",     "GXInitTexCacheRegion",  &h_GXInitTexCacheRegion },
    { gx_pipeline_addrs::kGXInitTlutRegion,       "GXTexture.o",     "GXInitTlutRegion",      &h_GXInitTlutRegion },
    { gx_pipeline_addrs::kGXInvalidateTexAll,     "GXTexture.o",     "GXInvalidateTexAll",    &h_GXInvalidateTexAll },
    { gx_pipeline_addrs::kGXSetTexRegionCallback, "GXTexture.o",     "GXSetTexRegionCallback",&h_GXSetTexRegionCallback },
    { gx_pipeline_addrs::kGXSetTlutRegionCallback,"GXTexture.o",     "GXSetTlutRegionCallback",&h_GXSetTlutRegionCallback },
    { gx_pipeline_addrs::kSetSURegs,              "GXTexture.o",     "__SetSURegs",           &h_SetSURegs },
    { gx_pipeline_addrs::kGXSetSUTexRegs,         "GXTexture.o",     "__GXSetSUTexRegs",      &h_GXSetSUTexRegs },
    { gx_pipeline_addrs::kGXSetTmemConfig,        "GXTexture.o",     "__GXSetTmemConfig",     &h_GXSetTmemConfig },
    // GXBump.o
    { gx_pipeline_addrs::kGXSetTevIndirect,       "GXBump.o",        "GXSetTevIndirect",      &h_GXSetTevIndirect },
    { gx_pipeline_addrs::kGXSetIndTexMtx,         "GXBump.o",        "GXSetIndTexMtx",        &h_GXSetIndTexMtx },
    { gx_pipeline_addrs::kGXSetIndTexCoordScale,  "GXBump.o",        "GXSetIndTexCoordScale", &h_GXSetIndTexCoordScale },
    { gx_pipeline_addrs::kGXSetIndTexOrder,       "GXBump.o",        "GXSetIndTexOrder",      &h_GXSetIndTexOrder },
    { gx_pipeline_addrs::kGXSetNumIndStages,      "GXBump.o",        "GXSetNumIndStages",     &h_GXSetNumIndStages },
    { gx_pipeline_addrs::kGXSetTevDirect,         "GXBump.o",        "GXSetTevDirect",        &h_GXSetTevDirect },
    { gx_pipeline_addrs::kGXSetTevIndWarp,        "GXBump.o",        "GXSetTevIndWarp",       &h_GXSetTevIndWarp },
    { gx_pipeline_addrs::kGXUpdateBPMask,         "GXBump.o",        "__GXUpdateBPMask",      &h_GXUpdateBPMask },
    { gx_pipeline_addrs::kGXFlushTextureState,    "GXBump.o",        "__GXFlushTextureState", &h_GXFlushTextureState },
    // GXTev.o
    { gx_pipeline_addrs::kGXSetTevOp,             "GXTev.o",         "GXSetTevOp",            &h_GXSetTevOp },
    { gx_pipeline_addrs::kGXSetTevColorIn,        "GXTev.o",         "GXSetTevColorIn",       &h_GXSetTevColorIn },
    { gx_pipeline_addrs::kGXSetTevAlphaIn,        "GXTev.o",         "GXSetTevAlphaIn",       &h_GXSetTevAlphaIn },
    { gx_pipeline_addrs::kGXSetTevColorOp,        "GXTev.o",         "GXSetTevColorOp",       &h_GXSetTevColorOp },
    { gx_pipeline_addrs::kGXSetTevAlphaOp,        "GXTev.o",         "GXSetTevAlphaOp",       &h_GXSetTevAlphaOp },
    { gx_pipeline_addrs::kGXSetTevKColorSel,      "GXTev.o",         "GXSetTevKColorSel",     &h_GXSetTevKColorSel },
    { gx_pipeline_addrs::kGXSetTevKAlphaSel,      "GXTev.o",         "GXSetTevKAlphaSel",     &h_GXSetTevKAlphaSel },
    { gx_pipeline_addrs::kGXSetTevSwapMode,       "GXTev.o",         "GXSetTevSwapMode",      &h_GXSetTevSwapMode },
    { gx_pipeline_addrs::kGXSetTevSwapModeTable,  "GXTev.o",         "GXSetTevSwapModeTable", &h_GXSetTevSwapModeTable },
    { gx_pipeline_addrs::kGXSetAlphaCompare,      "GXTev.o",         "GXSetAlphaCompare",     &h_GXSetAlphaCompare },
    { gx_pipeline_addrs::kGXSetZTexture,          "GXTev.o",         "GXSetZTexture",         &h_GXSetZTexture },
    { gx_pipeline_addrs::kGXSetTevOrder,          "GXTev.o",         "GXSetTevOrder",         &h_GXSetTevOrder },
    { gx_pipeline_addrs::kGXSetNumTevStages,      "GXTev.o",         "GXSetNumTevStages",     &h_GXSetNumTevStages },
    // GXPixel.o
    { gx_pipeline_addrs::kGXSetFog,               "GXPixel.o",       "GXSetFog",              &h_GXSetFog },
    { gx_pipeline_addrs::kGXSetFogRangeAdj,       "GXPixel.o",       "GXSetFogRangeAdj",      &h_GXSetFogRangeAdj },
    { gx_pipeline_addrs::kGXSetBlendMode,         "GXPixel.o",       "GXSetBlendMode",        &h_GXSetBlendMode },
    { gx_pipeline_addrs::kGXSetColorUpdate,       "GXPixel.o",       "GXSetColorUpdate",      &h_GXSetColorUpdate },
    { gx_pipeline_addrs::kGXSetAlphaUpdate,       "GXPixel.o",       "GXSetAlphaUpdate",      &h_GXSetAlphaUpdate },
    { gx_pipeline_addrs::kGXSetZMode,             "GXPixel.o",       "GXSetZMode",            &h_GXSetZMode },
    { gx_pipeline_addrs::kGXSetZCompLoc,          "GXPixel.o",       "GXSetZCompLoc",         &h_GXSetZCompLoc },
    { gx_pipeline_addrs::kGXSetPixelFmt,          "GXPixel.o",       "GXSetPixelFmt",         &h_GXSetPixelFmt },
    { gx_pipeline_addrs::kGXSetDither,            "GXPixel.o",       "GXSetDither",           &h_GXSetDither },
    { gx_pipeline_addrs::kGXSetDstAlpha,          "GXPixel.o",       "GXSetDstAlpha",         &h_GXSetDstAlpha },
    { gx_pipeline_addrs::kGXSetFieldMask,         "GXPixel.o",       "GXSetFieldMask",        &h_GXSetFieldMask },
    { gx_pipeline_addrs::kGXSetFieldMode,         "GXPixel.o",       "GXSetFieldMode",        &h_GXSetFieldMode },
    // GXDisplayList.o
    { gx_pipeline_addrs::kGXCallDisplayList,      "GXDisplayList.o", "GXCallDisplayList",     &h_GXCallDisplayList },
    // GXTransform.o
    { gx_pipeline_addrs::kGXProject,              "GXTransform.o",   "GXProject",             &h_GXProject },
    { gx_pipeline_addrs::kGXSetProjection,        "GXTransform.o",   "GXSetProjection",       &h_GXSetProjection },
    { gx_pipeline_addrs::kGXSetProjectionv,       "GXTransform.o",   "GXSetProjectionv",      &h_GXSetProjectionv },
    { gx_pipeline_addrs::kGXGetProjectionv,       "GXTransform.o",   "GXGetProjectionv",      &h_GXGetProjectionv },
    { gx_pipeline_addrs::kGXLoadPosMtxImm,        "GXTransform.o",   "GXLoadPosMtxImm",       &h_GXLoadPosMtxImm },
    { gx_pipeline_addrs::kGXLoadNrmMtxImm,        "GXTransform.o",   "GXLoadNrmMtxImm",       &h_GXLoadNrmMtxImm },
    { gx_pipeline_addrs::kGXSetCurrentMtx,        "GXTransform.o",   "GXSetCurrentMtx",       &h_GXSetCurrentMtx },
    { gx_pipeline_addrs::kGXLoadTexMtxImm,        "GXTransform.o",   "GXLoadTexMtxImm",       &h_GXLoadTexMtxImm },
    { gx_pipeline_addrs::kGXSetViewportJitter,    "GXTransform.o",   "GXSetViewportJitter",   &h_GXSetViewportJitter },
    { gx_pipeline_addrs::kGXSetViewport,          "GXTransform.o",   "GXSetViewport",         &h_GXSetViewport },
    { gx_pipeline_addrs::kGXGetViewportv,         "GXTransform.o",   "GXGetViewportv",        &h_GXGetViewportv },
    { gx_pipeline_addrs::kGXSetScissor,           "GXTransform.o",   "GXSetScissor",          &h_GXSetScissor },
    { gx_pipeline_addrs::kGXSetScissorBoxOffset,  "GXTransform.o",   "GXSetScissorBoxOffset", &h_GXSetScissorBoxOffset },
    { gx_pipeline_addrs::kGXSetClipMode,          "GXTransform.o",   "GXSetClipMode",         &h_GXSetClipMode },
    { gx_pipeline_addrs::kGXSetMatrixIndex,       "GXTransform.o",   "__GXSetMatrixIndex",    &h_GXSetMatrixIndex },
};

constexpr GxVerifiedSymbolEntry kGxVerifiedTable[] = {
    { gx_pipeline_addrs::kGXXfVtxSpecs,           "GXAttr.o",        "__GXXfVtxSpecs" },
    { gx_pipeline_addrs::kGXSetVCD,               "GXAttr.o",        "__GXSetVCD" },
    { gx_pipeline_addrs::kGXClearVtxDesc,         "GXAttr.o",        "GXClearVtxDesc" },
    { gx_pipeline_addrs::kGXSetArray,             "GXAttr.o",        "GXSetArray" },
    { gx_pipeline_addrs::kGXInvalidateVtxCache,   "GXAttr.o",        "GXInvalidateVtxCache" },
    { gx_pipeline_addrs::kGXSetNumTexGens,        "GXAttr.o",        "GXSetNumTexGens" },
    { gx_pipeline_addrs::kGXSetDirtyState,        "GXGeometry.o",    "__GXSetDirtyState" },
    { gx_pipeline_addrs::kGXBegin,                "GXGeometry.o",    "GXBegin" },
    { gx_pipeline_addrs::kGXSendFlushPrim,        "GXGeometry.o",    "__GXSendFlushPrim" },
    { gx_pipeline_addrs::kGXSetLineWidth,         "GXGeometry.o",    "GXSetLineWidth" },
    { gx_pipeline_addrs::kGXSetPointSize,         "GXGeometry.o",    "GXSetPointSize" },
    { gx_pipeline_addrs::kGXEnableTexOffsets,     "GXGeometry.o",    "GXEnableTexOffsets" },
    { gx_pipeline_addrs::kGXSetCullMode,          "GXGeometry.o",    "GXSetCullMode" },
    { gx_pipeline_addrs::kGXSetCoPlanar,          "GXGeometry.o",    "GXSetCoPlanar" },
    { gx_pipeline_addrs::kGXSetGenMode,           "GXGeometry.o",    "__GXSetGenMode" },
    { gx_pipeline_addrs::kGXInitLightAttn,        "GXLight.o",       "GXInitLightAttn" },
    { gx_pipeline_addrs::kGXInitLightDir,         "GXLight.o",       "GXInitLightDir" },
    { gx_pipeline_addrs::kGXLoadLightObjImm,      "GXLight.o",       "GXLoadLightObjImm" },
    { gx_pipeline_addrs::kGXSetChanAmbColor,      "GXLight.o",       "GXSetChanAmbColor" },
    { gx_pipeline_addrs::kGXSetChanMatColor,      "GXLight.o",       "GXSetChanMatColor" },
    { gx_pipeline_addrs::kGXSetNumChans,          "GXLight.o",       "GXSetNumChans" },
    { gx_pipeline_addrs::kGXInitTexObjCI,         "GXTexture.o",     "GXInitTexObjCI" },
    { gx_pipeline_addrs::kGXInitTexObjLOD,        "GXTexture.o",     "GXInitTexObjLOD" },
    { gx_pipeline_addrs::kGXLoadTexObjPreLoaded,  "GXTexture.o",     "GXLoadTexObjPreLoaded" },
    { gx_pipeline_addrs::kGXLoadTexObj,           "GXTexture.o",     "GXLoadTexObj" },
    { gx_pipeline_addrs::kGXInitTlutObj,          "GXTexture.o",     "GXInitTlutObj" },
    { gx_pipeline_addrs::kGXLoadTlut,             "GXTexture.o",     "GXLoadTlut" },
    { gx_pipeline_addrs::kGXInitTexCacheRegion,   "GXTexture.o",     "GXInitTexCacheRegion" },
    { gx_pipeline_addrs::kGXInitTlutRegion,       "GXTexture.o",     "GXInitTlutRegion" },
    { gx_pipeline_addrs::kGXInvalidateTexAll,     "GXTexture.o",     "GXInvalidateTexAll" },
    { gx_pipeline_addrs::kGXSetTexRegionCallback, "GXTexture.o",     "GXSetTexRegionCallback" },
    { gx_pipeline_addrs::kGXSetTlutRegionCallback,"GXTexture.o",     "GXSetTlutRegionCallback" },
    { gx_pipeline_addrs::kSetSURegs,              "GXTexture.o",     "__SetSURegs" },
    { gx_pipeline_addrs::kGXSetSUTexRegs,         "GXTexture.o",     "__GXSetSUTexRegs" },
    { gx_pipeline_addrs::kGXSetTmemConfig,        "GXTexture.o",     "__GXSetTmemConfig" },
    { gx_pipeline_addrs::kGXSetTevIndirect,       "GXBump.o",        "GXSetTevIndirect" },
    { gx_pipeline_addrs::kGXSetIndTexMtx,         "GXBump.o",        "GXSetIndTexMtx" },
    { gx_pipeline_addrs::kGXSetIndTexCoordScale,  "GXBump.o",        "GXSetIndTexCoordScale" },
    { gx_pipeline_addrs::kGXSetIndTexOrder,       "GXBump.o",        "GXSetIndTexOrder" },
    { gx_pipeline_addrs::kGXSetNumIndStages,      "GXBump.o",        "GXSetNumIndStages" },
    { gx_pipeline_addrs::kGXSetTevDirect,         "GXBump.o",        "GXSetTevDirect" },
    { gx_pipeline_addrs::kGXSetTevIndWarp,        "GXBump.o",        "GXSetTevIndWarp" },
    { gx_pipeline_addrs::kGXUpdateBPMask,         "GXBump.o",        "__GXUpdateBPMask" },
    { gx_pipeline_addrs::kGXFlushTextureState,    "GXBump.o",        "__GXFlushTextureState" },
    { gx_pipeline_addrs::kGXSetTevOp,             "GXTev.o",         "GXSetTevOp" },
    { gx_pipeline_addrs::kGXSetTevColorIn,        "GXTev.o",         "GXSetTevColorIn" },
    { gx_pipeline_addrs::kGXSetTevAlphaIn,        "GXTev.o",         "GXSetTevAlphaIn" },
    { gx_pipeline_addrs::kGXSetTevColorOp,        "GXTev.o",         "GXSetTevColorOp" },
    { gx_pipeline_addrs::kGXSetTevAlphaOp,        "GXTev.o",         "GXSetTevAlphaOp" },
    { gx_pipeline_addrs::kGXSetTevKColorSel,      "GXTev.o",         "GXSetTevKColorSel" },
    { gx_pipeline_addrs::kGXSetTevKAlphaSel,      "GXTev.o",         "GXSetTevKAlphaSel" },
    { gx_pipeline_addrs::kGXSetTevSwapMode,       "GXTev.o",         "GXSetTevSwapMode" },
    { gx_pipeline_addrs::kGXSetTevSwapModeTable,  "GXTev.o",         "GXSetTevSwapModeTable" },
    { gx_pipeline_addrs::kGXSetAlphaCompare,      "GXTev.o",         "GXSetAlphaCompare" },
    { gx_pipeline_addrs::kGXSetZTexture,          "GXTev.o",         "GXSetZTexture" },
    { gx_pipeline_addrs::kGXSetTevOrder,          "GXTev.o",         "GXSetTevOrder" },
    { gx_pipeline_addrs::kGXSetNumTevStages,      "GXTev.o",         "GXSetNumTevStages" },
    { gx_pipeline_addrs::kGXSetFog,               "GXPixel.o",       "GXSetFog" },
    { gx_pipeline_addrs::kGXSetFogRangeAdj,       "GXPixel.o",       "GXSetFogRangeAdj" },
    { gx_pipeline_addrs::kGXSetBlendMode,         "GXPixel.o",       "GXSetBlendMode" },
    { gx_pipeline_addrs::kGXSetColorUpdate,       "GXPixel.o",       "GXSetColorUpdate" },
    { gx_pipeline_addrs::kGXSetAlphaUpdate,       "GXPixel.o",       "GXSetAlphaUpdate" },
    { gx_pipeline_addrs::kGXSetZMode,             "GXPixel.o",       "GXSetZMode" },
    { gx_pipeline_addrs::kGXSetZCompLoc,          "GXPixel.o",       "GXSetZCompLoc" },
    { gx_pipeline_addrs::kGXSetPixelFmt,          "GXPixel.o",       "GXSetPixelFmt" },
    { gx_pipeline_addrs::kGXSetDither,            "GXPixel.o",       "GXSetDither" },
    { gx_pipeline_addrs::kGXSetDstAlpha,          "GXPixel.o",       "GXSetDstAlpha" },
    { gx_pipeline_addrs::kGXSetFieldMask,         "GXPixel.o",       "GXSetFieldMask" },
    { gx_pipeline_addrs::kGXSetFieldMode,         "GXPixel.o",       "GXSetFieldMode" },
    { gx_pipeline_addrs::kGXCallDisplayList,      "GXDisplayList.o", "GXCallDisplayList" },
    { gx_pipeline_addrs::kGXProject,              "GXTransform.o",   "GXProject" },
    { gx_pipeline_addrs::kGXSetProjection,        "GXTransform.o",   "GXSetProjection" },
    { gx_pipeline_addrs::kGXSetProjectionv,       "GXTransform.o",   "GXSetProjectionv" },
    { gx_pipeline_addrs::kGXGetProjectionv,       "GXTransform.o",   "GXGetProjectionv" },
    { gx_pipeline_addrs::kGXLoadPosMtxImm,        "GXTransform.o",   "GXLoadPosMtxImm" },
    { gx_pipeline_addrs::kGXLoadNrmMtxImm,        "GXTransform.o",   "GXLoadNrmMtxImm" },
    { gx_pipeline_addrs::kGXSetCurrentMtx,        "GXTransform.o",   "GXSetCurrentMtx" },
    { gx_pipeline_addrs::kGXLoadTexMtxImm,        "GXTransform.o",   "GXLoadTexMtxImm" },
    { gx_pipeline_addrs::kGXSetViewportJitter,    "GXTransform.o",   "GXSetViewportJitter" },
    { gx_pipeline_addrs::kGXSetViewport,          "GXTransform.o",   "GXSetViewport" },
    { gx_pipeline_addrs::kGXGetViewportv,         "GXTransform.o",   "GXGetViewportv" },
    { gx_pipeline_addrs::kGXSetScissor,           "GXTransform.o",   "GXSetScissor" },
    { gx_pipeline_addrs::kGXSetScissorBoxOffset,  "GXTransform.o",   "GXSetScissorBoxOffset" },
    { gx_pipeline_addrs::kGXSetClipMode,          "GXTransform.o",   "GXSetClipMode" },
    { gx_pipeline_addrs::kGXSetMatrixIndex,       "GXTransform.o",   "__GXSetMatrixIndex" },
};

} // namespace

GxPipelineRegistrationResult register_gx_pipeline_hooks(
    DecompDispatchRegistry& reg,
    bool allow_override) {
    GxPipelineRegistrationResult res{};
    for (const auto& b : kGxBindings) {
        ++res.total_attempted;
        const DispatchRegisterStatus st = reg.register_handler(b.ppc_va, b.symbol_name, b.fn, allow_override);
        if (st == DispatchRegisterStatus::Ok) {
            ++res.registered_count;
        } else {
            ++res.failed_count;
        }
    }
    return res;
}

const GxVerifiedSymbolEntry* gx_pipeline_verified_symbols(size_t& out_count) noexcept {
    out_count = sizeof(kGxVerifiedTable) / sizeof(kGxVerifiedTable[0]);
    return kGxVerifiedTable;
}

} // namespace vj::decompiled

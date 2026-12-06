#include "vj_lift_sdk_gx_core.hpp"

#include <algorithm>
#include <cmath>

namespace vj::decompiled {

namespace {

using namespace gx_core_anchors;

constexpr uint32_t kDefaultGxFifoObjOff = 0x01640000u;

inline GxCoreLiftContext* unwrap_ctx(void* user_ctx) noexcept {
    auto* ctx = static_cast<GxCoreLiftContext*>(user_ctx);
    if (!ctx || !ctx->ppc || !ctx->mem) {
        return nullptr;
    }
    return ctx;
}

inline void finish_ppc_call(vj::runtime::PPCContext& ppc) noexcept {
    ppc.pc = ppc.lr & 0xFFFFFFFCu;
}

inline void write_fifo_obj_base(vj::runtime::Memory& mem, uint32_t fifo_va, uint32_t base_va, uint32_t size) {
    if (fifo_va == 0u) return;
    const uint32_t aligned_size = size & 0xFFFFFFE0u;
    const uint32_t top = base_va + ((aligned_size >= 4u) ? (aligned_size - 4u) : 0u);
    const uint32_t hi = (aligned_size > 0x4000u) ? (aligned_size - 0x4000u) : aligned_size;
    const uint32_t lo = aligned_size / 2u;
    mem.write_u32(fifo_va + GxFifoObjLayout::kOffBase, base_va);
    mem.write_u32(fifo_va + GxFifoObjLayout::kOffTop, top);
    mem.write_u32(fifo_va + GxFifoObjLayout::kOffSize, aligned_size);
    mem.write_u32(fifo_va + GxFifoObjLayout::kOffHiWater, hi);
    mem.write_u32(fifo_va + GxFifoObjLayout::kOffLoWater, lo);
    mem.write_u32(fifo_va + GxFifoObjLayout::kOffReadPtr, base_va);
    mem.write_u32(fifo_va + GxFifoObjLayout::kOffWritePtr, base_va);
    mem.write_u32(fifo_va + GxFifoObjLayout::kOffCount, 0u);
}

// ============================================================================
// GXInit.o
// ============================================================================
int32_t lift_GXShutdown(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.gx_initialized = false;
    ctx->state.fifo_read_enabled = false;
    ctx->state.fifo_linked = false;
    ctx->ppc->r[3] = 0u;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXInit(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t base_va = ctx->ppc->r[3];
    const uint32_t size = ctx->ppc->r[4];
    const uint32_t fifo_va = vj::runtime::kGcRamBase + kDefaultGxFifoObjOff;
    write_fifo_obj_base(*ctx->mem, fifo_va, base_va, size);
    ctx->state.cpu_fifo_va = fifo_va;
    ctx->state.gp_fifo_va = fifo_va;
    ctx->state.fifo_initialized = true;
    ctx->state.pe_initialized = true;
    ctx->state.fifo_read_enabled = true;
    ctx->state.fifo_linked = true;
    ctx->state.gx_initialized = true;
    ctx->ppc->r[3] = fifo_va;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXInitGX(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.gx_initialized = true;
    ctx->state.pe_initialized = true;
    ctx->ppc->r[3] = 0u;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

// ============================================================================
// GXFifo.o
// ============================================================================
int32_t lift_GXCPInterruptHandler(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ++ctx->state.cp_irq_count;
    ctx->ppc->r[3] = ctx->state.cp_irq_count;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXInitFifoBase(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    write_fifo_obj_base(*ctx->mem, ctx->ppc->r[3], ctx->ppc->r[4], ctx->ppc->r[5]);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXInitFifoPtrs(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t fifo_va = ctx->ppc->r[3];
    const uint32_t read_ptr = ctx->ppc->r[4];
    const uint32_t write_ptr = ctx->ppc->r[5];
    if (fifo_va != 0u) {
        const uint32_t size = ctx->mem->read_u32(fifo_va + GxFifoObjLayout::kOffSize);
        const uint32_t dist = (write_ptr >= read_ptr) ? (write_ptr - read_ptr) : (size - (read_ptr - write_ptr));
        ctx->mem->write_u32(fifo_va + GxFifoObjLayout::kOffReadPtr, read_ptr);
        ctx->mem->write_u32(fifo_va + GxFifoObjLayout::kOffWritePtr, write_ptr);
        ctx->mem->write_u32(fifo_va + GxFifoObjLayout::kOffCount, dist);
    }
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXInitFifoLimits(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t fifo_va = ctx->ppc->r[3];
    if (fifo_va != 0u) {
        ctx->mem->write_u32(fifo_va + GxFifoObjLayout::kOffHiWater, ctx->ppc->r[4]);
        ctx->mem->write_u32(fifo_va + GxFifoObjLayout::kOffLoWater, ctx->ppc->r[5]);
    }
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXSetCPUFifo(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.cpu_fifo_va = ctx->ppc->r[3];
    ctx->state.fifo_linked = (ctx->state.cpu_fifo_va != 0u && ctx->state.cpu_fifo_va == ctx->state.gp_fifo_va);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXSetGPFifo(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.gp_fifo_va = ctx->ppc->r[3];
    ctx->state.fifo_linked = (ctx->state.cpu_fifo_va != 0u && ctx->state.cpu_fifo_va == ctx->state.gp_fifo_va);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXSetBreakPtCallback(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t prev = ctx->state.break_pt_cb_va;
    ctx->state.break_pt_cb_va = ctx->ppc->r[3];
    ctx->ppc->r[3] = prev;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXFifoInit(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.fifo_initialized = true;
    ctx->ppc->r[3] = 0u;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXFifoReadEnable(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.fifo_read_enabled = true;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXFifoReadDisable(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.fifo_read_enabled = false;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXFifoLink(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.fifo_linked = (ctx->ppc->r[3] != 0u);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXWriteFifoIntEnable(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.fifo_hi_int_enabled = (ctx->ppc->r[3] != 0u);
    ctx->state.fifo_lo_int_enabled = (ctx->ppc->r[4] != 0u);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXWriteFifoIntReset(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    if (ctx->ppc->r[3] != 0u) ctx->state.fifo_hi_int_enabled = false;
    if (ctx->ppc->r[4] != 0u) ctx->state.fifo_lo_int_enabled = false;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXCleanGPFifo(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    if (ctx->state.gp_fifo_va != 0u) {
        const uint32_t wptr = ctx->mem->read_u32(ctx->state.gp_fifo_va + GxFifoObjLayout::kOffWritePtr);
        ctx->mem->write_u32(ctx->state.gp_fifo_va + GxFifoObjLayout::kOffReadPtr, wptr);
        ctx->mem->write_u32(ctx->state.gp_fifo_va + GxFifoObjLayout::kOffCount, 0u);
    }
    ++ctx->state.clean_gp_fifo_count;
    ctx->ppc->r[3] = ctx->state.clean_gp_fifo_count;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXSetCurrentGXThread(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t prev = ctx->state.current_gx_thread_va;
    ctx->state.current_gx_thread_va = (ctx->ppc->r[3] != 0u) ? ctx->ppc->r[3] : ctx->ppc->r[1];
    ctx->ppc->r[3] = prev;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXGetCPUFifo(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->ppc->r[3] = ctx->state.cpu_fifo_va;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXGetGPFifo(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->ppc->r[3] = ctx->state.gp_fifo_va;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

// ============================================================================
// GXMisc.o
// ============================================================================
int32_t lift_GXSetMisc(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.misc_token = ctx->ppc->r[3];
    ctx->state.misc_value = ctx->ppc->r[4];
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXFlush(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ++ctx->state.flush_count;
    ctx->ppc->r[3] = ctx->state.flush_count;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXAbort(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ++ctx->state.abort_count;
    ctx->ppc->r[3] = ctx->state.abort_count;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXAbortFrame(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    return lift_GXAbort(user_ctx, arg0, arg1);
}

int32_t lift_GXDrawDone(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ++ctx->state.draw_done_count;
    ctx->ppc->r[3] = ctx->state.draw_done_count;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXPixModeSync(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ++ctx->state.pix_mode_sync_count;
    ctx->ppc->r[3] = ctx->state.pix_mode_sync_count;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXPokeAlphaMode(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.poke_alpha_func = ctx->ppc->r[3];
    ctx->state.poke_alpha_ref = static_cast<uint8_t>(ctx->ppc->r[4] & 0xFFu);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXPokeAlphaRead(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.poke_alpha_read = ctx->ppc->r[3];
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXPokeAlphaUpdate(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.poke_alpha_update = (ctx->ppc->r[3] != 0u);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXPokeBlendMode(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.poke_blend_type = ctx->ppc->r[3];
    ctx->state.poke_blend_src = ctx->ppc->r[4];
    ctx->state.poke_blend_dst = ctx->ppc->r[5];
    ctx->state.poke_blend_op = ctx->ppc->r[6];
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXPokeColorUpdate(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.poke_color_update = (ctx->ppc->r[3] != 0u);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXPokeDstAlpha(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.poke_dst_alpha_enable = (ctx->ppc->r[3] != 0u);
    ctx->state.poke_dst_alpha_val = static_cast<uint8_t>(ctx->ppc->r[4] & 0xFFu);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXPokeDither(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.poke_dither_enable = (ctx->ppc->r[3] != 0u);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXPokeZMode(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.poke_z_compare = (ctx->ppc->r[3] != 0u);
    ctx->state.poke_z_func = ctx->ppc->r[4];
    ctx->state.poke_z_update = (ctx->ppc->r[5] != 0u);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXSetDrawSyncCallback(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t prev = ctx->state.draw_sync_cb_va;
    ctx->state.draw_sync_cb_va = ctx->ppc->r[3];
    ctx->ppc->r[3] = prev;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXTokenInterruptHandler(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ++ctx->state.token_irq_count;
    ctx->ppc->r[3] = ctx->state.token_irq_count;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXSetDrawDoneCallback(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t prev = ctx->state.draw_done_cb_va;
    ctx->state.draw_done_cb_va = ctx->ppc->r[3];
    ctx->ppc->r[3] = prev;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXFinishInterruptHandler(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ++ctx->state.finish_irq_count;
    ctx->ppc->r[3] = ctx->state.finish_irq_count;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXPEInit(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.pe_initialized = true;
    ctx->ppc->r[3] = 0u;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

// ============================================================================
// GXPerf.o / GXStubs.o
// ============================================================================
int32_t lift_GXClearGPMetric(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ++ctx->state.gp_metric_clear_count;
    ctx->ppc->r[3] = ctx->state.gp_metric_clear_count;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXSetRange(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.range_near = static_cast<float>(ctx->ppc->f[1]);
    ctx->state.range_far = static_cast<float>(ctx->ppc->f[2]);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

// ============================================================================
// GXFrameBuf.o
// ============================================================================
int32_t lift_GXSetDispCopySrc(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.disp_copy_left = static_cast<uint16_t>(ctx->ppc->r[3] & 0xFFFFu);
    ctx->state.disp_copy_top = static_cast<uint16_t>(ctx->ppc->r[4] & 0xFFFFu);
    ctx->state.disp_copy_wd = static_cast<uint16_t>(ctx->ppc->r[5] & 0xFFFFu);
    ctx->state.disp_copy_ht = static_cast<uint16_t>(ctx->ppc->r[6] & 0xFFFFu);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXSetTexCopySrc(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.tex_copy_left = static_cast<uint16_t>(ctx->ppc->r[3] & 0xFFFFu);
    ctx->state.tex_copy_top = static_cast<uint16_t>(ctx->ppc->r[4] & 0xFFFFu);
    ctx->state.tex_copy_wd = static_cast<uint16_t>(ctx->ppc->r[5] & 0xFFFFu);
    ctx->state.tex_copy_ht = static_cast<uint16_t>(ctx->ppc->r[6] & 0xFFFFu);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXSetDispCopyDst(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.disp_copy_dst_wd = static_cast<uint16_t>(ctx->ppc->r[3] & 0xFFFFu);
    ctx->state.disp_copy_dst_ht = static_cast<uint16_t>(ctx->ppc->r[4] & 0xFFFFu);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXSetTexCopyDst(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.tex_copy_dst_wd = static_cast<uint16_t>(ctx->ppc->r[3] & 0xFFFFu);
    ctx->state.tex_copy_dst_ht = static_cast<uint16_t>(ctx->ppc->r[4] & 0xFFFFu);
    ctx->state.tex_copy_fmt = ctx->ppc->r[5];
    ctx->state.tex_copy_mipmap = (ctx->ppc->r[6] != 0u);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXSetDispCopyFrame2Field(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.disp_copy_f2f_mode = ctx->ppc->r[3];
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXSetCopyClamp(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.copy_clamp = ctx->ppc->r[3];
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXSetDispCopyYScale(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const float yscale = std::clamp<float>(static_cast<float>(ctx->ppc->f[1]), 1.0f, 4.0f);
    ctx->state.disp_copy_yscale = yscale;
    const uint32_t lines = static_cast<uint32_t>(std::lround(static_cast<float>(ctx->state.disp_copy_ht) * yscale));
    ctx->ppc->r[3] = lines;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXSetCopyClear(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    // GXColor passed by value or in r3 (RGBA8), clear_z in r4
    ctx->state.copy_clear_rgba = ctx->ppc->r[3];
    ctx->state.copy_clear_z = ctx->ppc->r[4] & 0x00FFFFFFu;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXSetCopyFilter(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.copy_filter_aa = (ctx->ppc->r[3] != 0u);
    ctx->state.copy_filter_vf = (ctx->ppc->r[5] != 0u);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXSetDispCopyGamma(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.disp_copy_gamma = ctx->ppc->r[3];
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXCopyDisp(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t dest_va = ctx->ppc->r[3];
    ctx->state.last_copy_disp_dst_va = dest_va;
    ++ctx->state.copy_disp_count;
    if (dest_va != 0u && ctx->mem->is_valid_range(dest_va, 4u)) {
        // Write YUY2-style Big-Endian clear sentinel header into destination XFB
        ctx->mem->write_u32(dest_va, ctx->state.copy_clear_rgba);
    }
    ctx->ppc->r[3] = ctx->state.copy_disp_count;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXCopyTex(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t dest_va = ctx->ppc->r[3];
    ctx->state.last_copy_tex_dst_va = dest_va;
    ++ctx->state.copy_tex_count;
    if (dest_va != 0u && ctx->mem->is_valid_range(dest_va, 4u)) {
        ctx->mem->write_u32(dest_va, (static_cast<uint32_t>(ctx->state.tex_copy_dst_wd) << 16u) | ctx->state.tex_copy_dst_ht);
    }
    ctx->ppc->r[3] = ctx->state.copy_tex_count;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_GXClearBoundingBox(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ++ctx->state.bbox_clear_count;
    ctx->ppc->r[3] = ctx->state.bbox_clear_count;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

struct HookBinding {
    uint32_t ppc_va;
    std::string_view unit_name;
    std::string_view symbol_name;
    LiftedDispatchFn fn;
};

constexpr std::array<HookBinding, 54u> kAllBindings = {{
    // GXInit.o (3)
    {kGxShutdownVa,               "GXInit.o",     "__GXShutdown",             &lift_GXShutdown},
    {kGxInitVa,                   "GXInit.o",     "GXInit",                   &lift_GXInit},
    {kGxInitGxVa,                 "GXInit.o",     "__GXInitGX",               &lift_GXInitGX},
    // GXFifo.o (17)
    {kGxCpInterruptHandlerVa,     "GXFifo.o",     "GXCPInterruptHandler",     &lift_GXCPInterruptHandler},
    {kGxInitFifoBaseVa,           "GXFifo.o",     "GXInitFifoBase",           &lift_GXInitFifoBase},
    {kGxInitFifoPtrsVa,           "GXFifo.o",     "GXInitFifoPtrs",           &lift_GXInitFifoPtrs},
    {kGxInitFifoLimitsVa,         "GXFifo.o",     "GXInitFifoLimits",         &lift_GXInitFifoLimits},
    {kGxSetCpuFifoVa,             "GXFifo.o",     "GXSetCPUFifo",             &lift_GXSetCPUFifo},
    {kGxSetGpFifoVa,              "GXFifo.o",     "GXSetGPFifo",              &lift_GXSetGPFifo},
    {kGxSetBreakPtCallbackVa,     "GXFifo.o",     "GXSetBreakPtCallback",     &lift_GXSetBreakPtCallback},
    {kGxFifoInitVa,               "GXFifo.o",     "__GXFifoInit",             &lift_GXFifoInit},
    {kGxFifoReadEnableVa,         "GXFifo.o",     "__GXFifoReadEnable",       &lift_GXFifoReadEnable},
    {kGxFifoReadDisableVa,        "GXFifo.o",     "__GXFifoReadDisable",      &lift_GXFifoReadDisable},
    {kGxFifoLinkVa,               "GXFifo.o",     "__GXFifoLink",             &lift_GXFifoLink},
    {kGxWriteFifoIntEnableVa,     "GXFifo.o",     "__GXWriteFifoIntEnable",   &lift_GXWriteFifoIntEnable},
    {kGxWriteFifoIntResetVa,      "GXFifo.o",     "__GXWriteFifoIntReset",    &lift_GXWriteFifoIntReset},
    {kGxCleanGpFifoVa,            "GXFifo.o",     "__GXCleanGPFifo",          &lift_GXCleanGPFifo},
    {kGxSetCurrentGxThreadVa,     "GXFifo.o",     "GXSetCurrentGXThread",     &lift_GXSetCurrentGXThread},
    {kGxGetCpuFifoVa,             "GXFifo.o",     "GXGetCPUFifo",             &lift_GXGetCPUFifo},
    {kGxGetGpFifoVa,              "GXFifo.o",     "GXGetGPFifo",              &lift_GXGetGPFifo},
    // GXMisc.o (19)
    {kGxSetMiscVa,                "GXMisc.o",     "GXSetMisc",                &lift_GXSetMisc},
    {kGxFlushVa,                  "GXMisc.o",     "GXFlush",                  &lift_GXFlush},
    {kGxAbortVa,                  "GXMisc.o",     "__GXAbort",                &lift_GXAbort},
    {kGxAbortFrameVa,             "GXMisc.o",     "GXAbortFrame",             &lift_GXAbortFrame},
    {kGxDrawDoneVa,               "GXMisc.o",     "GXDrawDone",               &lift_GXDrawDone},
    {kGxPixModeSyncVa,            "GXMisc.o",     "GXPixModeSync",            &lift_GXPixModeSync},
    {kGxPokeAlphaModeVa,          "GXMisc.o",     "GXPokeAlphaMode",          &lift_GXPokeAlphaMode},
    {kGxPokeAlphaReadVa,          "GXMisc.o",     "GXPokeAlphaRead",          &lift_GXPokeAlphaRead},
    {kGxPokeAlphaUpdateVa,        "GXMisc.o",     "GXPokeAlphaUpdate",        &lift_GXPokeAlphaUpdate},
    {kGxPokeBlendModeVa,          "GXMisc.o",     "GXPokeBlendMode",          &lift_GXPokeBlendMode},
    {kGxPokeColorUpdateVa,        "GXMisc.o",     "GXPokeColorUpdate",        &lift_GXPokeColorUpdate},
    {kGxPokeDstAlphaVa,           "GXMisc.o",     "GXPokeDstAlpha",           &lift_GXPokeDstAlpha},
    {kGxPokeDitherVa,             "GXMisc.o",     "GXPokeDither",             &lift_GXPokeDither},
    {kGxPokeZModeVa,              "GXMisc.o",     "GXPokeZMode",              &lift_GXPokeZMode},
    {kGxSetDrawSyncCallbackVa,    "GXMisc.o",     "GXSetDrawSyncCallback",    &lift_GXSetDrawSyncCallback},
    {kGxTokenInterruptHandlerVa,  "GXMisc.o",     "GXTokenInterruptHandler",  &lift_GXTokenInterruptHandler},
    {kGxSetDrawDoneCallbackVa,    "GXMisc.o",     "GXSetDrawDoneCallback",    &lift_GXSetDrawDoneCallback},
    {kGxFinishInterruptHandlerVa, "GXMisc.o",     "GXFinishInterruptHandler", &lift_GXFinishInterruptHandler},
    {kGxPeInitVa,                 "GXMisc.o",     "__GXPEInit",               &lift_GXPEInit},
    // GXPerf.o (1)
    {kGxClearGpMetricVa,          "GXPerf.o",     "GXClearGPMetric",          &lift_GXClearGPMetric},
    // GXStubs.o (1)
    {kGxSetRangeVa,               "GXStubs.o",    "__GXSetRange",             &lift_GXSetRange},
    // GXFrameBuf.o (13)
    {kGxSetDispCopySrcVa,         "GXFrameBuf.o", "GXSetDispCopySrc",         &lift_GXSetDispCopySrc},
    {kGxSetTexCopySrcVa,          "GXFrameBuf.o", "GXSetTexCopySrc",          &lift_GXSetTexCopySrc},
    {kGxSetDispCopyDstVa,         "GXFrameBuf.o", "GXSetDispCopyDst",         &lift_GXSetDispCopyDst},
    {kGxSetTexCopyDstVa,          "GXFrameBuf.o", "GXSetTexCopyDst",          &lift_GXSetTexCopyDst},
    {kGxSetDispCopyFrame2FieldVa, "GXFrameBuf.o", "GXSetDispCopyFrame2Field", &lift_GXSetDispCopyFrame2Field},
    {kGxSetCopyClampVa,           "GXFrameBuf.o", "GXSetCopyClamp",           &lift_GXSetCopyClamp},
    {kGxSetDispCopyYScaleVa,      "GXFrameBuf.o", "GXSetDispCopyYScale",      &lift_GXSetDispCopyYScale},
    {kGxSetCopyClearVa,           "GXFrameBuf.o", "GXSetCopyClear",           &lift_GXSetCopyClear},
    {kGxSetCopyFilterVa,          "GXFrameBuf.o", "GXSetCopyFilter",          &lift_GXSetCopyFilter},
    {kGxSetDispCopyGammaVa,       "GXFrameBuf.o", "GXSetDispCopyGamma",       &lift_GXSetDispCopyGamma},
    {kGxCopyDispVa,               "GXFrameBuf.o", "GXCopyDisp",               &lift_GXCopyDisp},
    {kGxCopyTexVa,                "GXFrameBuf.o", "GXCopyTex",                &lift_GXCopyTex},
    {kGxClearBoundingBoxVa,       "GXFrameBuf.o", "GXClearBoundingBox",       &lift_GXClearBoundingBox},
}};

constexpr std::array<GxCoreVerifiedEntry, 54u> kVerifiedEntries = []() constexpr {
    std::array<GxCoreVerifiedEntry, 54u> arr{};
    for (size_t i = 0u; i < kAllBindings.size(); ++i) {
        arr[i] = GxCoreVerifiedEntry{kAllBindings[i].ppc_va, kAllBindings[i].unit_name, kAllBindings[i].symbol_name};
    }
    return arr;
}();

size_t register_unit(DecompDispatchRegistry& reg, std::string_view unit, bool allow_override) {
    size_t count = 0u;
    for (const auto& b : kAllBindings) {
        if (b.unit_name == unit) {
            if (reg.register_handler(b.ppc_va, b.symbol_name, b.fn, allow_override) == DispatchRegisterStatus::Ok) {
                ++count;
            }
        }
    }
    return count;
}

} // namespace

std::span<const GxCoreVerifiedEntry> gx_core_verified_entries() noexcept {
    return kVerifiedEntries;
}

size_t register_gx_core_known_entries(DecompDispatchRegistry& reg) {
    size_t count = 0u;
    for (const auto& e : kVerifiedEntries) {
        if (reg.register_known_entry_point(e.ppc_va, e.symbol_name)) {
            ++count;
        }
    }
    return count;
}

size_t register_gxinit_hooks(DecompDispatchRegistry& reg, bool allow_override)     { return register_unit(reg, "GXInit.o", allow_override); }
size_t register_gxfifo_hooks(DecompDispatchRegistry& reg, bool allow_override)     { return register_unit(reg, "GXFifo.o", allow_override); }
size_t register_gxmisc_hooks(DecompDispatchRegistry& reg, bool allow_override)     { return register_unit(reg, "GXMisc.o", allow_override); }
size_t register_gxperf_hooks(DecompDispatchRegistry& reg, bool allow_override)     { return register_unit(reg, "GXPerf.o", allow_override); }
size_t register_gxstubs_hooks(DecompDispatchRegistry& reg, bool allow_override)    { return register_unit(reg, "GXStubs.o", allow_override); }
size_t register_gxframebuf_hooks(DecompDispatchRegistry& reg, bool allow_override) { return register_unit(reg, "GXFrameBuf.o", allow_override); }

size_t register_gx_core_hooks(DecompDispatchRegistry& reg, bool allow_override) {
    size_t total = 0u;
    total += register_gxinit_hooks(reg, allow_override);
    total += register_gxfifo_hooks(reg, allow_override);
    total += register_gxmisc_hooks(reg, allow_override);
    total += register_gxperf_hooks(reg, allow_override);
    total += register_gxstubs_hooks(reg, allow_override);
    total += register_gxframebuf_hooks(reg, allow_override);
    return total;
}

} // namespace vj::decompiled

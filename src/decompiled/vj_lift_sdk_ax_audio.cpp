#include "vj_lift_sdk_ax_audio.hpp"

#include <algorithm>
#include <cmath>

namespace vj::decompiled {

namespace {

using namespace ax_audio_anchors;

constexpr uint32_t kSyncBitSrcType    = 0x00000001u;
constexpr uint32_t kSyncBitState      = 0x00000002u;
constexpr uint32_t kSyncBitType       = 0x00000004u;
constexpr uint32_t kSyncBitItd        = 0x00000008u;
constexpr uint32_t kSyncBitItdTarget  = 0x00000010u;
constexpr uint32_t kSyncBitAddr       = 0x00000020u;
constexpr uint32_t kSyncBitLoop       = 0x00000040u;
constexpr uint32_t kSyncBitLoopAddr   = 0x00000080u;
constexpr uint32_t kSyncBitEndAddr    = 0x00000100u;
constexpr uint32_t kSyncBitAdpcm      = 0x00000200u;
constexpr uint32_t kSyncBitSrc        = 0x00000400u;
constexpr uint32_t kSyncBitSrcRatio   = 0x00000800u;
constexpr uint32_t kSyncBitAdpcmLoop  = 0x00001000u;
constexpr uint32_t kSyncBitFull       = 0xFFFFFFFFu;

inline uint32_t vpb_va_for_index(uint32_t idx) noexcept {
    return vj::runtime::kGcRamBase + kAxVpbPoolOff + idx * kAxVpbStride;
}

inline uint32_t pb_va_for_index(uint32_t idx) noexcept {
    return vj::runtime::kGcRamBase + kAxPbPoolOff + idx * kAxPbStride;
}

inline uint32_t studio_va() noexcept {
    return vj::runtime::kGcRamBase + kAxStudioOff;
}

inline uint32_t cmd_list_va(uint32_t slot) noexcept {
    return vj::runtime::kGcRamBase + kAxCmdListOff + (slot & 1u) * 0x400u;
}

inline uint32_t aux_buf_va(uint32_t channel_slot, uint32_t ring_idx) noexcept {
    return vj::runtime::kGcRamBase + kAxAuxBaseOff + (channel_slot * 3u + (ring_idx % 3u)) * kAxAuxBufBytes;
}

inline AxAudioLiftContext* unwrap_ctx(void* user_ctx) noexcept {
    auto* ctx = static_cast<AxAudioLiftContext*>(user_ctx);
    if (!ctx || !ctx->ppc || !ctx->mem) {
        return nullptr;
    }
    return ctx;
}

inline void finish_ppc_call(vj::runtime::PPCContext& ppc) noexcept {
    ppc.pc = ppc.lr & 0xFFFFFFFCu;
}

inline bool resolve_vpb_index(uint32_t vpb_va, uint32_t& out_idx) noexcept {
    const uint32_t base = vj::runtime::kGcRamBase + kAxVpbPoolOff;
    if (vpb_va < base) return false;
    const uint32_t off = vpb_va - base;
    if ((off % kAxVpbStride) != 0u) return false;
    const uint32_t idx = off / kAxVpbStride;
    if (idx >= kAxMaxVoices) return false;
    out_idx = idx;
    return true;
}

inline void stack_push_tail(AxAudioState& st, vj::runtime::Memory& mem, uint32_t prio, uint32_t vpb_va) {
    const uint32_t p = prio < kAxPriorityLevels ? prio : (kAxPriorityLevels - 1u);
    const uint32_t old_tail = st.stack_tails[p];
    mem.write_u32(vpb_va + AxVpbLayout::kOffPrev, old_tail);
    mem.write_u32(vpb_va + AxVpbLayout::kOffNext, 0u);
    if (old_tail != 0u) {
        mem.write_u32(old_tail + AxVpbLayout::kOffNext, vpb_va);
    } else {
        st.stack_heads[p] = vpb_va;
    }
    st.stack_tails[p] = vpb_va;
}

inline void stack_remove(AxAudioState& st, vj::runtime::Memory& mem, uint32_t vpb_va) {
    uint32_t idx = 0u;
    if (!resolve_vpb_index(vpb_va, idx)) return;
    const uint32_t p = st.voices[idx].priority < kAxPriorityLevels ? st.voices[idx].priority : 0u;
    const uint32_t prev_va = mem.read_u32(vpb_va + AxVpbLayout::kOffPrev);
    const uint32_t next_va = mem.read_u32(vpb_va + AxVpbLayout::kOffNext);
    if (prev_va != 0u) {
        mem.write_u32(prev_va + AxVpbLayout::kOffNext, next_va);
    } else if (st.stack_heads[p] == vpb_va) {
        st.stack_heads[p] = next_va;
    }
    if (next_va != 0u) {
        mem.write_u32(next_va + AxVpbLayout::kOffPrev, prev_va);
    } else if (st.stack_tails[p] == vpb_va) {
        st.stack_tails[p] = prev_va;
    }
    mem.write_u32(vpb_va + AxVpbLayout::kOffPrev, 0u);
    mem.write_u32(vpb_va + AxVpbLayout::kOffNext, 0u);
}

inline uint32_t stack_pop_head(AxAudioState& st, vj::runtime::Memory& mem, uint32_t prio) {
    if (prio >= kAxPriorityLevels) return 0u;
    const uint32_t head = st.stack_heads[prio];
    if (head == 0u) return 0u;
    stack_remove(st, mem, head);
    return head;
}

inline void push_callback_stack(AxAudioState& st, vj::runtime::Memory& mem, uint32_t vpb_va) {
    mem.write_u32(vpb_va + AxVpbLayout::kOffNext1, st.callback_stack_head);
    st.callback_stack_head = vpb_va;
}

inline uint32_t pop_callback_stack(AxAudioState& st, vj::runtime::Memory& mem) {
    const uint32_t head = st.callback_stack_head;
    if (head == 0u) return 0u;
    st.callback_stack_head = mem.read_u32(head + AxVpbLayout::kOffNext1);
    mem.write_u32(head + AxVpbLayout::kOffNext1, 0u);
    return head;
}

inline void init_alloc_internal(AxAudioState& st, vj::runtime::Memory& mem) {
    st.stack_heads.fill(0u);
    st.stack_tails.fill(0u);
    st.callback_stack_head = 0u;
    for (uint32_t i = 0u; i < kAxMaxVoices; ++i) {
        auto& v = st.voices[i];
        v = AxVoiceState{};
        v.vpb_va = vpb_va_for_index(i);
        v.pb_va = pb_va_for_index(i);
        v.priority = 0u;
        v.allocated = false;
        mem.zero_range(v.vpb_va, kAxVpbStride);
        mem.zero_range(v.pb_va, kAxPbStride);
        mem.write_u32(v.vpb_va + AxVpbLayout::kOffIndex, i);
        mem.write_u32(v.vpb_va + AxVpbLayout::kOffPbAddr, v.pb_va);
        mem.write_u16(v.vpb_va + AxVpbLayout::kOffSrcRatioHi, 1u);
        mem.write_u16(v.vpb_va + AxVpbLayout::kOffSrcRatioLo, 0u);
        stack_push_tail(st, mem, 0u, v.vpb_va);
    }
    st.alloc_initialized = true;
}

inline void init_aux_internal(AxAudioState& st, vj::runtime::Memory& mem) {
    st.aux_index = 0u;
    st.aux_process_count = 0u;
    for (uint32_t ch = 0u; ch < 10u; ++ch) {
        for (uint32_t r = 0u; r < 3u; ++r) {
            mem.zero_range(aux_buf_va(ch, r), kAxAuxBufBytes);
        }
    }
    st.aux_initialized = true;
}

inline void init_spb_internal(AxAudioState& st, vj::runtime::Memory& mem) {
    mem.zero_range(studio_va(), 0x100u);
    st.spb_initialized = true;
}

inline void init_cl_internal(AxAudioState& st, vj::runtime::Memory& mem) {
    st.cmd_list_index = 0u;
    st.cmd_list_cycles = 0u;
    st.mode = 0u;
    mem.zero_range(cmd_list_va(0u), 0x400u);
    mem.zero_range(cmd_list_va(1u), 0x400u);
    st.cl_initialized = true;
}

inline void init_vpb_internal(AxAudioState& st, vj::runtime::Memory& mem) {
    for (uint32_t i = 0u; i < kAxMaxVoices; ++i) {
        const uint32_t pb = pb_va_for_index(i);
        mem.zero_range(pb, kAxPbStride);
        mem.write_u16(pb + 0x00u, 0u); // state = STOP
        mem.write_u16(pb + 0x02u, 0u); // type = NORMAL
        mem.write_u32(pb + 0x04u, (i + 1u < kAxMaxVoices) ? pb_va_for_index(i + 1u) : 0u);
    }
    st.vpb_initialized = true;
}

// ============================================================================
// AX.o
// ============================================================================
int32_t lift_AXInit(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    init_alloc_internal(ctx->state, *ctx->mem);
    init_aux_internal(ctx->state, *ctx->mem);
    init_cl_internal(ctx->state, *ctx->mem);
    init_spb_internal(ctx->state, *ctx->mem);
    init_vpb_internal(ctx->state, *ctx->mem);
    ctx->state.out_dsp_initialized = true;
    ctx->state.out_initialized = true;
    ctx->state.ax_initialized = true;
    ctx->ppc->r[3] = 0u;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

// ============================================================================
// AXAlloc.o
// ============================================================================
int32_t lift_AXGetStackHead(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t prio = ctx->ppc->r[3];
    ctx->ppc->r[3] = (prio < kAxPriorityLevels) ? ctx->state.stack_heads[prio] : 0u;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXServiceCallbackStack(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    uint32_t serviced = 0u;
    while (const uint32_t vpb = pop_callback_stack(ctx->state, *ctx->mem)) {
        uint32_t idx = 0u;
        if (resolve_vpb_index(vpb, idx)) {
            ctx->state.voices[idx].callback_va = 0u;
            ctx->mem->write_u32(vpb + AxVpbLayout::kOffCallback, 0u);
        }
        ++serviced;
    }
    ctx->state.callback_serviced_count += serviced;
    ctx->ppc->r[3] = serviced;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXAllocInit(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    init_alloc_internal(ctx->state, *ctx->mem);
    ctx->ppc->r[3] = 0u;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXPushFreeStack(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t vpb_va = ctx->ppc->r[3];
    uint32_t idx = 0u;
    if (resolve_vpb_index(vpb_va, idx)) {
        ctx->state.voices[idx].priority = 0u;
        ctx->state.voices[idx].allocated = false;
        ctx->mem->write_u32(vpb_va + AxVpbLayout::kOffPriority, 0u);
        stack_push_tail(ctx->state, *ctx->mem, 0u, vpb_va);
    }
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXPushCallbackStack(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t vpb_va = ctx->ppc->r[3];
    if (vpb_va != 0u) {
        push_callback_stack(ctx->state, *ctx->mem, vpb_va);
    }
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXPopCallbackStack(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->ppc->r[3] = pop_callback_stack(ctx->state, *ctx->mem);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXRemoveFromStack(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    stack_remove(ctx->state, *ctx->mem, ctx->ppc->r[3]);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXFreeVoice(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t vpb_va = ctx->ppc->r[3];
    uint32_t idx = 0u;
    if (resolve_vpb_index(vpb_va, idx)) {
        stack_remove(ctx->state, *ctx->mem, vpb_va);
        auto& v = ctx->state.voices[idx];
        v.depop = 1u;
        v.state = 0u;
        v.priority = 0u;
        v.allocated = false;
        ctx->mem->write_u32(vpb_va + AxVpbLayout::kOffDepop, 1u);
        ctx->mem->write_u16(vpb_va + AxVpbLayout::kOffState, 0u);
        ctx->mem->write_u32(vpb_va + AxVpbLayout::kOffPriority, 0u);
        stack_push_tail(ctx->state, *ctx->mem, 0u, vpb_va);
    }
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXAcquireVoice(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    if (!ctx->state.alloc_initialized) {
        init_alloc_internal(ctx->state, *ctx->mem);
    }
    const uint32_t req_prio = std::clamp<uint32_t>(ctx->ppc->r[3], 1u, kAxPriorityLevels - 1u);
    const uint32_t cb_va = ctx->ppc->r[4];
    const uint32_t uctx = ctx->ppc->r[5];

    uint32_t vpb_va = stack_pop_head(ctx->state, *ctx->mem, 0u);
    if (vpb_va == 0u) {
        for (uint32_t p = 1u; p < req_prio; ++p) {
            vpb_va = stack_pop_head(ctx->state, *ctx->mem, p);
            if (vpb_va != 0u) {
                push_callback_stack(ctx->state, *ctx->mem, vpb_va);
                break;
            }
        }
    }
    if (vpb_va != 0u) {
        uint32_t idx = 0u;
        if (resolve_vpb_index(vpb_va, idx)) {
            auto& v = ctx->state.voices[idx];
            v.priority = req_prio;
            v.callback_va = cb_va;
            v.user_ctx = uctx;
            v.sync_bits = kSyncBitFull;
            v.depop = 0u;
            v.state = 0u;
            v.allocated = true;
            ctx->mem->write_u32(vpb_va + AxVpbLayout::kOffPriority, req_prio);
            ctx->mem->write_u32(vpb_va + AxVpbLayout::kOffCallback, cb_va);
            ctx->mem->write_u32(vpb_va + AxVpbLayout::kOffUserContext, uctx);
            ctx->mem->write_u32(vpb_va + AxVpbLayout::kOffSync, kSyncBitFull);
            ctx->mem->write_u32(vpb_va + AxVpbLayout::kOffDepop, 0u);
            stack_push_tail(ctx->state, *ctx->mem, req_prio, vpb_va);
        }
    }
    ctx->ppc->r[3] = vpb_va;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXSetVoicePriority(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t vpb_va = ctx->ppc->r[3];
    const uint32_t new_prio = std::clamp<uint32_t>(ctx->ppc->r[4], 1u, kAxPriorityLevels - 1u);
    uint32_t idx = 0u;
    if (resolve_vpb_index(vpb_va, idx) && ctx->state.voices[idx].allocated) {
        stack_remove(ctx->state, *ctx->mem, vpb_va);
        ctx->state.voices[idx].priority = new_prio;
        ctx->mem->write_u32(vpb_va + AxVpbLayout::kOffPriority, new_prio);
        stack_push_tail(ctx->state, *ctx->mem, new_prio, vpb_va);
    }
    finish_ppc_call(*ctx->ppc);
    return 0;
}

// ============================================================================
// AXAux.o
// ============================================================================
int32_t lift_AXAuxInit(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    init_aux_internal(ctx->state, *ctx->mem);
    ctx->ppc->r[3] = 0u;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXGetAuxAInput(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->ppc->r[3] = aux_buf_va(0u, ctx->state.aux_index);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXGetAuxAInputDpl2(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->ppc->r[3] = aux_buf_va(1u, ctx->state.aux_index);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXGetAuxAOutput(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->ppc->r[3] = aux_buf_va(2u, ctx->state.aux_index);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXGetAuxAOutputDpl2R(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->ppc->r[3] = aux_buf_va(3u, ctx->state.aux_index);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXGetAuxAOutputDpl2Ls(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->ppc->r[3] = aux_buf_va(4u, ctx->state.aux_index);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXGetAuxAOutputDpl2Rs(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->ppc->r[3] = aux_buf_va(5u, ctx->state.aux_index);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXGetAuxBInput(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->ppc->r[3] = aux_buf_va(6u, ctx->state.aux_index);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXGetAuxBOutput(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->ppc->r[3] = aux_buf_va(7u, ctx->state.aux_index);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXGetAuxBForDPL2(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->ppc->r[3] = aux_buf_va(8u, ctx->state.aux_index);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXGetAuxBOutputDPL2(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->ppc->r[3] = aux_buf_va(9u, ctx->state.aux_index);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXProcessAux(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.aux_index = (ctx->state.aux_index + 1u) % 3u;
    ++ctx->state.aux_process_count;
    ctx->ppc->r[3] = ctx->state.aux_index;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

// ============================================================================
// AXCL.o
// ============================================================================
int32_t lift_AXGetCommandListCycles(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->ppc->r[3] = ctx->state.cmd_list_cycles;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXGetCommandListAddress(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->ppc->r[3] = cmd_list_va(ctx->state.cmd_list_index);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXNextFrame(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t out_l = ctx->ppc->r[3];
    const uint32_t out_r = ctx->ppc->r[4];
    const uint32_t cl_va = cmd_list_va(ctx->state.cmd_list_index);
    // Write Big-Endian DSP command list header (opcode 0x0000 = SETUP, 0x0003 = OUTPUT, 0x000F = END)
    ctx->mem->write_u16(cl_va + 0x00u, 0x0000u);
    ctx->mem->write_u16(cl_va + 0x02u, static_cast<uint16_t>(ctx->state.mode));
    ctx->mem->write_u32(cl_va + 0x04u, studio_va());
    ctx->mem->write_u16(cl_va + 0x08u, 0x0003u);
    ctx->mem->write_u32(cl_va + 0x0Au, out_l);
    ctx->mem->write_u32(cl_va + 0x0Eu, out_r);
    ctx->mem->write_u16(cl_va + 0x12u, 0x000Fu);
    ctx->state.cmd_list_cycles = 1280u + (ctx->state.mode * 256u);
    ctx->state.cmd_list_index ^= 1u;
    ctx->ppc->r[3] = cl_va;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXClInit(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    init_cl_internal(ctx->state, *ctx->mem);
    ctx->ppc->r[3] = 0u;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXSetMode(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.mode = std::min<uint32_t>(ctx->ppc->r[3], 2u);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

// ============================================================================
// AXOut.o
// ============================================================================
int32_t lift_AXOutNewFrame(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ++ctx->state.out_frame_count;
    ctx->ppc->r[3] = ctx->state.out_frame_count;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXDSPResumeCallback(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ++ctx->state.dsp_resume_count;
    ctx->ppc->r[3] = ctx->state.dsp_resume_count;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXOutInitDSP(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.out_dsp_initialized = true;
    ctx->ppc->r[3] = 1u;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXOutInit(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.out_dsp_initialized = true;
    ctx->state.out_initialized = true;
    ctx->state.out_frame_count = 0u;
    ctx->ppc->r[3] = 0u;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

// ============================================================================
// AXSPB.o
// ============================================================================
int32_t lift_AXGetStudio(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->ppc->r[3] = studio_va();
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXPrintStudio(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ++ctx->state.spb_print_count;
    ctx->ppc->r[3] = ctx->state.spb_print_count;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXSPBInit(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    init_spb_internal(ctx->state, *ctx->mem);
    ctx->ppc->r[3] = 0u;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXDepopVoice(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t pb_va = ctx->ppc->r[3];
    const int16_t delta_l = (pb_va != 0u) ? ctx->mem->read_s16(pb_va + 0x08u) : int16_t{0};
    const int16_t delta_r = (pb_va != 0u) ? ctx->mem->read_s16(pb_va + 0x0Au) : int16_t{0};
    const uint32_t spb = studio_va();
    const int16_t cur_l = ctx->mem->read_s16(spb + 0x00u);
    const int16_t cur_r = ctx->mem->read_s16(spb + 0x02u);
    ctx->mem->write_u16(spb + 0x00u, static_cast<uint16_t>(cur_l + delta_l));
    ctx->mem->write_u16(spb + 0x02u, static_cast<uint16_t>(cur_r + delta_r));
    ++ctx->state.spb_depop_count;
    ctx->ppc->r[3] = ctx->state.spb_depop_count;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

// ============================================================================
// AXVPB.o
// ============================================================================
int32_t lift_AXGetNumVoices(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    uint32_t active = 0u;
    for (const auto& v : ctx->state.voices) {
        if (v.allocated && v.state != 0u) {
            ++active;
        }
    }
    ctx->ppc->r[3] = active;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXServiceVPB(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t vpb_va = ctx->ppc->r[3];
    uint32_t idx = 0u;
    if (resolve_vpb_index(vpb_va, idx)) {
        auto& v = ctx->state.voices[idx];
        ctx->mem->write_u16(v.pb_va + 0x00u, v.state);
        ctx->mem->write_u16(v.pb_va + 0x02u, v.voice_type);
        ctx->mem->write_u16(v.pb_va + 0x10u, v.loop_flag);
        ctx->mem->write_u16(v.pb_va + 0x12u, v.format);
        ctx->mem->write_u32(v.pb_va + 0x14u, v.loop_addr);
        ctx->mem->write_u32(v.pb_va + 0x18u, v.end_addr);
        ctx->mem->write_u32(v.pb_va + 0x1Cu, v.current_addr);
        ctx->mem->write_u32(v.pb_va + 0x20u, v.src_ratio_fixed);
        v.sync_bits = 0u;
        ctx->mem->write_u32(vpb_va + AxVpbLayout::kOffSync, 0u);
    }
    ++ctx->state.vpb_service_count;
    ctx->ppc->r[3] = ctx->state.vpb_service_count;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXSyncPBs(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    uint32_t synced = 0u;
    for (uint32_t i = 0u; i < kAxMaxVoices; ++i) {
        auto& v = ctx->state.voices[i];
        if (v.sync_bits != 0u) {
            ctx->mem->write_u16(v.pb_va + 0x00u, v.state);
            ctx->mem->write_u16(v.pb_va + 0x02u, v.voice_type);
            ctx->mem->write_u32(v.pb_va + 0x20u, v.src_ratio_fixed);
            v.sync_bits = 0u;
            ctx->mem->write_u32(v.vpb_va + AxVpbLayout::kOffSync, 0u);
            ++synced;
        }
    }
    ++ctx->state.vpb_sync_count;
    ctx->ppc->r[3] = synced;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXGetPBs(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->ppc->r[3] = pb_va_for_index(0u);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXSetPBDefault(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t vpb_va = ctx->ppc->r[3];
    uint32_t idx = 0u;
    if (resolve_vpb_index(vpb_va, idx)) {
        auto& v = ctx->state.voices[idx];
        v.state = 0u;
        v.voice_type = 0u;
        v.src_type = 0u;
        v.itd_on = 0u;
        v.loop_flag = 0u;
        v.src_ratio_fixed = 0x00010000u;
        v.sync_bits = kSyncBitFull;
        ctx->mem->write_u16(vpb_va + AxVpbLayout::kOffState, 0u);
        ctx->mem->write_u16(vpb_va + AxVpbLayout::kOffVoiceType, 0u);
        ctx->mem->write_u32(vpb_va + AxVpbLayout::kOffSrcType, 0u);
        ctx->mem->write_u16(vpb_va + AxVpbLayout::kOffSrcRatioHi, 1u);
        ctx->mem->write_u16(vpb_va + AxVpbLayout::kOffSrcRatioLo, 0u);
        ctx->mem->write_u32(vpb_va + AxVpbLayout::kOffSync, kSyncBitFull);
    }
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXVPBInit(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    init_vpb_internal(ctx->state, *ctx->mem);
    ctx->ppc->r[3] = 0u;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXSetVoiceSrcType(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    uint32_t idx = 0u;
    if (resolve_vpb_index(ctx->ppc->r[3], idx)) {
        ctx->state.voices[idx].src_type = ctx->ppc->r[4];
        ctx->state.voices[idx].sync_bits |= kSyncBitSrcType;
        ctx->mem->write_u32(ctx->ppc->r[3] + AxVpbLayout::kOffSrcType, ctx->ppc->r[4]);
        ctx->mem->write_u32(ctx->ppc->r[3] + AxVpbLayout::kOffSync, ctx->state.voices[idx].sync_bits);
    }
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXSetVoiceState(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    uint32_t idx = 0u;
    if (resolve_vpb_index(ctx->ppc->r[3], idx)) {
        const uint16_t st_val = static_cast<uint16_t>(ctx->ppc->r[4] & 0xFFFFu);
        ctx->state.voices[idx].state = st_val;
        ctx->state.voices[idx].sync_bits |= kSyncBitState;
        ctx->mem->write_u16(ctx->ppc->r[3] + AxVpbLayout::kOffState, st_val);
        ctx->mem->write_u32(ctx->ppc->r[3] + AxVpbLayout::kOffSync, ctx->state.voices[idx].sync_bits);
    }
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXSetVoiceType(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    uint32_t idx = 0u;
    if (resolve_vpb_index(ctx->ppc->r[3], idx)) {
        const uint16_t vt = static_cast<uint16_t>(ctx->ppc->r[4] & 0xFFFFu);
        ctx->state.voices[idx].voice_type = vt;
        ctx->state.voices[idx].sync_bits |= kSyncBitType;
        ctx->mem->write_u16(ctx->ppc->r[3] + AxVpbLayout::kOffVoiceType, vt);
        ctx->mem->write_u32(ctx->ppc->r[3] + AxVpbLayout::kOffSync, ctx->state.voices[idx].sync_bits);
    }
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXSetVoiceItdOn(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    uint32_t idx = 0u;
    if (resolve_vpb_index(ctx->ppc->r[3], idx)) {
        ctx->state.voices[idx].itd_on = 1u;
        ctx->state.voices[idx].sync_bits |= kSyncBitItd;
        ctx->mem->write_u16(ctx->ppc->r[3] + AxVpbLayout::kOffItdFlag, 1u);
        ctx->mem->write_u32(ctx->ppc->r[3] + AxVpbLayout::kOffSync, ctx->state.voices[idx].sync_bits);
    }
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXSetVoiceItdTarget(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    uint32_t idx = 0u;
    if (resolve_vpb_index(ctx->ppc->r[3], idx)) {
        const uint16_t l_shift = static_cast<uint16_t>(ctx->ppc->r[4] & 0xFFFFu);
        const uint16_t r_shift = static_cast<uint16_t>(ctx->ppc->r[5] & 0xFFFFu);
        ctx->state.voices[idx].itd_target_l = l_shift;
        ctx->state.voices[idx].itd_target_r = r_shift;
        ctx->state.voices[idx].sync_bits |= kSyncBitItdTarget;
        ctx->mem->write_u16(ctx->ppc->r[3] + AxVpbLayout::kOffItdTargetL, l_shift);
        ctx->mem->write_u16(ctx->ppc->r[3] + AxVpbLayout::kOffItdTargetR, r_shift);
        ctx->mem->write_u32(ctx->ppc->r[3] + AxVpbLayout::kOffSync, ctx->state.voices[idx].sync_bits);
    }
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXSetVoiceAddr(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t vpb_va = ctx->ppc->r[3];
    const uint32_t addr_struct_va = ctx->ppc->r[4];
    uint32_t idx = 0u;
    if (resolve_vpb_index(vpb_va, idx) && addr_struct_va != 0u) {
        // AXPBADDR Big-Endian: u16 loopFlag, u16 format, u16 loopHi, u16 loopLo, u16 endHi, u16 endLo, u16 curHi, u16 curLo
        const uint16_t loop_flag = ctx->mem->read_u16(addr_struct_va + 0x00u);
        const uint16_t fmt = ctx->mem->read_u16(addr_struct_va + 0x02u);
        const uint32_t loop_a = ctx->mem->read_u32(addr_struct_va + 0x04u);
        const uint32_t end_a = ctx->mem->read_u32(addr_struct_va + 0x08u);
        const uint32_t cur_a = ctx->mem->read_u32(addr_struct_va + 0x0Cu);
        auto& v = ctx->state.voices[idx];
        v.loop_flag = loop_flag;
        v.format = fmt;
        v.loop_addr = loop_a;
        v.end_addr = end_a;
        v.current_addr = cur_a;
        v.sync_bits |= kSyncBitAddr;
        ctx->mem->write_u16(vpb_va + AxVpbLayout::kOffLoopFlag, loop_flag);
        ctx->mem->write_u16(vpb_va + AxVpbLayout::kOffFormat, fmt);
        ctx->mem->write_u32(vpb_va + AxVpbLayout::kOffLoopAddr, loop_a);
        ctx->mem->write_u32(vpb_va + AxVpbLayout::kOffEndAddr, end_a);
        ctx->mem->write_u32(vpb_va + AxVpbLayout::kOffCurrentAddr, cur_a);
        ctx->mem->write_u32(vpb_va + AxVpbLayout::kOffSync, v.sync_bits);
    }
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXSetVoiceLoop(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    uint32_t idx = 0u;
    if (resolve_vpb_index(ctx->ppc->r[3], idx)) {
        const uint16_t lf = static_cast<uint16_t>(ctx->ppc->r[4] & 0xFFFFu);
        ctx->state.voices[idx].loop_flag = lf;
        ctx->state.voices[idx].sync_bits |= kSyncBitLoop;
        ctx->mem->write_u16(ctx->ppc->r[3] + AxVpbLayout::kOffLoopFlag, lf);
        ctx->mem->write_u32(ctx->ppc->r[3] + AxVpbLayout::kOffSync, ctx->state.voices[idx].sync_bits);
    }
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXSetVoiceLoopAddr(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    uint32_t idx = 0u;
    if (resolve_vpb_index(ctx->ppc->r[3], idx)) {
        ctx->state.voices[idx].loop_addr = ctx->ppc->r[4];
        ctx->state.voices[idx].sync_bits |= kSyncBitLoopAddr;
        ctx->mem->write_u32(ctx->ppc->r[3] + AxVpbLayout::kOffLoopAddr, ctx->ppc->r[4]);
        ctx->mem->write_u32(ctx->ppc->r[3] + AxVpbLayout::kOffSync, ctx->state.voices[idx].sync_bits);
    }
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXSetVoiceEndAddr(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    uint32_t idx = 0u;
    if (resolve_vpb_index(ctx->ppc->r[3], idx)) {
        ctx->state.voices[idx].end_addr = ctx->ppc->r[4];
        ctx->state.voices[idx].sync_bits |= kSyncBitEndAddr;
        ctx->mem->write_u32(ctx->ppc->r[3] + AxVpbLayout::kOffEndAddr, ctx->ppc->r[4]);
        ctx->mem->write_u32(ctx->ppc->r[3] + AxVpbLayout::kOffSync, ctx->state.voices[idx].sync_bits);
    }
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXSetVoiceAdpcm(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t vpb_va = ctx->ppc->r[3];
    const uint32_t adpcm_va = ctx->ppc->r[4];
    uint32_t idx = 0u;
    if (resolve_vpb_index(vpb_va, idx) && adpcm_va != 0u) {
        std::array<uint8_t, 40u> buf{};
        if (ctx->mem->read_bytes(adpcm_va, buf.data(), buf.size())) {
            ctx->mem->write_bytes(vpb_va + AxVpbLayout::kOffAdpcm, buf.data(), buf.size());
            ctx->state.voices[idx].sync_bits |= kSyncBitAdpcm;
            ctx->mem->write_u32(vpb_va + AxVpbLayout::kOffSync, ctx->state.voices[idx].sync_bits);
        }
    }
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXSetVoiceSrc(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t vpb_va = ctx->ppc->r[3];
    const uint32_t src_va = ctx->ppc->r[4];
    uint32_t idx = 0u;
    if (resolve_vpb_index(vpb_va, idx) && src_va != 0u) {
        const uint16_t hi = ctx->mem->read_u16(src_va + 0x00u);
        const uint16_t lo = ctx->mem->read_u16(src_va + 0x02u);
        ctx->state.voices[idx].src_ratio_fixed = (static_cast<uint32_t>(hi) << 16u) | lo;
        ctx->state.voices[idx].sync_bits |= kSyncBitSrc;
        ctx->mem->write_u16(vpb_va + AxVpbLayout::kOffSrcRatioHi, hi);
        ctx->mem->write_u16(vpb_va + AxVpbLayout::kOffSrcRatioLo, lo);
        ctx->mem->write_u32(vpb_va + AxVpbLayout::kOffSync, ctx->state.voices[idx].sync_bits);
    }
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXSetVoiceSrcRatio(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t vpb_va = ctx->ppc->r[3];
    uint32_t idx = 0u;
    if (resolve_vpb_index(vpb_va, idx)) {
        const float ratio = static_cast<float>(ctx->ppc->f[1]);
        const float clamped = std::clamp<float>(ratio, 0.0f, 4.0f);
        const uint32_t fixed = static_cast<uint32_t>(std::lround(clamped * 65536.0f));
        ctx->state.voices[idx].src_ratio_fixed = fixed;
        ctx->state.voices[idx].sync_bits |= kSyncBitSrcRatio;
        ctx->mem->write_u16(vpb_va + AxVpbLayout::kOffSrcRatioHi, static_cast<uint16_t>((fixed >> 16u) & 0xFFFFu));
        ctx->mem->write_u16(vpb_va + AxVpbLayout::kOffSrcRatioLo, static_cast<uint16_t>(fixed & 0xFFFFu));
        ctx->mem->write_u32(vpb_va + AxVpbLayout::kOffSync, ctx->state.voices[idx].sync_bits);
    }
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXSetVoiceAdpcmLoop(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t vpb_va = ctx->ppc->r[3];
    const uint32_t loop_va = ctx->ppc->r[4];
    uint32_t idx = 0u;
    if (resolve_vpb_index(vpb_va, idx) && loop_va != 0u) {
        std::array<uint8_t, 6u> buf{};
        if (ctx->mem->read_bytes(loop_va, buf.data(), buf.size())) {
            ctx->mem->write_bytes(vpb_va + AxVpbLayout::kOffAdpcmLoop, buf.data(), buf.size());
            ctx->state.voices[idx].sync_bits |= kSyncBitAdpcmLoop;
            ctx->mem->write_u32(vpb_va + AxVpbLayout::kOffSync, ctx->state.voices[idx].sync_bits);
        }
    }
    finish_ppc_call(*ctx->ppc);
    return 0;
}

// ============================================================================
// ai.o
// ============================================================================
int32_t lift_AIRegisterDMACallback(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t prev = ctx->state.ai_dma_callback_va;
    ctx->state.ai_dma_callback_va = ctx->ppc->r[3];
    ctx->ppc->r[3] = prev;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AIInitDMA(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.ai_dma_addr = ctx->ppc->r[3] & 0xFFFFFFE0u;
    ctx->state.ai_dma_length = ctx->ppc->r[4] & 0xFFFFFFE0u;
    ctx->ppc->r[3] = 0u;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AIStartDMA(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.ai_dma_started = true;
    ctx->ppc->r[3] = 1u;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AISetStreamPlayState(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.ai_stream_play_state = ctx->ppc->r[3] & 1u;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AIGetStreamPlayState(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->ppc->r[3] = ctx->state.ai_stream_play_state;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AISetDSPSampleRate(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.ai_dsp_sample_rate = ctx->ppc->r[3] & 1u;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AIGetDSPSampleRate(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->ppc->r[3] = ctx->state.ai_dsp_sample_rate;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AISetStreamSampleRate(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.ai_stream_sample_rate = ctx->ppc->r[3] & 1u;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AIGetStreamSampleRate(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->ppc->r[3] = ctx->state.ai_stream_sample_rate;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AISetStreamVolLeft(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.ai_stream_vol_left = static_cast<uint8_t>(ctx->ppc->r[3] & 0xFFu);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AIGetStreamVolLeft(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->ppc->r[3] = ctx->state.ai_stream_vol_left;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AISetStreamVolRight(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.ai_stream_vol_right = static_cast<uint8_t>(ctx->ppc->r[3] & 0xFFu);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AIGetStreamVolRight(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->ppc->r[3] = ctx->state.ai_stream_vol_right;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AIInit(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.ai_initialized = true;
    ctx->state.ai_dma_started = false;
    ctx->state.ai_stream_play_state = 0u;
    ctx->state.ai_stream_vol_left = 0u;
    ctx->state.ai_stream_vol_right = 0u;
    ctx->ppc->r[3] = 0u;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AISHandler(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ++ctx->state.ai_ais_irq_count;
    ctx->ppc->r[3] = ctx->state.ai_ais_irq_count;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AIDHandler(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ++ctx->state.ai_aid_irq_count;
    ctx->ppc->r[3] = ctx->state.ai_aid_irq_count;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AICallbackStackSwitch(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ++ctx->state.ai_stack_switch_count;
    ctx->ppc->r[3] = ctx->state.ai_stack_switch_count;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AISrcInit(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.ai_src_initialized = true;
    ctx->ppc->r[3] = 0u;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

struct HookBinding {
    uint32_t ppc_va;
    std::string_view unit_name;
    std::string_view symbol_name;
    LiftedDispatchFn fn;
};

constexpr std::array<HookBinding, 73u> kAllBindings = {{
    // AX.o (1)
    {kAxInitVa,                  "AX.o",      "AXInit",                      &lift_AXInit},
    // AXAlloc.o (10)
    {kAxGetStackHeadVa,          "AXAlloc.o", "__AXGetStackHead",            &lift_AXGetStackHead},
    {kAxServiceCallbackStackVa,  "AXAlloc.o", "__AXServiceCallbackStack",    &lift_AXServiceCallbackStack},
    {kAxAllocInitVa,             "AXAlloc.o", "__AXAllocInit",               &lift_AXAllocInit},
    {kAxPushFreeStackVa,         "AXAlloc.o", "__AXPushFreeStack",           &lift_AXPushFreeStack},
    {kAxPushCallbackStackVa,     "AXAlloc.o", "__AXPushCallbackStack",       &lift_AXPushCallbackStack},
    {kAxPopCallbackStackVa,      "AXAlloc.o", "__AXPopCallbackStack",        &lift_AXPopCallbackStack},
    {kAxRemoveFromStackVa,       "AXAlloc.o", "__AXRemoveFromStack",         &lift_AXRemoveFromStack},
    {kAxFreeVoiceVa,             "AXAlloc.o", "AXFreeVoice",                 &lift_AXFreeVoice},
    {kAxAcquireVoiceVa,          "AXAlloc.o", "AXAcquireVoice",              &lift_AXAcquireVoice},
    {kAxSetVoicePriorityVa,      "AXAlloc.o", "AXSetVoicePriority",          &lift_AXSetVoicePriority},
    // AXAux.o (12)
    {kAxAuxInitVa,               "AXAux.o",   "__AXAuxInit",                 &lift_AXAuxInit},
    {kAxGetAuxAInputVa,          "AXAux.o",   "__AXGetAuxAInput",            &lift_AXGetAuxAInput},
    {kAxGetAuxAInputDpl2Va,      "AXAux.o",   "__AXGetAuxAInputDpl2",        &lift_AXGetAuxAInputDpl2},
    {kAxGetAuxAOutputVa,         "AXAux.o",   "__AXGetAuxAOutput",           &lift_AXGetAuxAOutput},
    {kAxGetAuxAOutputDpl2RVa,    "AXAux.o",   "__AXGetAuxAOutputDpl2R",      &lift_AXGetAuxAOutputDpl2R},
    {kAxGetAuxAOutputDpl2LsVa,   "AXAux.o",   "__AXGetAuxAOutputDpl2Ls",     &lift_AXGetAuxAOutputDpl2Ls},
    {kAxGetAuxAOutputDpl2RsVa,   "AXAux.o",   "__AXGetAuxAOutputDpl2Rs",     &lift_AXGetAuxAOutputDpl2Rs},
    {kAxGetAuxBInputVa,          "AXAux.o",   "__AXGetAuxBInput",            &lift_AXGetAuxBInput},
    {kAxGetAuxBOutputVa,         "AXAux.o",   "__AXGetAuxBOutput",           &lift_AXGetAuxBOutput},
    {kAxGetAuxBForDpl2Va,        "AXAux.o",   "__AXGetAuxBForDPL2",          &lift_AXGetAuxBForDPL2},
    {kAxGetAuxBOutputDpl2Va,     "AXAux.o",   "__AXGetAuxBOutputDPL2",       &lift_AXGetAuxBOutputDPL2},
    {kAxProcessAuxVa,            "AXAux.o",   "__AXProcessAux",              &lift_AXProcessAux},
    // AXCL.o (5)
    {kAxGetCommandListCyclesVa,  "AXCL.o",    "__AXGetCommandListCycles",    &lift_AXGetCommandListCycles},
    {kAxGetCommandListAddressVa, "AXCL.o",    "__AXGetCommandListAddress",   &lift_AXGetCommandListAddress},
    {kAxNextFrameVa,             "AXCL.o",    "__AXNextFrame",               &lift_AXNextFrame},
    {kAxClInitVa,                "AXCL.o",    "__AXClInit",                  &lift_AXClInit},
    {kAxSetModeVa,               "AXCL.o",    "AXSetMode",                   &lift_AXSetMode},
    // AXOut.o (4)
    {kAxOutNewFrameVa,           "AXOut.o",   "__AXOutNewFrame",             &lift_AXOutNewFrame},
    {kAxDspResumeCallbackVa,     "AXOut.o",   "__AXDSPResumeCallback",       &lift_AXDSPResumeCallback},
    {kAxOutInitDspVa,            "AXOut.o",   "__AXOutInitDSP",              &lift_AXOutInitDSP},
    {kAxOutInitVa,               "AXOut.o",   "__AXOutInit",                 &lift_AXOutInit},
    // AXSPB.o (4)
    {kAxGetStudioVa,             "AXSPB.o",   "__AXGetStudio",               &lift_AXGetStudio},
    {kAxPrintStudioVa,           "AXSPB.o",   "__AXPrintStudio",             &lift_AXPrintStudio},
    {kAxSpbInitVa,               "AXSPB.o",   "__AXSPBInit",                 &lift_AXSPBInit},
    {kAxDepopVoiceVa,            "AXSPB.o",   "__AXDepopVoice",              &lift_AXDepopVoice},
    // AXVPB.o (19)
    {kAxGetNumVoicesVa,          "AXVPB.o",   "__AXGetNumVoices",            &lift_AXGetNumVoices},
    {kAxServiceVpbVa,            "AXVPB.o",   "__AXServiceVPB",              &lift_AXServiceVPB},
    {kAxSyncPbsVa,               "AXVPB.o",   "__AXSyncPBs",                 &lift_AXSyncPBs},
    {kAxGetPbsVa,                "AXVPB.o",   "__AXGetPBs",                  &lift_AXGetPBs},
    {kAxSetPbDefaultVa,          "AXVPB.o",   "__AXSetPBDefault",            &lift_AXSetPBDefault},
    {kAxVpbInitVa,               "AXVPB.o",   "__AXVPBInit",                 &lift_AXVPBInit},
    {kAxSetVoiceSrcTypeVa,       "AXVPB.o",   "AXSetVoiceSrcType",           &lift_AXSetVoiceSrcType},
    {kAxSetVoiceStateVa,         "AXVPB.o",   "AXSetVoiceState",             &lift_AXSetVoiceState},
    {kAxSetVoiceTypeVa,          "AXVPB.o",   "AXSetVoiceType",              &lift_AXSetVoiceType},
    {kAxSetVoiceItdOnVa,         "AXVPB.o",   "AXSetVoiceItdOn",             &lift_AXSetVoiceItdOn},
    {kAxSetVoiceItdTargetVa,     "AXVPB.o",   "AXSetVoiceItdTarget",         &lift_AXSetVoiceItdTarget},
    {kAxSetVoiceAddrVa,          "AXVPB.o",   "AXSetVoiceAddr",              &lift_AXSetVoiceAddr},
    {kAxSetVoiceLoopVa,          "AXVPB.o",   "AXSetVoiceLoop",              &lift_AXSetVoiceLoop},
    {kAxSetVoiceLoopAddrVa,      "AXVPB.o",   "AXSetVoiceLoopAddr",          &lift_AXSetVoiceLoopAddr},
    {kAxSetVoiceEndAddrVa,       "AXVPB.o",   "AXSetVoiceEndAddr",           &lift_AXSetVoiceEndAddr},
    {kAxSetVoiceAdpcmVa,         "AXVPB.o",   "AXSetVoiceAdpcm",             &lift_AXSetVoiceAdpcm},
    {kAxSetVoiceSrcVa,           "AXVPB.o",   "AXSetVoiceSrc",               &lift_AXSetVoiceSrc},
    {kAxSetVoiceSrcRatioVa,      "AXVPB.o",   "AXSetVoiceSrcRatio",          &lift_AXSetVoiceSrcRatio},
    {kAxSetVoiceAdpcmLoopVa,     "AXVPB.o",   "AXSetVoiceAdpcmLoop",         &lift_AXSetVoiceAdpcmLoop},
    // ai.o (18)
    {kAiRegisterDmaCallbackVa,   "ai.o",      "AIRegisterDMACallback",       &lift_AIRegisterDMACallback},
    {kAiInitDmaVa,               "ai.o",      "AIInitDMA",                   &lift_AIInitDMA},
    {kAiStartDmaVa,              "ai.o",      "AIStartDMA",                  &lift_AIStartDMA},
    {kAiSetStreamPlayStateVa,    "ai.o",      "AISetStreamPlayState",        &lift_AISetStreamPlayState},
    {kAiGetStreamPlayStateVa,    "ai.o",      "AIGetStreamPlayState",        &lift_AIGetStreamPlayState},
    {kAiSetDspSampleRateVa,      "ai.o",      "AISetDSPSampleRate",          &lift_AISetDSPSampleRate},
    {kAiGetDspSampleRateVa,      "ai.o",      "AIGetDSPSampleRate",          &lift_AIGetDSPSampleRate},
    {kAiSetStreamSampleRateVa,   "ai.o",      "__AI_set_stream_sample_rate", &lift_AISetStreamSampleRate},
    {kAiGetStreamSampleRateVa,   "ai.o",      "AIGetStreamSampleRate",       &lift_AIGetStreamSampleRate},
    {kAiSetStreamVolLeftVa,      "ai.o",      "AISetStreamVolLeft",          &lift_AISetStreamVolLeft},
    {kAiGetStreamVolLeftVa,      "ai.o",      "AIGetStreamVolLeft",          &lift_AIGetStreamVolLeft},
    {kAiSetStreamVolRightVa,     "ai.o",      "AISetStreamVolRight",         &lift_AISetStreamVolRight},
    {kAiGetStreamVolRightVa,     "ai.o",      "AIGetStreamVolRight",         &lift_AIGetStreamVolRight},
    {kAiInitVa,                  "ai.o",      "AIInit",                      &lift_AIInit},
    {kAiAisHandlerVa,            "ai.o",      "__AISHandler",                &lift_AISHandler},
    {kAiAidHandlerVa,            "ai.o",      "__AIDHandler",                &lift_AIDHandler},
    {kAiCallbackStackSwitchVa,   "ai.o",      "__AICallbackStackSwitch",     &lift_AICallbackStackSwitch},
    {kAiSrcInitVa,               "ai.o",      "__AI_SRC_INIT",               &lift_AISrcInit},
}};

constexpr std::array<AxAudioVerifiedEntry, 73u> kVerifiedEntries = []() constexpr {
    std::array<AxAudioVerifiedEntry, 73u> arr{};
    for (size_t i = 0u; i < kAllBindings.size(); ++i) {
        arr[i] = AxAudioVerifiedEntry{kAllBindings[i].ppc_va, kAllBindings[i].unit_name, kAllBindings[i].symbol_name};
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

std::span<const AxAudioVerifiedEntry> ax_audio_verified_entries() noexcept {
    return kVerifiedEntries;
}

size_t register_ax_audio_known_entries(DecompDispatchRegistry& reg) {
    size_t count = 0u;
    for (const auto& e : kVerifiedEntries) {
        if (reg.register_known_entry_point(e.ppc_va, e.symbol_name)) {
            ++count;
        }
    }
    return count;
}

size_t register_ax_hooks(DecompDispatchRegistry& reg, bool allow_override) {
    return register_unit(reg, "AX.o", allow_override);
}

size_t register_axalloc_hooks(DecompDispatchRegistry& reg, bool allow_override) {
    return register_unit(reg, "AXAlloc.o", allow_override);
}

size_t register_axaux_hooks(DecompDispatchRegistry& reg, bool allow_override) {
    return register_unit(reg, "AXAux.o", allow_override);
}

size_t register_axcl_hooks(DecompDispatchRegistry& reg, bool allow_override) {
    return register_unit(reg, "AXCL.o", allow_override);
}

size_t register_axout_hooks(DecompDispatchRegistry& reg, bool allow_override) {
    return register_unit(reg, "AXOut.o", allow_override);
}

size_t register_axspb_hooks(DecompDispatchRegistry& reg, bool allow_override) {
    return register_unit(reg, "AXSPB.o", allow_override);
}

size_t register_axvpb_hooks(DecompDispatchRegistry& reg, bool allow_override) {
    return register_unit(reg, "AXVPB.o", allow_override);
}

size_t register_ai_hooks(DecompDispatchRegistry& reg, bool allow_override) {
    return register_unit(reg, "ai.o", allow_override);
}

size_t register_ax_audio_hooks(DecompDispatchRegistry& reg, bool allow_override) {
    size_t total = 0u;
    total += register_ax_hooks(reg, allow_override);
    total += register_axalloc_hooks(reg, allow_override);
    total += register_axaux_hooks(reg, allow_override);
    total += register_axcl_hooks(reg, allow_override);
    total += register_axout_hooks(reg, allow_override);
    total += register_axspb_hooks(reg, allow_override);
    total += register_axvpb_hooks(reg, allow_override);
    total += register_ai_hooks(reg, allow_override);
    return total;
}

} // namespace vj::decompiled

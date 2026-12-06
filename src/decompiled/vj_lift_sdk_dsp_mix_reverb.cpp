#include "vj_lift_sdk_dsp_mix_reverb.hpp"

#include <algorithm>
#include <vector>

namespace vj::decompiled {

namespace {

using namespace dsp_mix_reverb_anchors;

inline DspMixReverbLiftContext* unwrap_ctx(void* user_ctx) noexcept {
    auto* ctx = static_cast<DspMixReverbLiftContext*>(user_ctx);
    if (!ctx || !ctx->ppc || !ctx->mem) {
        return nullptr;
    }
    return ctx;
}

inline void finish_ppc_call(vj::runtime::PPCContext& ppc) noexcept {
    ppc.pc = ppc.lr & 0xFFFFFFFCu;
}

inline bool execute_aram_dma(
    vj::runtime::Memory& mem,
    uint32_t direction,
    uint32_t mram_addr,
    uint32_t aram_addr,
    uint32_t length) {
    if (length == 0u) return true;
    const uint32_t mram_va = (mram_addr >= vj::runtime::kGcRamBase)
        ? mram_addr
        : (vj::runtime::kGcRamBase | (mram_addr & 0x0FFFFFFFu));
    const uint32_t aram_off = aram_addr & (vj::runtime::kGcAramSize - 1u);
    const uint32_t aram_va = vj::runtime::kGcAramBase + aram_off;
    std::vector<uint8_t> tmp(length, uint8_t{0});
    if (direction == 0u) {
        // MRAM -> ARAM
        if (!mem.read_bytes(mram_va, tmp.data(), length)) return false;
        return mem.write_bytes(aram_va, tmp.data(), length);
    }
    // ARAM -> MRAM
    if (!mem.read_bytes(aram_va, tmp.data(), length)) return false;
    return mem.write_bytes(mram_va, tmp.data(), length);
}

inline void compute_mix_gains(MixChannelState& ch) noexcept {
    const uint32_t pan_clamped = std::min<uint32_t>(ch.pan, 127u);
    const uint32_t left_weight = 127u - pan_clamped;
    const uint32_t right_weight = pan_clamped;
    const int32_t total_db = static_cast<int32_t>(ch.input_db) + static_cast<int32_t>(ch.fader_db);
    const uint32_t base_gain = (total_db <= -904) ? 0u : 0x8000u;
    ch.gain_l = static_cast<uint16_t>((base_gain * left_weight) / 127u);
    ch.gain_r = static_cast<uint16_t>((base_gain * right_weight) / 127u);
}

// ============================================================================
// ar.o
// ============================================================================
int32_t lift_ARRegisterDMACallback(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t prev = ctx->state.ar_dma_callback_va;
    ctx->state.ar_dma_callback_va = ctx->ppc->r[3];
    ctx->ppc->r[3] = prev;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_ARStartDMA(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t type = ctx->ppc->r[3] & 1u;
    const uint32_t mainmem = ctx->ppc->r[4];
    const uint32_t aram = ctx->ppc->r[5];
    const uint32_t length = ctx->ppc->r[6] & 0xFFFFFFE0u;
    const bool ok = execute_aram_dma(*ctx->mem, type, mainmem, aram, length);
    if (ok) {
        ctx->state.ar_dma_bytes_transferred += length;
    }
    ctx->ppc->r[3] = ok ? 0u : 1u;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_ARInit(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.ar_initialized = true;
    ctx->state.ar_stack_base = 0x00004000u;
    ctx->state.ar_size_bytes = vj::runtime::kGcAramSize;
    ctx->ppc->r[3] = ctx->state.ar_stack_base;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_ARHandler(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ++ctx->state.ar_irq_count;
    ctx->ppc->r[3] = ctx->state.ar_irq_count;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_ARChecksize(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.ar_size_bytes = vj::runtime::kGcAramSize;
    ctx->ppc->r[3] = ctx->state.ar_size_bytes;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

// ============================================================================
// arq.o
// ============================================================================
int32_t lift_ARQInterruptServiceRoutine(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    if (!ctx->state.arq_queue.empty()) {
        const auto req = ctx->state.arq_queue.front();
        ctx->state.arq_queue.pop_front();
        if (execute_aram_dma(*ctx->mem, req.type, (req.type == 0u) ? req.src : req.dst, (req.type == 0u) ? req.dst : req.src, req.length)) {
            ctx->state.ar_dma_bytes_transferred += req.length;
        }
        ++ctx->state.arq_completed_count;
    }
    ctx->ppc->r[3] = ctx->state.arq_completed_count;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_ARQInit(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.arq_initialized = true;
    ctx->state.arq_queue.clear();
    ctx->state.arq_completed_count = 0u;
    ctx->ppc->r[3] = 0u;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_ARQPostRequest(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    // ARQPostRequest(ARQRequest* task, u32 owner, u32 type, u32 prio, u32 src, u32 dst, u32 len, ARQCallback cb)
    ArqRequestRecord rec{};
    rec.task_va = ctx->ppc->r[3];
    rec.owner = ctx->ppc->r[4];
    rec.type = ctx->ppc->r[5] & 1u;
    rec.priority = ctx->ppc->r[6] & 1u;
    rec.src = ctx->ppc->r[7];
    rec.dst = ctx->ppc->r[8];
    rec.length = ctx->ppc->r[9] & 0xFFFFFFE0u;
    rec.callback_va = ctx->ppc->r[10];

    if (rec.task_va != 0u) {
        ctx->mem->write_u32(rec.task_va + 0x04u, rec.owner);
        ctx->mem->write_u32(rec.task_va + 0x08u, rec.type);
        ctx->mem->write_u32(rec.task_va + 0x0Cu, rec.priority);
        ctx->mem->write_u32(rec.task_va + 0x10u, rec.src);
        ctx->mem->write_u32(rec.task_va + 0x14u, rec.dst);
        ctx->mem->write_u32(rec.task_va + 0x18u, rec.length);
        ctx->mem->write_u32(rec.task_va + 0x1Cu, rec.callback_va);
    }

    if (rec.priority == 1u) {
        // High-priority executes immediately on clean-room path
        if (execute_aram_dma(*ctx->mem, rec.type, (rec.type == 0u) ? rec.src : rec.dst, (rec.type == 0u) ? rec.dst : rec.src, rec.length)) {
            ctx->state.ar_dma_bytes_transferred += rec.length;
        }
        ++ctx->state.arq_completed_count;
    } else {
        ctx->state.arq_queue.push_back(rec);
    }
    ctx->ppc->r[3] = 0u;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_ARQFlushQueue(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t cleared = static_cast<uint32_t>(ctx->state.arq_queue.size());
    ctx->state.arq_queue.clear();
    ctx->ppc->r[3] = cleared;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

// ============================================================================
// dsp.o
// ============================================================================
int32_t lift_DSPCheckMailToDSP(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    // 0 = mailbox ready to receive
    ctx->ppc->r[3] = 0u;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_DSPCheckMailFromDSP(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->ppc->r[3] = ctx->state.dsp_mail_from.empty() ? 0u : 1u;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_DSPReadMailFromDSP(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    uint32_t mail = 0u;
    if (!ctx->state.dsp_mail_from.empty()) {
        mail = ctx->state.dsp_mail_from.front();
        ctx->state.dsp_mail_from.pop_front();
    }
    ctx->ppc->r[3] = mail;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_DSPSendMailToDSP(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t mail = ctx->ppc->r[3];
    ctx->state.dsp_mail_to.push_back(mail);
    // Echo acknowledgement into from-DSP mailbox for clean-room handshake
    ctx->state.dsp_mail_from.push_back(0xDCD10000u | (mail & 0xFFFFu));
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_DSPInit(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.dsp_initialized = true;
    ctx->state.dsp_mail_to.clear();
    ctx->state.dsp_mail_from.clear();
    ctx->state.dsp_task_queue.clear();
    ctx->state.dsp_active_task_va = 0u;
    ctx->ppc->r[3] = 0u;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_DSPCheckInit(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->ppc->r[3] = ctx->state.dsp_initialized ? 1u : 0u;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_DSPAddTask(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t task_va = ctx->ppc->r[3];
    if (task_va != 0u) {
        ctx->mem->write_u32(task_va + 0x00u, 0u); // state = INIT
        ctx->state.dsp_task_queue.push_back(task_va);
        if (ctx->state.dsp_active_task_va == 0u) {
            ctx->state.dsp_active_task_va = task_va;
            ctx->mem->write_u32(task_va + 0x00u, 1u); // state = RUN
        }
    }
    ctx->ppc->r[3] = task_va;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_DSPAssertTask(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t task_va = ctx->ppc->r[3];
    if (task_va != 0u) {
        ctx->state.dsp_active_task_va = task_va;
        ctx->mem->write_u32(task_va + 0x00u, 1u);
    }
    ctx->ppc->r[3] = task_va;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

// ============================================================================
// dsp_task.o
// ============================================================================
int32_t lift_DSPHandler(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ++ctx->state.dsp_irq_count;
    ctx->ppc->r[3] = ctx->state.dsp_irq_count;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_DSPExecTask(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t curr_va = ctx->ppc->r[3];
    const uint32_t next_va = ctx->ppc->r[4];
    if (curr_va != 0u) {
        ctx->mem->write_u32(curr_va + 0x00u, 2u); // YIELDED
    }
    if (next_va != 0u) {
        ctx->mem->write_u32(next_va + 0x00u, 1u); // RUN
        ctx->state.dsp_active_task_va = next_va;
    }
    ++ctx->state.dsp_exec_count;
    ctx->ppc->r[3] = ctx->state.dsp_exec_count;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_DSPBootTask(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t task_va = ctx->ppc->r[3];
    if (task_va != 0u) {
        ctx->state.dsp_active_task_va = task_va;
        ctx->mem->write_u32(task_va + 0x00u, 1u);
    }
    ++ctx->state.dsp_boot_count;
    ctx->ppc->r[3] = ctx->state.dsp_boot_count;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_DSPInsertTask(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t task_va = ctx->ppc->r[3];
    if (task_va != 0u) {
        ctx->state.dsp_task_queue.push_back(task_va);
    }
    ctx->ppc->r[3] = static_cast<uint32_t>(ctx->state.dsp_task_queue.size());
    finish_ppc_call(*ctx->ppc);
    return 0;
}

// ============================================================================
// mix.o
// ============================================================================
int32_t lift_MIXSetPanInternal(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t vpb_va = ctx->ppc->r[3];
    const uint8_t pan = static_cast<uint8_t>(std::min<uint32_t>(ctx->ppc->r[4], 127u));
    auto& ch = ctx->state.mix_channels[vpb_va];
    ch.vpb_va = vpb_va;
    ch.pan = pan;
    ch.dirty = true;
    compute_mix_gains(ch);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_MIXInit(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.mix_initialized = true;
    ctx->state.mix_sound_mode = 0u;
    ctx->state.mix_channels.clear();
    ctx->ppc->r[3] = 0u;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_MIXGetSoundMode(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->ppc->r[3] = ctx->state.mix_sound_mode;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_MIXInitChannel(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    // MIXInitChannel(AXVPB* p, u32 mode, s32 input, s32 auxA, s32 auxB, s32 pan, s32 span, s32 fader)
    const uint32_t vpb_va = ctx->ppc->r[3];
    MixChannelState ch{};
    ch.vpb_va = vpb_va;
    ch.input_db = static_cast<int16_t>(static_cast<int32_t>(ctx->ppc->r[5]));
    ch.aux_a_db = static_cast<int16_t>(static_cast<int32_t>(ctx->ppc->r[6]));
    ch.aux_b_db = static_cast<int16_t>(static_cast<int32_t>(ctx->ppc->r[7]));
    ch.pan = static_cast<uint8_t>(std::min<uint32_t>(ctx->ppc->r[8], 127u));
    ch.span = static_cast<uint8_t>(std::min<uint32_t>(ctx->ppc->r[9], 127u));
    ch.fader_db = static_cast<int16_t>(static_cast<int32_t>(ctx->ppc->r[10]));
    ch.active = true;
    ch.dirty = true;
    compute_mix_gains(ch);
    ctx->state.mix_channels[vpb_va] = ch;
    ctx->ppc->r[3] = 0u;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_MIXReleaseChannel(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.mix_channels.erase(ctx->ppc->r[3]);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_MIXSetInput(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    auto& ch = ctx->state.mix_channels[ctx->ppc->r[3]];
    ch.vpb_va = ctx->ppc->r[3];
    ch.input_db = static_cast<int16_t>(static_cast<int32_t>(ctx->ppc->r[4]));
    ch.dirty = true;
    compute_mix_gains(ch);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_MIXSetAuxA(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    auto& ch = ctx->state.mix_channels[ctx->ppc->r[3]];
    ch.vpb_va = ctx->ppc->r[3];
    ch.aux_a_db = static_cast<int16_t>(static_cast<int32_t>(ctx->ppc->r[4]));
    ch.dirty = true;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_MIXSetAuxB(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    auto& ch = ctx->state.mix_channels[ctx->ppc->r[3]];
    ch.vpb_va = ctx->ppc->r[3];
    ch.aux_b_db = static_cast<int16_t>(static_cast<int32_t>(ctx->ppc->r[4]));
    ch.dirty = true;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_MIXSetPan(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    return lift_MIXSetPanInternal(user_ctx, arg0, arg1);
}

int32_t lift_MIXSetSPan(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    auto& ch = ctx->state.mix_channels[ctx->ppc->r[3]];
    ch.vpb_va = ctx->ppc->r[3];
    ch.span = static_cast<uint8_t>(std::min<uint32_t>(ctx->ppc->r[4], 127u));
    ch.dirty = true;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_MIXSetFader(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    auto& ch = ctx->state.mix_channels[ctx->ppc->r[3]];
    ch.vpb_va = ctx->ppc->r[3];
    ch.fader_db = static_cast<int16_t>(static_cast<int32_t>(ctx->ppc->r[4]));
    ch.dirty = true;
    compute_mix_gains(ch);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_MIXUpdateSettings(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    uint32_t updated = 0u;
    for (auto& kv : ctx->state.mix_channels) {
        auto& ch = kv.second;
        if (ch.dirty && ch.vpb_va != 0u) {
            compute_mix_gains(ch);
            // Write Big-Endian gain_l / gain_r to guest VPB mix offset (+0x80/+0x82)
            ctx->mem->write_u16(ch.vpb_va + 0x80u, ch.gain_l);
            ctx->mem->write_u16(ch.vpb_va + 0x82u, ch.gain_r);
            ch.dirty = false;
            ++updated;
        }
    }
    ++ctx->state.mix_update_count;
    ctx->ppc->r[3] = updated;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

// ============================================================================
// chorus.o / delay.o / reverb_std.o / reverb_hi.o
// ============================================================================
inline int32_t axfx_init_common(
    void* user_ctx,
    std::unordered_map<uint32_t, AxfxInstanceState>& table) {
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t obj_va = ctx->ppc->r[3];
    if (obj_va == 0u) {
        ctx->ppc->r[3] = 0u;
        finish_ppc_call(*ctx->ppc);
        return 0;
    }
    auto& inst = table[obj_va];
    inst.obj_va = obj_va;
    inst.initialized = true;
    inst.param0 = ctx->mem->read_u32(obj_va + 0x00u);
    inst.param1 = ctx->mem->read_u32(obj_va + 0x04u);
    inst.param2 = ctx->mem->read_u32(obj_va + 0x08u);
    ctx->mem->write_u32(obj_va + 0x20u, 1u); // active flag in Big-Endian
    ctx->ppc->r[3] = 1u;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

inline int32_t axfx_settings_common(
    void* user_ctx,
    std::unordered_map<uint32_t, AxfxInstanceState>& table) {
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t obj_va = ctx->ppc->r[3];
    if (obj_va != 0u) {
        auto& inst = table[obj_va];
        inst.obj_va = obj_va;
        inst.param0 = ctx->mem->read_u32(obj_va + 0x00u);
        inst.param1 = ctx->mem->read_u32(obj_va + 0x04u);
        inst.param2 = ctx->mem->read_u32(obj_va + 0x08u);
        ++inst.settings_updates;
        ctx->ppc->r[3] = 1u;
    } else {
        ctx->ppc->r[3] = 0u;
    }
    finish_ppc_call(*ctx->ppc);
    return 0;
}

inline int32_t axfx_shutdown_common(
    void* user_ctx,
    std::unordered_map<uint32_t, AxfxInstanceState>& table) {
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t obj_va = ctx->ppc->r[3];
    if (obj_va != 0u) {
        ctx->mem->write_u32(obj_va + 0x20u, 0u);
        table.erase(obj_va);
    }
    ctx->ppc->r[3] = 0u;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

inline int32_t axfx_callback_common(
    void* user_ctx,
    std::unordered_map<uint32_t, AxfxInstanceState>& table) {
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t data_va = ctx->ppc->r[3];
    const uint32_t obj_va = ctx->ppc->r[4];
    auto& inst = table[obj_va];
    inst.obj_va = obj_va;
    ++inst.callback_count;
    // Attenuate first stereo sample pair slightly in Big-Endian if data_va is valid
    if (data_va != 0u && ctx->mem->is_valid_range(data_va, 8u)) {
        const int32_t s0 = ctx->mem->read_s32(data_va + 0x00u);
        const int32_t s1 = ctx->mem->read_s32(data_va + 0x04u);
        ctx->mem->write_u32(data_va + 0x00u, static_cast<uint32_t>((s0 * 3) / 4));
        ctx->mem->write_u32(data_va + 0x04u, static_cast<uint32_t>((s1 * 3) / 4));
    }
    ctx->ppc->r[3] = inst.callback_count;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_AXFXChorusInit(void* u, uint32_t, uint32_t)     { auto* c = unwrap_ctx(u); return c ? axfx_init_common(u, c->state.chorus_instances) : -1; }
int32_t lift_AXFXChorusShutdown(void* u, uint32_t, uint32_t) { auto* c = unwrap_ctx(u); return c ? axfx_shutdown_common(u, c->state.chorus_instances) : -1; }
int32_t lift_AXFXChorusSettings(void* u, uint32_t, uint32_t) { auto* c = unwrap_ctx(u); return c ? axfx_settings_common(u, c->state.chorus_instances) : -1; }
int32_t lift_AXFXChorusCallback(void* u, uint32_t, uint32_t) { auto* c = unwrap_ctx(u); return c ? axfx_callback_common(u, c->state.chorus_instances) : -1; }

int32_t lift_AXFXDelayInit(void* u, uint32_t, uint32_t)      { auto* c = unwrap_ctx(u); return c ? axfx_init_common(u, c->state.delay_instances) : -1; }
int32_t lift_AXFXDelayShutdown(void* u, uint32_t, uint32_t)  { auto* c = unwrap_ctx(u); return c ? axfx_shutdown_common(u, c->state.delay_instances) : -1; }
int32_t lift_AXFXDelaySettings(void* u, uint32_t, uint32_t)  { auto* c = unwrap_ctx(u); return c ? axfx_settings_common(u, c->state.delay_instances) : -1; }
int32_t lift_AXFXDelayCallback(void* u, uint32_t, uint32_t)  { auto* c = unwrap_ctx(u); return c ? axfx_callback_common(u, c->state.delay_instances) : -1; }

int32_t lift_ReverbSTDCreate(void* u, uint32_t, uint32_t)        { auto* c = unwrap_ctx(u); return c ? axfx_init_common(u, c->state.reverb_std_instances) : -1; }
int32_t lift_ReverbSTDModify(void* u, uint32_t, uint32_t)        { auto* c = unwrap_ctx(u); return c ? axfx_settings_common(u, c->state.reverb_std_instances) : -1; }
int32_t lift_ReverbSTDFree(void* u, uint32_t, uint32_t)          { auto* c = unwrap_ctx(u); return c ? axfx_shutdown_common(u, c->state.reverb_std_instances) : -1; }
int32_t lift_AXFXReverbStdInit(void* u, uint32_t, uint32_t)      { auto* c = unwrap_ctx(u); return c ? axfx_init_common(u, c->state.reverb_std_instances) : -1; }
int32_t lift_AXFXReverbStdSettings(void* u, uint32_t, uint32_t)  { auto* c = unwrap_ctx(u); return c ? axfx_settings_common(u, c->state.reverb_std_instances) : -1; }
int32_t lift_AXFXReverbStdCallback(void* u, uint32_t, uint32_t)  { auto* c = unwrap_ctx(u); return c ? axfx_callback_common(u, c->state.reverb_std_instances) : -1; }

int32_t lift_ReverbHICreate(void* u, uint32_t, uint32_t)         { auto* c = unwrap_ctx(u); return c ? axfx_init_common(u, c->state.reverb_hi_instances) : -1; }
int32_t lift_ReverbHIModify(void* u, uint32_t, uint32_t)         { auto* c = unwrap_ctx(u); return c ? axfx_settings_common(u, c->state.reverb_hi_instances) : -1; }
int32_t lift_ReverbHIFree(void* u, uint32_t, uint32_t)           { auto* c = unwrap_ctx(u); return c ? axfx_shutdown_common(u, c->state.reverb_hi_instances) : -1; }
int32_t lift_AXFXReverbHiInit(void* u, uint32_t, uint32_t)       { auto* c = unwrap_ctx(u); return c ? axfx_init_common(u, c->state.reverb_hi_instances) : -1; }
int32_t lift_AXFXReverbHiSettings(void* u, uint32_t, uint32_t)   { auto* c = unwrap_ctx(u); return c ? axfx_settings_common(u, c->state.reverb_hi_instances) : -1; }
int32_t lift_AXFXReverbHiCallback(void* u, uint32_t, uint32_t)   { auto* c = unwrap_ctx(u); return c ? axfx_callback_common(u, c->state.reverb_hi_instances) : -1; }

struct HookBinding {
    uint32_t ppc_va;
    std::string_view unit_name;
    std::string_view symbol_name;
    LiftedDispatchFn fn;
};

constexpr std::array<HookBinding, 53u> kAllBindings = {{
    // ar.o (5)
    {kArRegisterDmaCallbackVa,  "ar.o",         "ARRegisterDMACallback",        &lift_ARRegisterDMACallback},
    {kArStartDmaVa,             "ar.o",         "ARStartDMA",                   &lift_ARStartDMA},
    {kArInitVa,                 "ar.o",         "ARInit",                       &lift_ARInit},
    {kArHandlerVa,              "ar.o",         "__ARHandler",                  &lift_ARHandler},
    {kArChecksizeVa,            "ar.o",         "__ARChecksize",                &lift_ARChecksize},
    // arq.o (4)
    {kArqIsrVa,                 "arq.o",        "__ARQInterruptServiceRoutine", &lift_ARQInterruptServiceRoutine},
    {kArqInitVa,                "arq.o",        "ARQInit",                      &lift_ARQInit},
    {kArqPostRequestVa,         "arq.o",        "ARQPostRequest",               &lift_ARQPostRequest},
    {kArqFlushQueueVa,          "arq.o",        "ARQFlushQueue",                &lift_ARQFlushQueue},
    // dsp.o (8)
    {kDspCheckMailToDspVa,      "dsp.o",        "DSPCheckMailToDSP",            &lift_DSPCheckMailToDSP},
    {kDspCheckMailFromDspVa,    "dsp.o",        "DSPCheckMailFromDSP",          &lift_DSPCheckMailFromDSP},
    {kDspReadMailFromDspVa,     "dsp.o",        "DSPReadMailFromDSP",           &lift_DSPReadMailFromDSP},
    {kDspSendMailToDspVa,       "dsp.o",        "DSPSendMailToDSP",             &lift_DSPSendMailToDSP},
    {kDspInitVa,                "dsp.o",        "DSPInit",                      &lift_DSPInit},
    {kDspCheckInitVa,           "dsp.o",        "DSPCheckInit",                 &lift_DSPCheckInit},
    {kDspAddTaskVa,             "dsp.o",        "DSPAddTask",                   &lift_DSPAddTask},
    {kDspAssertTaskVa,          "dsp.o",        "DSPAssertTask",                &lift_DSPAssertTask},
    // dsp_task.o (4)
    {kDspHandlerVa,             "dsp_task.o",   "__DSPHandler",                 &lift_DSPHandler},
    {kDspExecTaskVa,            "dsp_task.o",   "__DSP_exec_task",              &lift_DSPExecTask},
    {kDspBootTaskVa,            "dsp_task.o",   "__DSP_boot_task",              &lift_DSPBootTask},
    {kDspInsertTaskVa,          "dsp_task.o",   "__DSP_insert_task",            &lift_DSPInsertTask},
    // mix.o (12)
    {kMixSetPanInternalVa,      "mix.o",        "__MIXSetPan",                  &lift_MIXSetPanInternal},
    {kMixInitVa,                "mix.o",        "MIXInit",                      &lift_MIXInit},
    {kMixGetSoundModeVa,        "mix.o",        "MIXGetSoundMode",              &lift_MIXGetSoundMode},
    {kMixInitChannelVa,         "mix.o",        "MIXInitChannel",               &lift_MIXInitChannel},
    {kMixReleaseChannelVa,      "mix.o",        "MIXReleaseChannel",            &lift_MIXReleaseChannel},
    {kMixSetInputVa,            "mix.o",        "MIXSetInput",                  &lift_MIXSetInput},
    {kMixSetAuxAVa,             "mix.o",        "MIXSetAuxA",                   &lift_MIXSetAuxA},
    {kMixSetAuxBVa,             "mix.o",        "MIXSetAuxB",                   &lift_MIXSetAuxB},
    {kMixSetPanVa,              "mix.o",        "MIXSetPan",                    &lift_MIXSetPan},
    {kMixSetSPanVa,             "mix.o",        "MIXSetSPan",                   &lift_MIXSetSPan},
    {kMixSetFaderVa,            "mix.o",        "MIXSetFader",                  &lift_MIXSetFader},
    {kMixUpdateSettingsVa,      "mix.o",        "MIXUpdateSettings",            &lift_MIXUpdateSettings},
    // chorus.o (4)
    {kAxfxChorusInitVa,         "chorus.o",     "AXFXChorusInit",               &lift_AXFXChorusInit},
    {kAxfxChorusShutdownVa,     "chorus.o",     "AXFXChorusShutdown",           &lift_AXFXChorusShutdown},
    {kAxfxChorusSettingsVa,     "chorus.o",     "AXFXChorusSettings",           &lift_AXFXChorusSettings},
    {kAxfxChorusCallbackVa,     "chorus.o",     "AXFXChorusCallback",           &lift_AXFXChorusCallback},
    // delay.o (4)
    {kAxfxDelayCallbackVa,      "delay.o",      "AXFXDelayCallback",            &lift_AXFXDelayCallback},
    {kAxfxDelaySettingsVa,      "delay.o",      "AXFXDelaySettings",            &lift_AXFXDelaySettings},
    {kAxfxDelayInitVa,          "delay.o",      "AXFXDelayInit",                &lift_AXFXDelayInit},
    {kAxfxDelayShutdownVa,      "delay.o",      "AXFXDelayShutdown",            &lift_AXFXDelayShutdown},
    // reverb_std.o (6)
    {kReverbStdCreateVa,        "reverb_std.o", "ReverbSTDCreate",              &lift_ReverbSTDCreate},
    {kReverbStdModifyVa,        "reverb_std.o", "ReverbSTDModify",              &lift_ReverbSTDModify},
    {kReverbStdFreeVa,          "reverb_std.o", "ReverbSTDFree",                &lift_ReverbSTDFree},
    {kAxfxReverbStdInitVa,      "reverb_std.o", "AXFXReverbStdInit",            &lift_AXFXReverbStdInit},
    {kAxfxReverbStdSettingsVa,  "reverb_std.o", "AXFXReverbStdSettings",        &lift_AXFXReverbStdSettings},
    {kAxfxReverbStdCallbackVa,  "reverb_std.o", "AXFXReverbStdCallback",        &lift_AXFXReverbStdCallback},
    // reverb_hi.o (6)
    {kReverbHiCreateVa,         "reverb_hi.o",  "ReverbHICreate",               &lift_ReverbHICreate},
    {kReverbHiModifyVa,         "reverb_hi.o",  "ReverbHIModify",               &lift_ReverbHIModify},
    {kReverbHiFreeVa,           "reverb_hi.o",  "ReverbHIFree",                 &lift_ReverbHIFree},
    {kAxfxReverbHiInitVa,       "reverb_hi.o",  "AXFXReverbHiInit",             &lift_AXFXReverbHiInit},
    {kAxfxReverbHiSettingsVa,   "reverb_hi.o",  "AXFXReverbHiSettings",         &lift_AXFXReverbHiSettings},
    {kAxfxReverbHiCallbackVa,   "reverb_hi.o",  "AXFXReverbHiCallback",         &lift_AXFXReverbHiCallback},
}};

constexpr std::array<DspMixReverbVerifiedEntry, 53u> kVerifiedEntries = []() constexpr {
    std::array<DspMixReverbVerifiedEntry, 53u> arr{};
    for (size_t i = 0u; i < kAllBindings.size(); ++i) {
        arr[i] = DspMixReverbVerifiedEntry{kAllBindings[i].ppc_va, kAllBindings[i].unit_name, kAllBindings[i].symbol_name};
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

std::span<const DspMixReverbVerifiedEntry> dsp_mix_reverb_verified_entries() noexcept {
    return kVerifiedEntries;
}

size_t register_dsp_mix_reverb_known_entries(DecompDispatchRegistry& reg) {
    size_t count = 0u;
    for (const auto& e : kVerifiedEntries) {
        if (reg.register_known_entry_point(e.ppc_va, e.symbol_name)) {
            ++count;
        }
    }
    return count;
}

size_t register_ar_hooks(DecompDispatchRegistry& reg, bool allow_override)         { return register_unit(reg, "ar.o", allow_override); }
size_t register_arq_hooks(DecompDispatchRegistry& reg, bool allow_override)        { return register_unit(reg, "arq.o", allow_override); }
size_t register_dsp_hooks(DecompDispatchRegistry& reg, bool allow_override)        { return register_unit(reg, "dsp.o", allow_override); }
size_t register_dsp_task_hooks(DecompDispatchRegistry& reg, bool allow_override)   { return register_unit(reg, "dsp_task.o", allow_override); }
size_t register_mix_hooks(DecompDispatchRegistry& reg, bool allow_override)        { return register_unit(reg, "mix.o", allow_override); }
size_t register_chorus_hooks(DecompDispatchRegistry& reg, bool allow_override)     { return register_unit(reg, "chorus.o", allow_override); }
size_t register_delay_hooks(DecompDispatchRegistry& reg, bool allow_override)      { return register_unit(reg, "delay.o", allow_override); }
size_t register_reverb_std_hooks(DecompDispatchRegistry& reg, bool allow_override) { return register_unit(reg, "reverb_std.o", allow_override); }
size_t register_reverb_hi_hooks(DecompDispatchRegistry& reg, bool allow_override)  { return register_unit(reg, "reverb_hi.o", allow_override); }

size_t register_dsp_mix_reverb_hooks(DecompDispatchRegistry& reg, bool allow_override) {
    size_t total = 0u;
    total += register_ar_hooks(reg, allow_override);
    total += register_arq_hooks(reg, allow_override);
    total += register_dsp_hooks(reg, allow_override);
    total += register_dsp_task_hooks(reg, allow_override);
    total += register_mix_hooks(reg, allow_override);
    total += register_chorus_hooks(reg, allow_override);
    total += register_delay_hooks(reg, allow_override);
    total += register_reverb_std_hooks(reg, allow_override);
    total += register_reverb_hi_hooks(reg, allow_override);
    return total;
}

} // namespace vj::decompiled

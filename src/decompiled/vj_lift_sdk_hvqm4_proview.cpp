#include "vj_lift_sdk_hvqm4_proview.hpp"

#include <algorithm>

namespace vj::decompiled {

namespace {

using namespace hvqm4_proview_anchors;

inline Hvqm4ProviewLiftContext* unwrap_ctx(void* user_ctx) noexcept {
    auto* ctx = static_cast<Hvqm4ProviewLiftContext*>(user_ctx);
    if (!ctx || !ctx->ppc || !ctx->mem) {
        return nullptr;
    }
    return ctx;
}

inline void finish_ppc_call(vj::runtime::PPCContext& ppc) noexcept {
    ppc.pc = ppc.lr & 0xFFFFFFFCu;
}

inline uint32_t compute_hvqm4_work_size(uint16_t width, uint16_t height) noexcept {
    const uint32_t blocks_x = (static_cast<uint32_t>(width) + 3u) / 4u;
    const uint32_t blocks_y = (static_cast<uint32_t>(height) + 3u) / 4u;
    const uint32_t base_bytes = blocks_x * blocks_y * 16u + 4096u;
    return (base_bytes + 31u) & ~31u;
}

// ============================================================================
// hvqm4dec.o
// ============================================================================
int32_t lift_getByte(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t bs_va = ctx->ppc->r[3];
    uint8_t byte_val = 0u;
    if (bs_va != 0u) {
        const uint32_t ptr = ctx->mem->read_u32(bs_va + Hvqm4BitStreamLayout::kOffPtr);
        if (ptr != 0u) {
            byte_val = ctx->mem->read_u8(ptr);
            ctx->mem->write_u32(bs_va + Hvqm4BitStreamLayout::kOffPtr, ptr + 1u);
            ++ctx->state.bytes_read;
        }
    }
    ctx->ppc->r[3] = byte_val;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_getBit(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t bs_va = ctx->ppc->r[3];
    uint32_t bit = 0u;
    if (bs_va != 0u) {
        uint32_t val = ctx->mem->read_u32(bs_va + Hvqm4BitStreamLayout::kOffValue);
        uint32_t cnt = ctx->mem->read_u32(bs_va + Hvqm4BitStreamLayout::kOffBitCnt);
        if (cnt == 0u) {
            const uint32_t ptr = ctx->mem->read_u32(bs_va + Hvqm4BitStreamLayout::kOffPtr);
            val = ctx->mem->read_u32(ptr);
            ctx->mem->write_u32(bs_va + Hvqm4BitStreamLayout::kOffPtr, ptr + 4u);
            cnt = 32u;
        }
        bit = (val >> 31u) & 1u;
        val <<= 1u;
        --cnt;
        ctx->mem->write_u32(bs_va + Hvqm4BitStreamLayout::kOffValue, val);
        ctx->mem->write_u32(bs_va + Hvqm4BitStreamLayout::kOffBitCnt, cnt);
        ++ctx->state.bits_read;
    }
    ctx->ppc->r[3] = bit;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_block_op(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ++ctx->state.block_ops;
    ctx->ppc->r[3] = ctx->state.block_ops;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_MakeNestMinMax(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t src_va = ctx->ppc->r[3];
    const uint32_t dst_min_va = ctx->ppc->r[4];
    const uint32_t dst_max_va = ctx->ppc->r[5];
    uint8_t lo = 255u;
    uint8_t hi = 0u;
    if (src_va != 0u) {
        for (uint32_t i = 0u; i < 16u; ++i) {
            const uint8_t s = ctx->mem->read_u8(src_va + i);
            lo = std::min<uint8_t>(lo, s);
            hi = std::max<uint8_t>(hi, s);
        }
        if (dst_min_va != 0u) ctx->mem->write_u8(dst_min_va, lo);
        if (dst_max_va != 0u) ctx->mem->write_u8(dst_max_va, hi);
    }
    ++ctx->state.block_ops;
    ctx->ppc->r[3] = static_cast<uint32_t>(hi - lo);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

template <uint32_t Mode>
int32_t lift_MotionComp(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    // Clean-room 4x4 block copy / bilinear half-pel blend in Big-Endian MEM1
    const uint32_t dst_va = ctx->ppc->r[3];
    const uint32_t src_va = ctx->ppc->r[4];
    const uint32_t stride = (ctx->ppc->r[5] != 0u) ? ctx->ppc->r[5] : 4u;
    if (dst_va != 0u && src_va != 0u) {
        for (uint32_t y = 0u; y < 4u; ++y) {
            for (uint32_t x = 0u; x < 4u; ++x) {
                const uint32_t s00 = ctx->mem->read_u8(src_va + y * stride + x);
                uint32_t out = s00;
                if constexpr (Mode == 1u) {
                    const uint32_t s10 = ctx->mem->read_u8(src_va + y * stride + x + 1u);
                    out = (s00 + s10 + 1u) >> 1u;
                } else if constexpr (Mode == 2u) {
                    const uint32_t s01 = ctx->mem->read_u8(src_va + (y + 1u) * stride + x);
                    out = (s00 + s01 + 1u) >> 1u;
                } else if constexpr (Mode == 3u) {
                    const uint32_t s10 = ctx->mem->read_u8(src_va + y * stride + x + 1u);
                    const uint32_t s01 = ctx->mem->read_u8(src_va + (y + 1u) * stride + x);
                    const uint32_t s11 = ctx->mem->read_u8(src_va + (y + 1u) * stride + x + 1u);
                    out = (s00 + s10 + s01 + s11 + 2u) >> 2u;
                }
                ctx->mem->write_u8(dst_va + y * stride + x, static_cast<uint8_t>(out & 0xFFu));
            }
        }
    }
    ++ctx->state.motion_comp_ops;
    ctx->ppc->r[3] = ctx->state.motion_comp_ops;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_HVQM4InitSeqObj(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    // HVQM4InitSeqObj(HVQM4SeqObj* obj, HVQM4VideoInfo* info)
    const uint32_t obj_va = ctx->ppc->r[3];
    const uint32_t info_va = ctx->ppc->r[4];
    uint16_t w = 320u;
    uint16_t h = 240u;
    uint8_t hs = 1u;
    uint8_t vs = 1u;
    if (info_va != 0u) {
        w = ctx->mem->read_u16(info_va + 0x00u);
        h = ctx->mem->read_u16(info_va + 0x02u);
        hs = ctx->mem->read_u8(info_va + 0x04u);
        vs = ctx->mem->read_u8(info_va + 0x05u);
    }
    ctx->state.seq_width = w;
    ctx->state.seq_height = h;
    ctx->state.h_samp_shift = hs;
    ctx->state.v_samp_shift = vs;
    if (obj_va != 0u) {
        ctx->mem->write_u16(obj_va + Hvqm4SeqObjLayout::kOffWidth, w);
        ctx->mem->write_u16(obj_va + Hvqm4SeqObjLayout::kOffHeight, h);
        ctx->mem->write_u8(obj_va + Hvqm4SeqObjLayout::kOffHShift, hs);
        ctx->mem->write_u8(obj_va + Hvqm4SeqObjLayout::kOffVShift, vs);
        ctx->mem->write_u32(obj_va + Hvqm4SeqObjLayout::kOffFrameCnt, 0u);
    }
    ctx->ppc->r[3] = 0u;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_HVQM4BuffSize(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t obj_va = ctx->ppc->r[3];
    uint16_t w = ctx->state.seq_width;
    uint16_t h = ctx->state.seq_height;
    if (obj_va != 0u) {
        const uint16_t mem_w = ctx->mem->read_u16(obj_va + Hvqm4SeqObjLayout::kOffWidth);
        const uint16_t mem_h = ctx->mem->read_u16(obj_va + Hvqm4SeqObjLayout::kOffHeight);
        if (mem_w != 0u && mem_h != 0u) {
            w = mem_w;
            h = mem_h;
        }
    }
    ctx->ppc->r[3] = compute_hvqm4_work_size(w, h);
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_HVQM4DecodeIpic(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t obj_va = ctx->ppc->r[3];
    const uint32_t dst_va = ctx->ppc->r[5];
    ++ctx->state.ipic_decoded;
    if (obj_va != 0u) {
        const uint32_t cnt = ctx->mem->read_u32(obj_va + Hvqm4SeqObjLayout::kOffFrameCnt);
        ctx->mem->write_u32(obj_va + Hvqm4SeqObjLayout::kOffFrameCnt, cnt + 1u);
    }
    if (dst_va != 0u) {
        ctx->mem->write_u32(dst_va, 0x49504943u); // 'IPIC' marker in Big-Endian
    }
    ctx->ppc->r[3] = ctx->state.ipic_decoded;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_HVQM4DecodePpic(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t obj_va = ctx->ppc->r[3];
    const uint32_t dst_va = ctx->ppc->r[5];
    ++ctx->state.ppic_decoded;
    if (obj_va != 0u) {
        const uint32_t cnt = ctx->mem->read_u32(obj_va + Hvqm4SeqObjLayout::kOffFrameCnt);
        ctx->mem->write_u32(obj_va + Hvqm4SeqObjLayout::kOffFrameCnt, cnt + 1u);
    }
    if (dst_va != 0u) {
        ctx->mem->write_u32(dst_va, 0x50504943u); // 'PPIC' marker in Big-Endian
    }
    ctx->ppc->r[3] = ctx->state.ppic_decoded;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

int32_t lift_HVQM4DecodeBpic(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    const uint32_t obj_va = ctx->ppc->r[3];
    const uint32_t dst_va = ctx->ppc->r[5];
    ++ctx->state.bpic_decoded;
    if (obj_va != 0u) {
        const uint32_t cnt = ctx->mem->read_u32(obj_va + Hvqm4SeqObjLayout::kOffFrameCnt);
        ctx->mem->write_u32(obj_va + Hvqm4SeqObjLayout::kOffFrameCnt, cnt + 1u);
    }
    if (dst_va != 0u) {
        ctx->mem->write_u32(dst_va, 0x42504943u); // 'BPIC' marker in Big-Endian
    }
    ctx->ppc->r[3] = ctx->state.bpic_decoded;
    finish_ppc_call(*ctx->ppc);
    return 0;
}

// ============================================================================
// proview.o (10 verified debug-stub hooks)
// ============================================================================
template <size_t Index>
int32_t lift_ProviewHook(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    (void)arg0; (void)arg1;
    auto* ctx = unwrap_ctx(user_ctx);
    if (!ctx) return -1;
    ctx->state.proview_attached = true;
    ++ctx->state.proview_hook_hits[Index];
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

constexpr std::array<HookBinding, 35u> kAllBindings = {{
    // hvqm4dec.o (25)
    {kHvqmGetByteVa,          "hvqm4dec.o", "getByte",           &lift_getByte},
    {kHvqmGetBitVa,           "hvqm4dec.o", "getBit",            &lift_getBit},
    {kHvqmIpicBasisNumDecVa,  "hvqm4dec.o", "Ipic_BasisNumDec",  &lift_block_op},
    {kHvqmIpicDcvDecVa,       "hvqm4dec.o", "IpicDcvDec",        &lift_block_op},
    {kHvqmMakeNestVa,         "hvqm4dec.o", "MakeNest",          &lift_block_op},
    {kHvqmMakeNestMinMaxVa,   "hvqm4dec.o", "MakeNestMinMax",    &lift_MakeNestMinMax},
    {kHvqmWeightImBlockVa,    "hvqm4dec.o", "WeightImBlock",     &lift_block_op},
    {kHvqmGetAotBasisVa,      "hvqm4dec.o", "GetAotBasis",       &lift_block_op},
    {kHvqmIpicBlockDecVa,     "hvqm4dec.o", "IpicBlockDec",      &lift_block_op},
    {kHvqmIpicLineDecVa,      "hvqm4dec.o", "IpicLineDec",       &lift_block_op},
    {kHvqmIpicPlaneDecVa,     "hvqm4dec.o", "IpicPlaneDec",      &lift_block_op},
    {kHvqmMotionComp00Va,     "hvqm4dec.o", "_MotionComp_00",    &lift_MotionComp<0u>},
    {kHvqmMotionComp10Va,     "hvqm4dec.o", "_MotionComp_10",    &lift_MotionComp<1u>},
    {kHvqmMotionComp01Va,     "hvqm4dec.o", "_MotionComp_01",    &lift_MotionComp<2u>},
    {kHvqmMotionComp11Va,     "hvqm4dec.o", "_MotionComp_11",    &lift_MotionComp<3u>},
    {kHvqmDecodePbCcVa,       "hvqm4dec.o", "decode_PB_cc",      &lift_block_op},
    {kHvqmGetMcAotBasisVa,    "hvqm4dec.o", "GetMCAotBasis",     &lift_block_op},
    {kHvqmMcBlockDecMcNestVa, "hvqm4dec.o", "MCBlockDecMCNest",  &lift_block_op},
    {kHvqmMcBlockDecDcNestVa, "hvqm4dec.o", "MCBlockDecDCNest",  &lift_block_op},
    {kHvqmSpreadPbDescMapVa,  "hvqm4dec.o", "spread_PB_descMap", &lift_block_op},
    {kHvqmInitSeqObjVa,       "hvqm4dec.o", "HVQM4InitSeqObj",   &lift_HVQM4InitSeqObj},
    {kHvqmBuffSizeVa,         "hvqm4dec.o", "HVQM4BuffSize",     &lift_HVQM4BuffSize},
    {kHvqmDecodeIpicVa,       "hvqm4dec.o", "HVQM4DecodeIpic",   &lift_HVQM4DecodeIpic},
    {kHvqmDecodePpicVa,       "hvqm4dec.o", "HVQM4DecodePpic",   &lift_HVQM4DecodePpic},
    {kHvqmDecodeBpicVa,       "hvqm4dec.o", "HVQM4DecodeBpic",   &lift_HVQM4DecodeBpic},
    // proview.o (10)
    {kProviewHook00Va,        "proview.o",  "proview_hook_00",   &lift_ProviewHook<0u>},
    {kProviewHook01Va,        "proview.o",  "proview_hook_01",   &lift_ProviewHook<1u>},
    {kProviewHook02Va,        "proview.o",  "proview_hook_02",   &lift_ProviewHook<2u>},
    {kProviewHook03Va,        "proview.o",  "proview_hook_03",   &lift_ProviewHook<3u>},
    {kProviewHook04Va,        "proview.o",  "proview_hook_04",   &lift_ProviewHook<4u>},
    {kProviewHook05Va,        "proview.o",  "proview_hook_05",   &lift_ProviewHook<5u>},
    {kProviewHook06Va,        "proview.o",  "proview_hook_06",   &lift_ProviewHook<6u>},
    {kProviewHook07Va,        "proview.o",  "proview_hook_07",   &lift_ProviewHook<7u>},
    {kProviewHook08Va,        "proview.o",  "proview_hook_08",   &lift_ProviewHook<8u>},
    {kProviewHook09Va,        "proview.o",  "proview_hook_09",   &lift_ProviewHook<9u>},
}};

constexpr std::array<Hvqm4ProviewVerifiedEntry, 35u> kVerifiedEntries = []() constexpr {
    std::array<Hvqm4ProviewVerifiedEntry, 35u> arr{};
    for (size_t i = 0u; i < kAllBindings.size(); ++i) {
        arr[i] = Hvqm4ProviewVerifiedEntry{kAllBindings[i].ppc_va, kAllBindings[i].unit_name, kAllBindings[i].symbol_name};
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

std::span<const Hvqm4ProviewVerifiedEntry> hvqm4_proview_verified_entries() noexcept {
    return kVerifiedEntries;
}

size_t register_hvqm4_proview_known_entries(DecompDispatchRegistry& reg) {
    size_t count = 0u;
    for (const auto& e : kVerifiedEntries) {
        if (reg.register_known_entry_point(e.ppc_va, e.symbol_name)) {
            ++count;
        }
    }
    return count;
}

size_t register_hvqm4dec_hooks(DecompDispatchRegistry& reg, bool allow_override) {
    return register_unit(reg, "hvqm4dec.o", allow_override);
}

size_t register_proview_hooks(DecompDispatchRegistry& reg, bool allow_override) {
    return register_unit(reg, "proview.o", allow_override);
}

size_t register_hvqm4_proview_hooks(DecompDispatchRegistry& reg, bool allow_override) {
    return register_hvqm4dec_hooks(reg, allow_override) + register_proview_hooks(reg, allow_override);
}

} // namespace vj::decompiled

#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Lifted Dolphin SDK Flipper GX Core
// Covers verified GVFJ08 Rev 0 units:
//   GXInit.o / GXFifo.o / GXMisc.o / GXPerf.o / GXStubs.o / GXFrameBuf.o
// Every 0x80xxxxxx entry-point address matches re_data/vj_text_symbols.json
// and re_data/vj_sdk_matches.json verbatim. Zero fabricated addresses.
// ============================================================================

#include "vj_decomp_dispatch_registry.hpp"
#include "runtime/vj_ppc_runtime.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace vj::decompiled {

struct GxCoreVerifiedEntry {
    uint32_t ppc_va = 0u;
    std::string_view unit_name{};
    std::string_view symbol_name{};
};

namespace gx_core_anchors {

// GXInit.o (3)
inline constexpr uint32_t kGxShutdownVa                 = 0x801E684Cu;
inline constexpr uint32_t kGxInitVa                     = 0x801E69DCu;
inline constexpr uint32_t kGxInitGxVa                   = 0x801E726Cu;

// GXFifo.o (17)
inline constexpr uint32_t kGxCpInterruptHandlerVa       = 0x801E7B30u;
inline constexpr uint32_t kGxInitFifoBaseVa             = 0x801E7C64u;
inline constexpr uint32_t kGxInitFifoPtrsVa             = 0x801E7CD0u;
inline constexpr uint32_t kGxInitFifoLimitsVa           = 0x801E7D40u;
inline constexpr uint32_t kGxSetCpuFifoVa               = 0x801E7D4Cu;
inline constexpr uint32_t kGxSetGpFifoVa                = 0x801E7E5Cu;
inline constexpr uint32_t kGxSetBreakPtCallbackVa       = 0x801E7FD4u;
inline constexpr uint32_t kGxFifoInitVa                 = 0x801E8018u;
inline constexpr uint32_t kGxFifoReadEnableVa           = 0x801E8064u;
inline constexpr uint32_t kGxFifoReadDisableVa          = 0x801E8088u;
inline constexpr uint32_t kGxFifoLinkVa                 = 0x801E80A8u;
inline constexpr uint32_t kGxWriteFifoIntEnableVa       = 0x801E80E4u;
inline constexpr uint32_t kGxWriteFifoIntResetVa        = 0x801E8120u;
inline constexpr uint32_t kGxCleanGpFifoVa              = 0x801E815Cu;
inline constexpr uint32_t kGxSetCurrentGxThreadVa       = 0x801E825Cu;
inline constexpr uint32_t kGxGetCpuFifoVa               = 0x801E82A8u;
inline constexpr uint32_t kGxGetGpFifoVa                = 0x801E82B0u;

// GXMisc.o (19)
inline constexpr uint32_t kGxSetMiscVa                  = 0x801E9BD0u;
inline constexpr uint32_t kGxFlushVa                    = 0x801E9C64u;
inline constexpr uint32_t kGxAbortVa                    = 0x801E9CC0u;
inline constexpr uint32_t kGxAbortFrameVa               = 0x801E9E2Cu;
inline constexpr uint32_t kGxDrawDoneVa                 = 0x801E9F9Cu;
inline constexpr uint32_t kGxPixModeSyncVa              = 0x801EA01Cu;
inline constexpr uint32_t kGxPokeAlphaModeVa            = 0x801EA040u;
inline constexpr uint32_t kGxPokeAlphaReadVa            = 0x801EA054u;
inline constexpr uint32_t kGxPokeAlphaUpdateVa          = 0x801EA068u;
inline constexpr uint32_t kGxPokeBlendModeVa            = 0x801EA084u;
inline constexpr uint32_t kGxPokeColorUpdateVa          = 0x801EA10Cu;
inline constexpr uint32_t kGxPokeDstAlphaVa             = 0x801EA128u;
inline constexpr uint32_t kGxPokeDitherVa               = 0x801EA13Cu;
inline constexpr uint32_t kGxPokeZModeVa                = 0x801EA158u;
inline constexpr uint32_t kGxSetDrawSyncCallbackVa      = 0x801EA180u;
inline constexpr uint32_t kGxTokenInterruptHandlerVa    = 0x801EA1C4u;
inline constexpr uint32_t kGxSetDrawDoneCallbackVa      = 0x801EA24Cu;
inline constexpr uint32_t kGxFinishInterruptHandlerVa   = 0x801EA290u;
inline constexpr uint32_t kGxPeInitVa                   = 0x801EA314u;

// GXPerf.o (1)
inline constexpr uint32_t kGxClearGpMetricVa            = 0x801EEB7Cu;

// GXStubs.o (1)
inline constexpr uint32_t kGxSetRangeVa                 = 0x801EEB8Cu;

// GXFrameBuf.o (13)
inline constexpr uint32_t kGxSetDispCopySrcVa           = 0x801EA744u;
inline constexpr uint32_t kGxSetTexCopySrcVa            = 0x801EA7D4u;
inline constexpr uint32_t kGxSetDispCopyDstVa           = 0x801EA864u;
inline constexpr uint32_t kGxSetTexCopyDstVa            = 0x801EA8A0u;
inline constexpr uint32_t kGxSetDispCopyFrame2FieldVa   = 0x801EA9F4u;
inline constexpr uint32_t kGxSetCopyClampVa             = 0x801EAA1Cu;
inline constexpr uint32_t kGxSetDispCopyYScaleVa        = 0x801EAA84u;
inline constexpr uint32_t kGxSetCopyClearVa             = 0x801EAB4Cu;
inline constexpr uint32_t kGxSetCopyFilterVa            = 0x801EABB4u;
inline constexpr uint32_t kGxSetDispCopyGammaVa         = 0x801EADDCu;
inline constexpr uint32_t kGxCopyDispVa                 = 0x801EADF8u;
inline constexpr uint32_t kGxCopyTexVa                  = 0x801EAF54u;
inline constexpr uint32_t kGxClearBoundingBoxVa         = 0x801EB0D0u;

} // namespace gx_core_anchors

// Big-Endian GXFifoObj layout in guest MEM1 (32 bytes core header)
struct GxFifoObjLayout {
    static constexpr uint32_t kOffBase      = 0x00u;
    static constexpr uint32_t kOffTop       = 0x04u;
    static constexpr uint32_t kOffSize      = 0x08u;
    static constexpr uint32_t kOffHiWater   = 0x0Cu;
    static constexpr uint32_t kOffLoWater   = 0x10u;
    static constexpr uint32_t kOffReadPtr   = 0x14u;
    static constexpr uint32_t kOffWritePtr  = 0x18u;
    static constexpr uint32_t kOffCount     = 0x1Cu;
};

struct GxCoreState {
    // Init & FIFO
    bool     gx_initialized = false;
    bool     fifo_initialized = false;
    bool     pe_initialized = false;
    bool     fifo_read_enabled = false;
    bool     fifo_linked = false;
    bool     fifo_hi_int_enabled = false;
    bool     fifo_lo_int_enabled = false;
    uint32_t cpu_fifo_va = 0u;
    uint32_t gp_fifo_va = 0u;
    uint32_t current_gx_thread_va = 0u;
    uint32_t break_pt_cb_va = 0u;
    uint32_t cp_irq_count = 0u;
    uint32_t clean_gp_fifo_count = 0u;

    // Misc / PE / Sync
    uint32_t misc_token = 0u;
    uint32_t misc_value = 0u;
    uint32_t flush_count = 0u;
    uint32_t abort_count = 0u;
    uint32_t draw_done_count = 0u;
    uint32_t pix_mode_sync_count = 0u;
    uint32_t draw_sync_cb_va = 0u;
    uint32_t draw_done_cb_va = 0u;
    uint32_t token_irq_count = 0u;
    uint32_t finish_irq_count = 0u;

    uint32_t poke_alpha_func = 0u;
    uint8_t  poke_alpha_ref = 0u;
    uint32_t poke_alpha_read = 0u;
    bool     poke_alpha_update = false;
    bool     poke_color_update = true;
    uint32_t poke_blend_type = 0u;
    uint32_t poke_blend_src = 0u;
    uint32_t poke_blend_dst = 0u;
    uint32_t poke_blend_op = 0u;
    bool     poke_dst_alpha_enable = false;
    uint8_t  poke_dst_alpha_val = 0u;
    bool     poke_dither_enable = false;
    bool     poke_z_compare = false;
    uint32_t poke_z_func = 0u;
    bool     poke_z_update = false;

    // Perf & Stubs
    uint32_t gp_metric_clear_count = 0u;
    float    range_near = 0.0f;
    float    range_far = 1.0f;

    // FrameBuf
    uint16_t disp_copy_left = 0u;
    uint16_t disp_copy_top = 0u;
    uint16_t disp_copy_wd = 640u;
    uint16_t disp_copy_ht = 480u;
    uint16_t disp_copy_dst_wd = 640u;
    uint16_t disp_copy_dst_ht = 480u;
    uint32_t disp_copy_f2f_mode = 0u;
    uint32_t copy_clamp = 3u;
    float    disp_copy_yscale = 1.0f;
    uint32_t copy_clear_rgba = 0x000000FFu;
    uint32_t copy_clear_z = 0x00FFFFFFu;
    bool     copy_filter_aa = false;
    bool     copy_filter_vf = false;
    uint32_t disp_copy_gamma = 0u;
    uint32_t copy_disp_count = 0u;
    uint32_t last_copy_disp_dst_va = 0u;

    uint16_t tex_copy_left = 0u;
    uint16_t tex_copy_top = 0u;
    uint16_t tex_copy_wd = 0u;
    uint16_t tex_copy_ht = 0u;
    uint16_t tex_copy_dst_wd = 0u;
    uint16_t tex_copy_dst_ht = 0u;
    uint32_t tex_copy_fmt = 0u;
    bool     tex_copy_mipmap = false;
    uint32_t copy_tex_count = 0u;
    uint32_t last_copy_tex_dst_va = 0u;
    uint32_t bbox_clear_count = 0u;
};

struct GxCoreLiftContext {
    vj::runtime::PPCContext* ppc = nullptr;
    vj::runtime::Memory* mem = nullptr;
    GxCoreState state{};
};

[[nodiscard]] std::span<const GxCoreVerifiedEntry> gx_core_verified_entries() noexcept;
[[nodiscard]] size_t register_gx_core_known_entries(DecompDispatchRegistry& reg);

// Per-unit hook registration
[[nodiscard]] size_t register_gxinit_hooks(DecompDispatchRegistry& reg, bool allow_override = false);
[[nodiscard]] size_t register_gxfifo_hooks(DecompDispatchRegistry& reg, bool allow_override = false);
[[nodiscard]] size_t register_gxmisc_hooks(DecompDispatchRegistry& reg, bool allow_override = false);
[[nodiscard]] size_t register_gxperf_hooks(DecompDispatchRegistry& reg, bool allow_override = false);
[[nodiscard]] size_t register_gxstubs_hooks(DecompDispatchRegistry& reg, bool allow_override = false);
[[nodiscard]] size_t register_gxframebuf_hooks(DecompDispatchRegistry& reg, bool allow_override = false);

// Full subsystem registration (all 6 units, 54 verified entry points)
[[nodiscard]] size_t register_gx_core_hooks(DecompDispatchRegistry& reg, bool allow_override = false);

} // namespace vj::decompiled

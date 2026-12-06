#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Lifted Dolphin SDK HVQM4 & ProView
// Covers verified GVFJ08 Rev 0 units:
//   hvqm4dec.o (25 symbols) / proview.o (10 symbols)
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

struct Hvqm4ProviewVerifiedEntry {
    uint32_t ppc_va = 0u;
    std::string_view unit_name{};
    std::string_view symbol_name{};
};

namespace hvqm4_proview_anchors {

// hvqm4dec.o (25)
inline constexpr uint32_t kHvqmGetByteVa           = 0x801EFC5Cu;
inline constexpr uint32_t kHvqmGetBitVa            = 0x801EFCBCu;
inline constexpr uint32_t kHvqmIpicBasisNumDecVa   = 0x801EFD6Cu;
inline constexpr uint32_t kHvqmIpicDcvDecVa        = 0x801F0028u;
inline constexpr uint32_t kHvqmMakeNestVa          = 0x801F0200u;
inline constexpr uint32_t kHvqmMakeNestMinMaxVa    = 0x801F05A0u;
inline constexpr uint32_t kHvqmWeightImBlockVa     = 0x801F06B8u;
inline constexpr uint32_t kHvqmGetAotBasisVa       = 0x801F0D08u;
inline constexpr uint32_t kHvqmIpicBlockDecVa      = 0x801F12B0u;
inline constexpr uint32_t kHvqmIpicLineDecVa       = 0x801F13F4u;
inline constexpr uint32_t kHvqmIpicPlaneDecVa      = 0x801F14D0u;
inline constexpr uint32_t kHvqmMotionComp00Va      = 0x801F15C4u;
inline constexpr uint32_t kHvqmMotionComp10Va      = 0x801F15E8u;
inline constexpr uint32_t kHvqmMotionComp01Va      = 0x801F170Cu;
inline constexpr uint32_t kHvqmMotionComp11Va      = 0x801F1820u;
inline constexpr uint32_t kHvqmDecodePbCcVa        = 0x801F1994u;
inline constexpr uint32_t kHvqmGetMcAotBasisVa     = 0x801F26A8u;
inline constexpr uint32_t kHvqmMcBlockDecMcNestVa  = 0x801F2C20u;
inline constexpr uint32_t kHvqmMcBlockDecDcNestVa  = 0x801F2E28u;
inline constexpr uint32_t kHvqmSpreadPbDescMapVa   = 0x801F2FD8u;
inline constexpr uint32_t kHvqmInitSeqObjVa        = 0x801F3DB8u;
inline constexpr uint32_t kHvqmBuffSizeVa          = 0x801F3DDCu;
inline constexpr uint32_t kHvqmDecodeIpicVa        = 0x801F4508u;
inline constexpr uint32_t kHvqmDecodePpicVa        = 0x801F495Cu;
inline constexpr uint32_t kHvqmDecodeBpicVa        = 0x801F4980u;

// proview.o (10)
inline constexpr uint32_t kProviewHook00Va         = 0x801B35E4u;
inline constexpr uint32_t kProviewHook01Va         = 0x801B362Cu;
inline constexpr uint32_t kProviewHook02Va         = 0x801B36B4u;
inline constexpr uint32_t kProviewHook03Va         = 0x801B3870u;
inline constexpr uint32_t kProviewHook04Va         = 0x801B3A10u;
inline constexpr uint32_t kProviewHook05Va         = 0x801B3AA8u;
inline constexpr uint32_t kProviewHook06Va         = 0x801B3ABCu;
inline constexpr uint32_t kProviewHook07Va         = 0x801B3AFCu;
inline constexpr uint32_t kProviewHook08Va         = 0x801B3B30u;
inline constexpr uint32_t kProviewHook09Va         = 0x801B3B6Cu;

} // namespace hvqm4_proview_anchors

struct Hvqm4BitStreamLayout {
    static constexpr uint32_t kOffPtr    = 0x00u; // u32 current byte ptr
    static constexpr uint32_t kOffValue  = 0x04u; // u32 bit reservoir
    static constexpr uint32_t kOffBitCnt = 0x08u; // u32 remaining bits
};

struct Hvqm4SeqObjLayout {
    static constexpr uint32_t kOffWorkBufVa = 0x00u;
    static constexpr uint32_t kOffWidth     = 0x04u;
    static constexpr uint32_t kOffHeight    = 0x06u;
    static constexpr uint32_t kOffHShift    = 0x08u;
    static constexpr uint32_t kOffVShift    = 0x09u;
    static constexpr uint32_t kOffFrameCnt  = 0x0Cu;
};

struct Hvqm4ProviewState {
    uint16_t seq_width = 0u;
    uint16_t seq_height = 0u;
    uint8_t  h_samp_shift = 1u;
    uint8_t  v_samp_shift = 1u;
    uint32_t work_buf_va = 0u;
    uint32_t ipic_decoded = 0u;
    uint32_t ppic_decoded = 0u;
    uint32_t bpic_decoded = 0u;
    uint32_t block_ops = 0u;
    uint32_t motion_comp_ops = 0u;
    uint32_t bytes_read = 0u;
    uint32_t bits_read = 0u;

    // ProView debug telemetry
    bool     proview_attached = false;
    std::array<uint32_t, 10u> proview_hook_hits{};
};

struct Hvqm4ProviewLiftContext {
    vj::runtime::PPCContext* ppc = nullptr;
    vj::runtime::Memory* mem = nullptr;
    Hvqm4ProviewState state{};
};

[[nodiscard]] std::span<const Hvqm4ProviewVerifiedEntry> hvqm4_proview_verified_entries() noexcept;
[[nodiscard]] size_t register_hvqm4_proview_known_entries(DecompDispatchRegistry& reg);

// Per-unit hook registration
[[nodiscard]] size_t register_hvqm4dec_hooks(DecompDispatchRegistry& reg, bool allow_override = false);
[[nodiscard]] size_t register_proview_hooks(DecompDispatchRegistry& reg, bool allow_override = false);

// Full subsystem registration (all 2 units, 35 verified entry points)
[[nodiscard]] size_t register_hvqm4_proview_hooks(DecompDispatchRegistry& reg, bool allow_override = false);

} // namespace vj::decompiled

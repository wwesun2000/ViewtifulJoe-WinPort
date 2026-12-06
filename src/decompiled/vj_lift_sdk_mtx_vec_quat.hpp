#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Lifted Dolphin Matrix / Vector / Quat SDK
// Covers verified GVFJ08 Rev 0 units:
//   mtx.o / mtx44.o / mtxvec.o / psmtx.o / vec.o / quat.o
// Every 0x80xxxxxx address is verified verbatim against
// re_data/vj_sdk_matches.json and re_data/vj_text_symbols.json.
// ============================================================================

#include <cstddef>
#include <cstdint>

#include "decompiled/vj_decomp_abi_types.hpp"
#include "decompiled/vj_decomp_dispatch_registry.hpp"
#include "runtime/vj_ppc_runtime.hpp"

namespace vj::decompiled {

namespace mtx_vec_quat_addrs {

// mtx.o (10 verified entries)
inline constexpr uint32_t kPSMTXIdentity         = 0x801C8078u;
inline constexpr uint32_t kPSMTXConcat           = 0x801C80A4u;
inline constexpr uint32_t kPSMTXTranspose        = 0x801C8170u;
inline constexpr uint32_t kPSMTXInverse          = 0x801C81C0u;
inline constexpr uint32_t kPSMTXRotTrig          = 0x801C8328u;
inline constexpr uint32_t kPSMTXTrans            = 0x801C83D8u;
inline constexpr uint32_t kPSMTXScale            = 0x801C840Cu;
inline constexpr uint32_t kPSMTXQuat             = 0x801C8434u;
inline constexpr uint32_t kCMTXLookAt            = 0x801C84D8u;
inline constexpr uint32_t kCMTXLightPerspective  = 0x801C8664u;

// mtxvec.o (2 verified entries)
inline constexpr uint32_t kPSMTXMultVec          = 0x801C8730u;
inline constexpr uint32_t kPSMTXMultVecSR        = 0x801C8784u;

// mtx44.o (2 verified entries)
inline constexpr uint32_t kCMTXPerspective       = 0x801C87D8u;
inline constexpr uint32_t kCMTXOrtho             = 0x801C88A8u;

// vec.o (7 verified entries)
inline constexpr uint32_t kPSVECAdd              = 0x801C8940u;
inline constexpr uint32_t kPSVECSubtract         = 0x801C8964u;
inline constexpr uint32_t kPSVECScale            = 0x801C8988u;
inline constexpr uint32_t kPSVECNormalize        = 0x801C89A4u;
inline constexpr uint32_t kPSVECMag              = 0x801C89E8u;
inline constexpr uint32_t kPSVECDotProduct       = 0x801C8A2Cu;
inline constexpr uint32_t kPSVECCrossProduct     = 0x801C8A4Cu;

// quat.o (2 verified entries)
inline constexpr uint32_t kCQUATMtx              = 0x801C8A88u;
inline constexpr uint32_t kCQUATSlerp            = 0x801C8CE0u;

// psmtx.o (1 verified entry)
inline constexpr uint32_t kPSMTXReorder          = 0x801C8E54u;

} // namespace mtx_vec_quat_addrs

struct MtxVecQuatStats {
    uint64_t total_calls      = 0u;
    uint64_t mtx_calls        = 0u;
    uint64_t mtx44_calls      = 0u;
    uint64_t mtxvec_calls     = 0u;
    uint64_t vec_calls        = 0u;
    uint64_t quat_calls       = 0u;
    uint64_t psmtx_calls      = 0u;
    uint64_t singular_inverts = 0u;

    void reset() noexcept { *this = MtxVecQuatStats{}; }
};

struct MtxVecQuatLiftContext {
    vj::runtime::PPCContext* cpu   = nullptr;
    vj::runtime::Memory*     mem   = nullptr;
    MtxVecQuatStats*         stats = nullptr;
};

struct MtxVecQuatRegistrationResult {
    size_t registered_count = 0u;
    size_t failed_count     = 0u;
    size_t total_attempted  = 0u;
};

struct MtxVecQuatVerifiedSymbolEntry {
    uint32_t    ppc_va;
    const char* unit_name;
    const char* symbol_name;
};

[[nodiscard]] MtxVecQuatRegistrationResult register_mtx_vec_quat_hooks(
    DecompDispatchRegistry& reg,
    bool allow_override = false);

[[nodiscard]] const MtxVecQuatVerifiedSymbolEntry* mtx_vec_quat_verified_symbols(
    size_t& out_count) noexcept;

} // namespace vj::decompiled

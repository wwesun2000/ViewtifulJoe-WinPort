#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Lifted IEEE-754 Math, EABI & C Libc SDK
// Covers verified GVFJ08 Rev 0 units:
//   e_*IEEE.o / ef_*IEEE.o / s_*IEEE.o / sf_*IEEE.o / k_*IEEE.o / kf_*IEEE.o /
//   eabi.o / _moddi3.o / _udivdi3.o / _umoddi3.o / mem*.obj / str*.obj / sprintf.obj
// Every 0x80xxxxxx address is verified verbatim against
// re_data/vj_sdk_matches.json and re_data/vj_text_symbols.json.
// ============================================================================

#include <cstddef>
#include <cstdint>

#include "decompiled/vj_decomp_dispatch_registry.hpp"
#include "runtime/vj_ppc_runtime.hpp"

namespace vj::decompiled {

namespace ieee_math_libc_addrs {

// Double-precision IEEE-754 math (15 verified entries)
inline constexpr uint32_t kPow              = 0x801B4298u;
inline constexpr uint32_t kSqrt             = 0x801B4AB0u;
inline constexpr uint32_t kCos              = 0x801B4F54u;
inline constexpr uint32_t kFabs             = 0x801B5034u;
inline constexpr uint32_t kSin              = 0x801B5070u;
inline constexpr uint32_t kScalbn           = 0x801B5AD0u;
inline constexpr uint32_t kKernelCos        = 0x801B5C24u;
inline constexpr uint32_t kKernelSin        = 0x801B5D18u;
inline constexpr uint32_t kIeee754RemPio2   = 0x801B5DC4u;
inline constexpr uint32_t kCopysign         = 0x801B660Cu;
inline constexpr uint32_t kKernelRemPio2    = 0x801B6664u;
inline constexpr uint32_t kFloor            = 0x801B6EF0u;
inline constexpr uint32_t kFmod             = 0x801F5234u;
inline constexpr uint32_t kLog10            = 0x801F55C0u;
inline constexpr uint32_t kLog              = 0x801F5E9Cu;

// Single-precision IEEE-754 math (17 verified entries)
inline constexpr uint32_t kAcosf            = 0x801B5150u;
inline constexpr uint32_t kAtan2f           = 0x801B53A0u;
inline constexpr uint32_t kSqrtf            = 0x801B55D8u;
inline constexpr uint32_t kAtanf            = 0x801B56E4u;
inline constexpr uint32_t kCosf             = 0x801B58F4u;
inline constexpr uint32_t kFabsf            = 0x801B59D0u;
inline constexpr uint32_t kSinf             = 0x801B59F4u;
inline constexpr uint32_t kKernelCosf       = 0x801B6128u;
inline constexpr uint32_t kKernelSinf       = 0x801B6210u;
inline constexpr uint32_t kIeee754RemPio2f  = 0x801B62BCu;
inline constexpr uint32_t kKernelRemPio2f   = 0x801B705Cu;
inline constexpr uint32_t kFloorf           = 0x801B78E8u;
inline constexpr uint32_t kScalbnf          = 0x801B79C0u;
inline constexpr uint32_t kCopysignf        = 0x801B7ADCu;
inline constexpr uint32_t kPowf             = 0x801F56ECu;
inline constexpr uint32_t kTanf             = 0x801F5E1Cu;
inline constexpr uint32_t kKernelTanf       = 0x801F612Cu;

// EABI 64-bit div/mod & GPR save/restore (9 verified entries)
inline constexpr uint32_t kModdi3           = 0x801BC440u;
inline constexpr uint32_t kUdivdi3          = 0x801BC974u;
inline constexpr uint32_t kUmoddi3          = 0x801BCE58u;
inline constexpr uint32_t kSaveGpr19        = 0x801F66DCu;
inline constexpr uint32_t kSaveGpr21        = 0x801F66E4u;
inline constexpr uint32_t kSaveGpr26        = 0x801F66F8u;
inline constexpr uint32_t kRestGpr19        = 0x801F6728u;
inline constexpr uint32_t kRestGpr21        = 0x801F6730u;
inline constexpr uint32_t kRestGpr26        = 0x801F6744u;

// C memory & string runtime (10 verified entries)
inline constexpr uint32_t kFmtSprintf       = 0x801B7BBCu;
inline constexpr uint32_t kMemcpy           = 0x801B86A0u;
inline constexpr uint32_t kMemset           = 0x801B8744u;
inline constexpr uint32_t kStrcmp           = 0x801B87D8u;
inline constexpr uint32_t kStrCopy          = 0x801B8880u;
inline constexpr uint32_t kStrlen           = 0x801B8904u;
inline constexpr uint32_t kMemcmp           = 0x801F63A0u;
inline constexpr uint32_t kMemmove          = 0x801F6430u;
inline constexpr uint32_t kStrncmp          = 0x801F651Cu;
inline constexpr uint32_t kStrncpy          = 0x801F65FCu;

} // namespace ieee_math_libc_addrs

struct IeeeMathLibcStats {
    uint64_t total_calls      = 0u;
    uint64_t ieee_f64_calls   = 0u;
    uint64_t ieee_f32_calls   = 0u;
    uint64_t eabi_calls       = 0u;
    uint64_t libc_mem_calls   = 0u;
    uint64_t libc_str_calls   = 0u;
    uint64_t div_by_zero_hits = 0u;

    void reset() noexcept { *this = IeeeMathLibcStats{}; }
};

struct IeeeMathLibcLiftContext {
    vj::runtime::PPCContext* cpu   = nullptr;
    vj::runtime::Memory*     mem   = nullptr;
    IeeeMathLibcStats*       stats = nullptr;
};

struct IeeeMathLibcRegistrationResult {
    size_t registered_count = 0u;
    size_t failed_count     = 0u;
    size_t total_attempted  = 0u;
};

struct IeeeMathLibcVerifiedSymbolEntry {
    uint32_t    ppc_va;
    const char* unit_name;
    const char* symbol_name;
};

[[nodiscard]] IeeeMathLibcRegistrationResult register_ieee_math_libc_hooks(
    DecompDispatchRegistry& reg,
    bool allow_override = false);

[[nodiscard]] const IeeeMathLibcVerifiedSymbolEntry* ieee_math_libc_verified_symbols(
    size_t& out_count) noexcept;

} // namespace vj::decompiled

#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room x64 Static-Recomp Code Emitter Planner,
// Win64 ABI Linear-Scan Register Allocator & Endian bswap32 Elision Pass
// Standalone C++20; uses distinct X64Emit* identifiers.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <vector>

#include "runtime/vj_ppc_block_cache.hpp"
#include "runtime/vj_ppc_runtime.hpp"

namespace vj::runtime {

enum class X64EmitRegClass : uint8_t {
    Gpr = 0u,
    Xmm
};

enum class X64EmitGpr : uint8_t {
    Rax = 0u, Rcx, Rdx, Rbx, Rsp, Rbp, Rsi, Rdi,
    R8, R9, R10, R11, R12, R13, R14, R15,
    Spilled = 0xFFu
};

enum class X64EmitXmm : uint8_t {
    Xmm0 = 0u, Xmm1, Xmm2, Xmm3, Xmm4, Xmm5, Xmm6, Xmm7,
    Xmm8, Xmm9, Xmm10, Xmm11, Xmm12, Xmm13, Xmm14, Xmm15,
    Spilled = 0xFFu
};

struct X64EmitInterval {
    X64EmitRegClass reg_class = X64EmitRegClass::Gpr;
    uint8_t ppc_reg = 0u;
    uint32_t start_idx = 0u;
    uint32_t end_idx = 0u;
    bool crosses_call = false;
    bool is_spilled = false;
    uint8_t host_reg = 0xFFu;
    int32_t spill_slot_offset = -1;
};

enum class X64EmitEndianHintKind : uint8_t {
    ElideLoadStoreCopyPair = 0u,
    ElideBitwisePassThrough
};

struct X64EmitEndianHint {
    X64EmitEndianHintKind kind = X64EmitEndianHintKind::ElideLoadStoreCopyPair;
    uint32_t load_insn_idx = 0u;
    uint32_t store_insn_idx = 0u;
    uint8_t ppc_gpr = 0u;
    uint32_t saved_bswaps = 2u;
};

struct X64EmitConfig {
    uint16_t reserved_gpr_mask = (uint16_t{1u} << 4u) | (uint16_t{1u} << 1u) | (uint16_t{1u} << 2u); // RSP, RCX(ctx), RDX(mem)
    uint16_t reserved_xmm_mask = 0u;
    bool enable_endian_elision = true;
    bool include_win64_shadow_space = true;
};

struct X64EmitPlan {
    std::vector<X64EmitInterval> gpr_allocs;
    std::vector<X64EmitInterval> xmm_allocs;
    std::vector<X64EmitEndianHint> endian_hints;

    uint16_t used_volatile_gpr_mask = 0u;
    uint16_t used_nonvolatile_gpr_mask = 0u;
    uint16_t used_volatile_xmm_mask = 0u;
    uint16_t used_nonvolatile_xmm_mask = 0u;

    uint32_t gpr_spills = 0u;
    uint32_t xmm_spills = 0u;
    uint32_t stack_frame_bytes = 0u;
    uint32_t elided_bswap_count = 0u;
    bool has_calls = false;
};

class VjPpcX64EmitPlanner {
public:
    explicit VjPpcX64EmitPlanner(X64EmitConfig config = X64EmitConfig{}) noexcept
        : config_(config) {}

    [[nodiscard]] static constexpr bool is_win64_volatile_gpr(uint8_t reg) noexcept {
        return reg == 0u || reg == 1u || reg == 2u ||
               (reg >= 8u && reg <= 11u);
    }

    [[nodiscard]] static constexpr bool is_win64_volatile_xmm(uint8_t reg) noexcept {
        return reg <= 5u;
    }

    [[nodiscard]] X64EmitPlan plan_block(const std::vector<PredecodedInsn>& insns) const;

    [[nodiscard]] X64EmitPlan plan_block(const DecodedBasicBlock& block) const {
        return plan_block(block.insns);
    }

    [[nodiscard]] const X64EmitConfig& config() const noexcept { return config_; }

private:
    static void run_linear_scan(
        std::vector<X64EmitInterval>& intervals,
        const std::vector<uint8_t>& volatile_pool,
        const std::vector<uint8_t>& nonvolatile_pool,
        uint32_t slot_stride_bytes,
        int32_t& next_spill_offset,
        uint16_t& used_vol_mask,
        uint16_t& used_nonvol_mask,
        uint32_t& spill_count
    );

    static void detect_endian_elisions(
        const std::vector<PredecodedInsn>& insns,
        std::vector<X64EmitEndianHint>& out_hints,
        uint32_t& out_saved_bswaps
    );

    X64EmitConfig config_{};
};

} // namespace vj::runtime

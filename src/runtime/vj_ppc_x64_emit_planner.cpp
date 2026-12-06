#include "runtime/vj_ppc_x64_emit_planner.hpp"

#include <algorithm>
#include <array>
#include <limits>

namespace vj::runtime {

namespace {

constexpr uint32_t kWin64ShadowSpaceBytes = 32u;

[[nodiscard]] constexpr uint32_t align_up_16(uint32_t n) noexcept {
    return (n + 15u) & ~15u;
}

[[nodiscard]] constexpr bool is_word_load_op(uint8_t op) noexcept {
    return op == 32u || op == 33u; // lwz / lwzu
}

[[nodiscard]] constexpr bool is_word_store_op(uint8_t op) noexcept {
    return op == 36u || op == 37u; // stw / stwu
}

[[nodiscard]] constexpr bool is_endian_neutral_bitwise(const PredecodedInsn& insn) noexcept {
    if (insn.primary_op == 24u || insn.primary_op == 26u) { // ori / xori (only if 0, or general bitwise)
        return false;
    }
    if (insn.primary_op == 31u) {
        const uint16_t xo = insn.extended_op;
        return xo == 28u || xo == 444u || xo == 316u; // and / or / xor
    }
    return false;
}

} // namespace

void VjPpcX64EmitPlanner::run_linear_scan(
    std::vector<X64EmitInterval>& intervals,
    const std::vector<uint8_t>& volatile_pool,
    const std::vector<uint8_t>& nonvolatile_pool,
    uint32_t slot_stride_bytes,
    int32_t& next_spill_offset,
    uint16_t& used_vol_mask,
    uint16_t& used_nonvol_mask,
    uint32_t& spill_count
) {
    std::sort(
        intervals.begin(),
        intervals.end(),
        [](const X64EmitInterval& a, const X64EmitInterval& b) {
            if (a.start_idx != b.start_idx) return a.start_idx < b.start_idx;
            if (a.end_idx != b.end_idx) return a.end_idx < b.end_idx;
            return a.ppc_reg < b.ppc_reg;
        }
    );

    std::vector<size_t> active; // indices into `intervals`
    std::array<bool, 16u> in_use{};

    auto is_vol_reg = [&](uint8_t r) {
        return std::find(volatile_pool.begin(), volatile_pool.end(), r) != volatile_pool.end();
    };

    auto pick_free_reg = [&](bool crosses_call) -> uint8_t {
        if (!crosses_call) {
            for (const uint8_t r : volatile_pool) {
                if (!in_use[r]) return r;
            }
        }
        for (const uint8_t r : nonvolatile_pool) {
            if (!in_use[r]) return r;
        }
        return 0xFFu;
    };

    for (size_t i = 0; i < intervals.size(); ++i) {
        auto& cur = intervals[i];

        // 1. Expire completed intervals.
        for (size_t k = 0; k < active.size();) {
            const auto& act = intervals[active[k]];
            if (act.end_idx < cur.start_idx) {
                if (act.host_reg < 16u) {
                    in_use[act.host_reg] = false;
                }
                active.erase(active.begin() + static_cast<std::ptrdiff_t>(k));
            } else {
                ++k;
            }
        }

        // 2. Try to allocate a free register respecting Win64 call-crossing rules.
        const uint8_t chosen = pick_free_reg(cur.crosses_call);
        if (chosen != 0xFFu) {
            cur.host_reg = chosen;
            cur.is_spilled = false;
            in_use[chosen] = true;
            if (is_vol_reg(chosen)) {
                used_vol_mask = static_cast<uint16_t>(used_vol_mask | (uint16_t{1u} << chosen));
            } else {
                used_nonvol_mask = static_cast<uint16_t>(used_nonvol_mask | (uint16_t{1u} << chosen));
            }
            active.push_back(i);
            continue;
        }

        // 3. No eligible free register -> Poletto-Sarkar farthest-end eviction.
        size_t victim_pos = active.size();
        uint32_t farthest_end = cur.end_idx;
        for (size_t k = 0; k < active.size(); ++k) {
            const auto& act = intervals[active[k]];
            if (cur.crosses_call && is_vol_reg(act.host_reg)) {
                continue; // Cannot steal a volatile register for a call-crossing interval
            }
            if (act.end_idx > farthest_end) {
                farthest_end = act.end_idx;
                victim_pos = k;
            }
        }

        if (victim_pos < active.size()) {
            auto& victim = intervals[active[victim_pos]];
            cur.host_reg = victim.host_reg;
            cur.is_spilled = false;

            victim.host_reg = 0xFFu;
            victim.is_spilled = true;
            victim.spill_slot_offset = next_spill_offset;
            next_spill_offset += static_cast<int32_t>(slot_stride_bytes);
            spill_count += 1u;

            active[victim_pos] = i;
        } else {
            cur.host_reg = 0xFFu;
            cur.is_spilled = true;
            cur.spill_slot_offset = next_spill_offset;
            next_spill_offset += static_cast<int32_t>(slot_stride_bytes);
            spill_count += 1u;
        }
    }
}

void VjPpcX64EmitPlanner::detect_endian_elisions(
    const std::vector<PredecodedInsn>& insns,
    std::vector<X64EmitEndianHint>& out_hints,
    uint32_t& out_saved_bswaps
) {
    struct LoadedWordState {
        bool valid = false;
        bool passed_bitwise = false;
        uint32_t load_idx = 0u;
    };

    std::array<LoadedWordState, 32u> reg_state{};

    for (uint32_t i = 0; i < static_cast<uint32_t>(insns.size()); ++i) {
        const auto& insn = insns[i];
        if (insn.kind == PredecodedOpKind::Load && is_word_load_op(insn.primary_op)) {
            const uint32_t rd = (insn.raw_word >> 21) & 31u;
            reg_state[rd] = LoadedWordState{true, false, i};
            continue;
        }

        if (insn.kind == PredecodedOpKind::Store && is_word_store_op(insn.primary_op)) {
            const uint32_t rs = (insn.raw_word >> 21) & 31u;
            if (reg_state[rs].valid) {
                const auto kind = reg_state[rs].passed_bitwise
                    ? X64EmitEndianHintKind::ElideBitwisePassThrough
                    : X64EmitEndianHintKind::ElideLoadStoreCopyPair;
                out_hints.push_back(X64EmitEndianHint{
                    kind,
                    reg_state[rs].load_idx,
                    i,
                    static_cast<uint8_t>(rs),
                    2u
                });
                out_saved_bswaps += 2u;
                reg_state[rs].valid = false;
            }
            continue;
        }

        if (is_endian_neutral_bitwise(insn)) {
            const uint32_t ra = (insn.raw_word >> 16) & 31u;
            const uint32_t rs = (insn.raw_word >> 21) & 31u;
            const uint32_t rb = (insn.raw_word >> 11) & 31u;
            if (reg_state[rs].valid && reg_state[rb].valid) {
                reg_state[ra] = LoadedWordState{true, true, reg_state[rs].load_idx};
                continue;
            }
        }

        // Any other write to a GPR invalidates its raw big-endian load tracking.
        for (uint32_t r = 0u; r < 32u; ++r) {
            if ((insn.gpr_write_mask & (uint32_t{1u} << r)) != 0u) {
                reg_state[r].valid = false;
            }
        }
    }
}

X64EmitPlan VjPpcX64EmitPlanner::plan_block(const std::vector<PredecodedInsn>& insns) const {
    X64EmitPlan plan{};
    if (insns.empty()) {
        return plan;
    }

    // 1. Detect call sites within block (BranchDirect / BranchIndirect with writes_lr).
    std::vector<uint32_t> call_indices;
    for (uint32_t i = 0; i < static_cast<uint32_t>(insns.size()); ++i) {
        if (insns[i].writes_lr) {
            call_indices.push_back(i);
            plan.has_calls = true;
        }
    }

    // 2. Build live intervals for all touched PPC GPRs and FPRs.
    constexpr uint32_t kUnset = std::numeric_limits<uint32_t>::max();
    std::array<uint32_t, 32u> gpr_start{};
    std::array<uint32_t, 32u> gpr_end{};
    std::array<uint32_t, 32u> fpr_start{};
    std::array<uint32_t, 32u> fpr_end{};
    gpr_start.fill(kUnset);
    fpr_start.fill(kUnset);

    for (uint32_t i = 0; i < static_cast<uint32_t>(insns.size()); ++i) {
        const uint32_t gmask = insns[i].gpr_read_mask | insns[i].gpr_write_mask;
        const uint32_t fmask = insns[i].fpr_read_mask | insns[i].fpr_write_mask;
        for (uint32_t r = 0u; r < 32u; ++r) {
            if ((gmask & (uint32_t{1u} << r)) != 0u) {
                if (gpr_start[r] == kUnset) gpr_start[r] = i;
                gpr_end[r] = i;
            }
            if ((fmask & (uint32_t{1u} << r)) != 0u) {
                if (fpr_start[r] == kUnset) fpr_start[r] = i;
                fpr_end[r] = i;
            }
        }
    }

    auto crosses_any_call = [&](uint32_t s, uint32_t e) {
        for (const uint32_t ci : call_indices) {
            if (s < ci && ci < e) {
                return true;
            }
        }
        return false;
    };

    for (uint32_t r = 0u; r < 32u; ++r) {
        if (gpr_start[r] != kUnset) {
            plan.gpr_allocs.push_back(X64EmitInterval{
                X64EmitRegClass::Gpr,
                static_cast<uint8_t>(r),
                gpr_start[r],
                gpr_end[r],
                crosses_any_call(gpr_start[r], gpr_end[r]),
                false,
                0xFFu,
                -1
            });
        }
        if (fpr_start[r] != kUnset) {
            plan.xmm_allocs.push_back(X64EmitInterval{
                X64EmitRegClass::Xmm,
                static_cast<uint8_t>(r),
                fpr_start[r],
                fpr_end[r],
                crosses_any_call(fpr_start[r], fpr_end[r]),
                false,
                0xFFu,
                -1
            });
        }
    }

    // 3. Construct Win64 volatile / nonvolatile register pools honoring reserved masks.
    std::vector<uint8_t> vol_gprs;
    std::vector<uint8_t> nonvol_gprs;
    const uint16_t eff_reserved_gpr = static_cast<uint16_t>(config_.reserved_gpr_mask | (uint16_t{1u} << 4u)); // always reserve RSP
    for (uint8_t r = 0u; r < 16u; ++r) {
        if ((eff_reserved_gpr & (uint16_t{1u} << r)) != 0u) continue;
        if (is_win64_volatile_gpr(r)) {
            vol_gprs.push_back(r);
        } else {
            nonvol_gprs.push_back(r);
        }
    }

    std::vector<uint8_t> vol_xmms;
    std::vector<uint8_t> nonvol_xmms;
    for (uint8_t r = 0u; r < 16u; ++r) {
        if ((config_.reserved_xmm_mask & (uint16_t{1u} << r)) != 0u) continue;
        if (is_win64_volatile_xmm(r)) {
            vol_xmms.push_back(r);
        } else {
            nonvol_xmms.push_back(r);
        }
    }

    int32_t spill_offset = (plan.has_calls && config_.include_win64_shadow_space)
        ? static_cast<int32_t>(kWin64ShadowSpaceBytes)
        : 0;

    run_linear_scan(
        plan.gpr_allocs, vol_gprs, nonvol_gprs, 8u,
        spill_offset, plan.used_volatile_gpr_mask, plan.used_nonvolatile_gpr_mask, plan.gpr_spills
    );

    // Align XMM spill area to 16 bytes.
    spill_offset = static_cast<int32_t>(align_up_16(static_cast<uint32_t>(spill_offset)));
    run_linear_scan(
        plan.xmm_allocs, vol_xmms, nonvol_xmms, 16u,
        spill_offset, plan.used_volatile_xmm_mask, plan.used_nonvolatile_xmm_mask, plan.xmm_spills
    );

    plan.stack_frame_bytes = align_up_16(static_cast<uint32_t>(spill_offset));

    // 4. Redundant bswap32 pair-elimination hints.
    if (config_.enable_endian_elision) {
        detect_endian_elisions(insns, plan.endian_hints, plan.elided_bswap_count);
    }

    return plan;
}

} // namespace vj::runtime

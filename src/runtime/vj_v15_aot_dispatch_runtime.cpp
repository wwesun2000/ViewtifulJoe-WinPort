#include "vj_v15_pc_hotspot_profiler.hpp"
#include "vj_v15_aot_dispatch_runtime.hpp"

#include <algorithm>

namespace vj::runtime {

VjAotDispatchRuntime::VjAotDispatchRuntime()
    : validated_blocks_(kAotSlots, 0), table_(kAotSlots, nullptr) {}

void VjAotDispatchRuntime::run_slice(AotFnPtr fn, PPCContext& ctx, Memory& mem, Slice& slice) {
    if (slice.stop.stop_requested()) return;
    struct Restore {
        Slice*& slot;
        Slice* previous;
        ~Restore() { slot = previous; }
    } restore{slice_, slice_};
    slice_ = &slice;
    if (mem.code_epoch() != validated_epoch_ || validated_hooks_ != slice.hook_slots) {
        invalidate_validation_cache();
        validated_epoch_ = mem.code_epoch();
        validated_hooks_ = slice.hook_slots;
    }
    uint32_t calls = 0;
    uint32_t last_poll = slice.remaining;
    do {
        const auto before = slice.remaining;
        const uint32_t entry_pc = ctx.pc;
        const bool finished = fn(ctx, mem, *this);
        if (auto* profile = VjV15PcHotspotProfiler::active)
            profile->record_pc(entry_pc, before - slice.remaining);
        calls += slice.remaining != before;
        if (!finished || !slice.remaining || slice.remaining == before) break;
        if (last_poll - slice.remaining >= 4096u) {
            if (slice.stop.stop_requested()) break;
            last_poll = slice.remaining;
        }
        const uint32_t slot = (ctx.pc - PpcInterpreter::kFastHookBase) >> 2u;
        if (slot >= PpcInterpreter::kFastHookSlots || slice.hook_slots[slot] != 0u) break;
        fn = lookup(ctx.pc);
    } while (fn);
    telemetry_.aot_calls += calls;
}

void VjAotDispatchRuntime::invalidate_validation_cache() noexcept {
    if (validated_epoch_) std::fill(validated_blocks_.begin(), validated_blocks_.end(), uint8_t{0});
    validated_epoch_ = 0;
}

bool VjAotDispatchRuntime::enter_uncached_block(const PPCContext& ctx, const Memory& mem,
                                                uint32_t pc, const char* expected, uint32_t count) noexcept {
    if (slice_) {
        if (count > slice_->remaining || ctx.panic_halted) return false;
        const auto* hooks = slice_->hook_slots + (pc - PpcInterpreter::kFastHookBase) / 4u;
        if (std::any_of(hooks, hooks + count, [](uint16_t index) { return index != 0; }))
            return false;
    } else if (hle_resolver_) {
        return false;
    }
    if (std::memcmp(mem.raw_ram() + (pc - kGcRamBase), expected, count * 4u) != 0) return false;
    if (slice_) {
        validated_blocks_[(pc - kAotBase) / 4u] = 1;
        slice_->remaining -= count;
    }
    return true;
}

bool VjAotDispatchRuntime::resume_at_store(PPCContext& ctx, uint32_t pc, uint32_t prefix,
                                           uint32_t refund, uint32_t previous_word) noexcept {
    if (slice_) slice_->remaining += refund;
    ctx.pc = pc;
    ctx.insn_count += prefix;
    ctx.tb_ticks += 4ull * prefix;
    if (prefix) record_last(pc - 4u, previous_word);
    return false;
}

bool VjAotDispatchRuntime::register_function(uint32_t entry_pc, AotFnPtr fn) {
    if (entry_pc == 0u || fn == nullptr || (entry_pc & 3u) != 0u || entry_pc < kAotBase || entry_pc >= kAotEnd) {
        return false;
    }
    const size_t slot = static_cast<size_t>((entry_pc - kAotBase) >> 2u);
    if (table_[slot] == nullptr) {
        ++telemetry_.registered_functions;
    }
    if (table_[slot] && table_[slot] != fn) invalidate_validation_cache();
    table_[slot] = fn;
    return true;
}

void VjAotDispatchRuntime::unregister_function(uint32_t entry_pc) {
    if ((entry_pc & 3u) != 0u || entry_pc < kAotBase || entry_pc >= kAotEnd) {
        return;
    }
    const size_t slot = static_cast<size_t>((entry_pc - kAotBase) >> 2u);
    if (table_[slot] != nullptr) {
        invalidate_validation_cache();
        table_[slot] = nullptr;
        if (telemetry_.registered_functions > 0u) {
            --telemetry_.registered_functions;
        }
    }
}

void VjAotDispatchRuntime::clear() {
    invalidate_validation_cache();
    std::fill(table_.begin(), table_.end(), nullptr);
    telemetry_.registered_functions = 0u;
}

void VjAotDispatchRuntime::reset_telemetry() noexcept {
    const uint64_t reg_count = telemetry_.registered_functions;
    telemetry_ = VjAotTelemetry{};
    telemetry_.registered_functions = reg_count;
}

bool VjAotDispatchRuntime::try_dispatch_entry(uint32_t pc, PPCContext& ctx, Memory& mem) {
    if (pc == 0u) {
        ++telemetry_.zero_target_traps;
        return false;
    }
    ctx.pc = pc;
    if (hle_resolver_ && hle_resolver_(pc, ctx, mem)) {
        ++telemetry_.hle_intercepts;
        return true;
    }
    const AotFnPtr fn = lookup(pc);
    if (fn == nullptr) {
        return false;
    }
    if (call_depth_ >= kMaxCallDepth) {
        return false;
    }

    ++call_depth_;
    if (call_depth_ > telemetry_.max_call_depth_reached) {
        telemetry_.max_call_depth_reached = call_depth_;
    }
    ++telemetry_.aot_calls;
    ctx.pc = pc;
    const bool ok = fn(ctx, mem, *this);
    --call_depth_;
    return ok;
}

bool VjAotDispatchRuntime::dispatch_internal(uint32_t target_pc, PPCContext& ctx, Memory& mem, bool is_indirect) {
    if (is_indirect) {
        ++telemetry_.indirect_calls;
    }
    if (target_pc == 0u) {
        ++telemetry_.zero_target_traps;
        ctx.pc = 0u;
        return false;
    }
    if (call_depth_ >= kMaxCallDepth) {
        ctx.pc = target_pc;
        return false;
    }

    ctx.pc = target_pc;
    // 1. Dolphin HLE hooks ALWAYS take highest priority.
    if (hle_resolver_ && hle_resolver_(target_pc, ctx, mem)) {
        ++telemetry_.hle_intercepts;
        return true;
    }

    // 2. O(1) AOT native function dispatch.
    const AotFnPtr fn = lookup(target_pc);
    if (fn != nullptr) {
        ++call_depth_;
        if (call_depth_ > telemetry_.max_call_depth_reached) {
            telemetry_.max_call_depth_reached = call_depth_;
        }
        ++telemetry_.aot_calls;
        ctx.pc = target_pc;
        const bool ok = fn(ctx, mem, *this);
        --call_depth_;
        return ok;
    }

    // 3. Seamless fallback to PpcInterpreter until stop_lr is reached.
    ++telemetry_.interpreter_fallbacks;
    ctx.pc = target_pc;
    if (interp_fallback_) {
        const uint32_t stop_lr = ctx.lr;
        return interp_fallback_(ctx, mem, stop_lr);
    }
    return false;
}

bool VjAotDispatchRuntime::call_direct(uint32_t target_pc, PPCContext& ctx, Memory& mem) {
    return dispatch_internal(target_pc, ctx, mem, false);
}

bool VjAotDispatchRuntime::call_indirect(uint32_t target_pc, PPCContext& ctx, Memory& mem) {
    return dispatch_internal(target_pc, ctx, mem, true);
}

bool VjAotDispatchRuntime::fallback_step_one(PPCContext& ctx, Memory& mem) {
    ++telemetry_.interpreter_fallbacks;
    if (interp_fallback_) {
        return interp_fallback_(ctx, mem, ctx.pc + 4u);
    }
    return false;
}

} // namespace vj::runtime

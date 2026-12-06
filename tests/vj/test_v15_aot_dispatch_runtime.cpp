#include "vj_v15_aot_dispatch_runtime.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>

namespace {

int g_failures = 0;

void expect_true(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "[FAIL] " << msg << "\n";
        ++g_failures;
    }
}

template <typename T>
void expect_eq(T actual, T expected, const char* msg) {
    if (actual != expected) {
        std::cerr << "[FAIL] " << msg << " (actual=" << actual << ", expected=" << expected << ")\n";
        ++g_failures;
    }
}

void expect_near(double actual, double expected, double eps, const char* msg) {
    if (std::fabs(actual - expected) > eps) {
        std::cerr << "[FAIL] " << msg << " (actual=" << actual << ", expected=" << expected << ")\n";
        ++g_failures;
    }
}

bool sample_leaf_add(vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem, vj::runtime::VjAotDispatchRuntime& rt) {
    (void)mem;
    (void)rt;
    ctx.r[3] = ctx.r[3] + ctx.r[4];
    ctx.pc = ctx.lr;
    return true;
}

bool sample_caller_fn(vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem, vj::runtime::VjAotDispatchRuntime& rt) {
    const uint32_t saved_lr = ctx.lr;
    ctx.lr = 0x80010010u;
    if (!rt.call_direct(0x80010100u, ctx, mem)) {
        return false;
    }
    ctx.ctr = 0x80010100u;
    ctx.lr = 0x80010020u;
    if (!rt.call_indirect(ctx.ctr, ctx, mem)) {
        return false;
    }
    ctx.lr = saved_lr;
    ctx.pc = saved_lr;
    return true;
}

bool sample_recursive_fn(vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem, vj::runtime::VjAotDispatchRuntime& rt) {
    return rt.call_direct(0x80010200u, ctx, mem);
}

// Two synthetic addi instructions followed by a return to the dispatcher.
constexpr uint32_t block_pc = 0x80010600u;
constexpr char block_bytes[] = "\x38\x63\x00\x01\x38\x63\x00\x02";

bool counted_block(vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem,
                   vj::runtime::VjAotDispatchRuntime& rt) {
    if (!rt.enter_block(ctx, mem, block_pc, block_bytes, 2)) return false;
    ctx.r[3] += 3u;
    ctx.pc = ctx.lr;
    ctx.insn_count += 2;
    ctx.tb_ticks += 8;
    rt.record_last(block_pc + 4u, 0x38630002u);
    return true;
}

void test_cached_slices() {
    using namespace vj::runtime;
    Memory mem;
    PPCContext ctx;
    VjAotDispatchRuntime rt;
    std::vector<uint16_t> hooks(PpcInterpreter::kFastHookSlots);
    const std::stop_token stop;
    const auto run = [&](uint32_t budget) {
        ctx.pc = block_pc;
        VjAotDispatchRuntime::Slice slice{budget, hooks.data(), stop};
        rt.run_slice(counted_block, ctx, mem, slice);
        return budget - slice.remaining;
    };
    mem.write_bytes(block_pc, block_bytes, 8);
    rt.register_function(block_pc, counted_block);
    ctx.lr = block_pc;
    expect_eq(run(7), 6u, "three chained visits and a one-instruction remainder");
    expect_eq(ctx.r[3], 9u, "only completed blocks affect registers");
    expect_eq(ctx.tb_ticks, uint64_t{24}, "time base tracks completed blocks");
    ctx.panic_halted = true;
    expect_eq(run(2), 0u, "panic blocks a warm cache hit");
    ctx.panic_halted = false;
    hooks[(block_pc + 4u - PpcInterpreter::kFastHookBase) / 4u] = 1;
    rt.invalidate_validation_cache();
    expect_eq(run(2), 0u, "hook inside a previously validated block");
    hooks[(block_pc + 4u - PpcInterpreter::kFastHookBase) / 4u] = 0;
    expect_eq(run(2), 2u, "block executes after hook removal");
    mem.write_u32(block_pc | 0x40000000u, 0);
    expect_eq(run(2), 0u, "code write through uncached MEM1 alias");
    mem.write_bytes(block_pc, block_bytes, 8);
    expect_eq(run(2), 2u, "restored code can validate again");
    mem.reset();
    expect_eq(run(2), 0u, "reset discards a warm validation");
}

} // namespace

int main() {
    {
        vj::runtime::PPCContext registers{};
        vj::runtime::VjAotDispatchRuntime dispatcher;
        {
            vj::runtime::aot::BlockRetirement completed(registers, dispatcher);
            completed.add(6u, 0x80010014u, 0u);
            completed.add(3u, 0x80010028u, 0u);
            completed.resume_store(0x80010030u, 1u, 2u, 0u);
        }
        expect_eq(registers.insn_count, uint64_t{10}, "store exit retires prior blocks and prefix exactly once");
        expect_eq(registers.tb_ticks, uint64_t{40}, "store exit preserves time base");
        expect_eq(registers.pc, 0x80010030u, "interpreter resumes at observable store");
    }
    // The paired-single emitter computes a binary32 product exactly in double.
    const float values[]{0.f, -0.f, 0.1f, -17.f, std::numeric_limits<float>::denorm_min(),
                         std::numeric_limits<float>::max(), std::numeric_limits<float>::infinity()};
    for (float a : values) for (float b : values) for (float c : values) {
        const double actual = vj::runtime::aot::paired_madd(a, b, c);
        const double expected = std::fma(double(a), double(b), double(c));
        expect_true((std::isnan(actual) && std::isnan(expected)) ||
                    std::bit_cast<uint64_t>(actual) == std::bit_cast<uint64_t>(expected),
                    "paired-single multiply-add preserves fused reference");
    }

    using namespace vj::runtime;

    Memory mem;
    PPCContext ctx{};
    VjAotDispatchRuntime rt;

    test_cached_slices();

    // 1. Registration bounds and alignment validation
    expect_true(!rt.register_function(0u, &sample_leaf_add), "reject zero pc");
    expect_true(!rt.register_function(0x800030FCu, &sample_leaf_add), "reject below kAotBase");
    expect_true(!rt.register_function(0x80200000u, &sample_leaf_add), "reject at kAotEnd");
    expect_true(!rt.register_function(0x80010002u, &sample_leaf_add), "reject unaligned pc");
    expect_true(!rt.register_function(0x80010000u, nullptr), "reject nullptr fn");
    expect_true(rt.register_function(0x80010100u, &sample_leaf_add), "register leaf");
    expect_true(rt.register_function(0x80010000u, &sample_caller_fn), "register caller");
    expect_eq(rt.telemetry().registered_functions, uint64_t{2u}, "registered count == 2");
    expect_true(rt.lookup(0x80010100u) == &sample_leaf_add, "lookup leaf matches");

    // 2. Direct + indirect AOT calls
    ctx.r[3] = 10u;
    ctx.r[4] = 5u;
    ctx.lr = 0x80004000u;
    expect_true(rt.try_dispatch_entry(0x80010000u, ctx, mem), "try_dispatch_entry caller");
    expect_eq(ctx.r[3], 20u, "10 + 5 + 5 == 20");
    expect_eq(rt.telemetry().aot_calls, uint64_t{3u}, "3 aot calls");
    expect_eq(rt.telemetry().indirect_calls, uint64_t{1u}, "1 indirect call");

    // 3. HLE priority intercept over registered AOT function
    bool hle_called = false;
    rt.set_hle_hook_resolver([&](uint32_t pc, PPCContext& c, Memory&) -> bool {
        if (pc == 0x80010100u) {
            hle_called = true;
            c.r[3] = 999u;
            return true;
        }
        return false;
    });
    expect_true(rt.call_direct(0x80010100u, ctx, mem), "HLE intercept succeeds");
    expect_true(hle_called, "HLE callback invoked");
    expect_eq(ctx.r[3], 999u, "HLE overrode AOT result");
    expect_eq(rt.telemetry().hle_intercepts, uint64_t{1u}, "hle_intercepts == 1");
    rt.set_hle_hook_resolver({});

    // 4. Interpreter fallback for unregistered PC
    bool fallback_called = false;
    rt.set_interpreter_fallback([&](PPCContext& c, Memory&, uint32_t stop_lr) -> bool {
        fallback_called = true;
        c.r[3] = stop_lr;
        return true;
    });
    ctx.lr = 0x80005554u;
    expect_true(rt.call_direct(0x80050000u, ctx, mem), "fallback for unregistered PC");
    expect_true(fallback_called, "fallback callback invoked");
    expect_eq(ctx.r[3], 0x80005554u, "stop_lr propagated");
    expect_eq(rt.telemetry().interpreter_fallbacks, uint64_t{1u}, "interpreter_fallbacks == 1");

    // 5. Zero-target trap
    expect_true(!rt.call_indirect(0u, ctx, mem), "zero target rejected");
    expect_eq(rt.telemetry().zero_target_traps, uint64_t{1u}, "zero_target_traps == 1");

    // 6. Recursion depth guard
    expect_true(rt.register_function(0x80010200u, &sample_recursive_fn), "register recursive");
    expect_true(!rt.call_direct(0x80010200u, ctx, mem), "recursion hits kMaxCallDepth safely");
    expect_eq(rt.telemetry().max_call_depth_reached, uint64_t{VjAotDispatchRuntime::kMaxCallDepth}, "max depth reached");

    // 7. Inline MEM1 direct & MMIO/FIFO fallback helpers
    uint8_t* ram = mem.raw_ram();
    aot::stw(mem, ram, 0x80020000u, 0x12345678u);
    expect_eq(aot::lwz(mem, ram, 0x80020000u), 0x12345678u, "lwz/stw roundtrip");
    aot::sth(mem, ram, 0x80020004u, 0x8001u);
    expect_eq(aot::lhz(mem, ram, 0x80020004u), uint16_t{0x8001u}, "lhz roundtrip");
    expect_eq(aot::lha(mem, ram, 0x80020004u), int32_t{-32767}, "lha sign-extension");
    aot::stb(mem, ram, 0x80020006u, 0xABu);
    expect_eq(aot::lbz(mem, ram, 0x80020006u), uint8_t{0xABu}, "lbz/stb roundtrip");
    aot::stfs(mem, ram, 0x80020008u, 3.25f);
    expect_near(aot::lfs(mem, ram, 0x80020008u), 3.25, 1e-6, "lfs/stfs roundtrip");
    aot::stfd(mem, ram, 0x80020010u, -12.75);
    expect_near(aot::lfd(mem, ram, 0x80020010u), -12.75, 1e-12, "lfd/stfd roundtrip");

    // FIFO fallback write
    size_t fifo_seen = 0u;
    mem.set_fifo_callback([&](const uint8_t*, size_t sz) { fifo_seen += sz; });
    aot::stw(mem, ram, kGcFifoAddr, 0xDEADBEEFu);
    expect_eq(fifo_seen, size_t{4u}, "FIFO write bypassed MEM1 fast path");

    // 8. rotl32, ppc_mask, CR, and test_bo
    expect_eq(aot::rotl32(0x12345678u, 8u), 0x34567812u, "rotl32(8)");
    expect_eq(aot::ppc_mask(0u, 31u), 0xFFFFFFFFu, "ppc_mask(0,31)");
    expect_eq(aot::ppc_mask(24u, 31u), 0x000000FFu, "ppc_mask(24,31)");
    expect_eq(aot::ppc_mask(28u, 3u), 0xF000000Fu, "ppc_mask wrap-around");

    ctx.xer = 0u;
    aot::set_cr_signed(ctx, 0u, -5, 10);
    expect_true(aot::cr_bit(ctx, 0u), "LT bit set");
    expect_true(!aot::cr_bit(ctx, 2u), "EQ bit clear");
    aot::set_cr_unsigned(ctx, 1u, 0xFFFFFFFFu, 1u);
    expect_true(aot::cr_bit(ctx, 5u), "CR1 GT bit set");
    aot::set_cr0(ctx, 0u);
    expect_true(aot::cr_bit(ctx, 2u), "CR0 EQ bit set for 0");

    ctx.ctr = 2u;
    expect_true(aot::test_bo(ctx, 16u, 0u), "bdnz taken when ctr 2->1");
    expect_eq(ctx.ctr, 1u, "ctr decremented to 1");
    expect_true(!aot::test_bo(ctx, 16u, 0u), "bdnz not taken when ctr 1->0");
    expect_eq(ctx.ctr, 0u, "ctr decremented to 0");

    // 9. Paired-Singles GQR quantized load/store (f32 + s16 scaled)
    ctx.gqr[0] = 0u;
    ctx.ps0[2] = 1.5f;
    ctx.ps1[2] = -2.25f;
    aot::psq_store(ctx, mem, ram, 0x80020100u, 0u, 0u, 2u);
    aot::psq_load(ctx, mem, ram, 0x80020100u, 0u, 0u, 3u);
    expect_near(ctx.ps0[3], 1.5, 1e-6, "psq f32 ps0");
    expect_near(ctx.ps1[3], -2.25, 1e-6, "psq f32 ps1");

    // W=1 loads ps1 as 1.0f
    aot::psq_load(ctx, mem, ram, 0x80020100u, 1u, 0u, 4u);
    expect_near(ctx.ps1[4], 1.0, 1e-6, "psq W=1 sets ps1=1.0f");

    // GQR1: s16 (type=7) with scale=4 (value * 16 on store, / 16 on load)
    ctx.gqr[1] = PPCContext::encode_gqr(4, 7u, 4, 7u);
    ctx.ps0[5] = 12.5f;
    ctx.ps1[5] = -7.25f;
    aot::psq_store(ctx, mem, ram, 0x80020120u, 0u, 1u, 5u);
    aot::psq_load(ctx, mem, ram, 0x80020120u, 0u, 1u, 6u);
    expect_near(ctx.ps0[6], 12.5, 1e-4, "psq s16 scaled ps0");
    expect_near(ctx.ps1[6], -7.25, 1e-4, "psq s16 scaled ps1");

    if (g_failures != 0) {
        std::cerr << "FAILED with " << g_failures << " assertion(s).\n";
        return 1;
    }
    std::cout << "[PASS] All test_v15_aot_dispatch_runtime assertions passed.\n";
    return 0;
}

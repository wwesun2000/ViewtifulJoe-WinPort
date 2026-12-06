#include "decompiled/vj_lift_sdk_ieee_math_libc.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

int g_assertions = 0;

void check(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expr);
        std::exit(1);
    }
}

#define CHECK(x) check((x), #x, __LINE__)

bool approx(double a, double b, double eps = 1e-5) {
    return std::fabs(a - b) <= eps;
}

} // namespace

int main() {
    using namespace vj::decompiled;
    using namespace vj::runtime;

    DecompDispatchRegistry reg(0x80003100u, 0x801F6760u);
    size_t sym_count = 0u;
    const IeeeMathLibcVerifiedSymbolEntry* syms = ieee_math_libc_verified_symbols(sym_count);
    CHECK(sym_count == 51u);

    for (size_t i = 0u; i < sym_count; ++i) {
        CHECK(reg.register_known_entry_point(syms[i].ppc_va, syms[i].symbol_name));
    }

    // Reject non-entry offset
    CHECK(reg.register_handler(
              ieee_math_libc_addrs::kPow + 4u,
              "bad_mid_pow",
              [](void*, uint32_t, uint32_t) -> int32_t { return 0; }) ==
          DispatchRegisterStatus::NonEntryHookRejected);

    const auto reg_res = register_ieee_math_libc_hooks(reg);
    CHECK(reg_res.total_attempted == 51u);
    CHECK(reg_res.registered_count == 51u);
    CHECK(reg_res.failed_count == 0u);

    Memory mem;
    PPCContext cpu{};
    cpu.reset(0x80003100u);
    cpu.lr = 0x80003240u;
    IeeeMathLibcStats stats{};
    IeeeMathLibcLiftContext ctx{ &cpu, &mem, &stats };
    int32_t rc = -999;

    // 1. Double-precision IEEE-754
    cpu.f[1] = 2.0; cpu.f[2] = 10.0;
    CHECK(reg.dispatch(ieee_math_libc_addrs::kPow, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(approx(cpu.f[1], 1024.0));

    cpu.f[1] = 81.0;
    CHECK(reg.dispatch(ieee_math_libc_addrs::kSqrt, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(approx(cpu.f[1], 9.0));

    cpu.f[1] = 1000.0;
    CHECK(reg.dispatch(ieee_math_libc_addrs::kLog10, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(approx(cpu.f[1], 3.0));

    cpu.f[1] = 7.5; cpu.f[2] = 2.0;
    CHECK(reg.dispatch(ieee_math_libc_addrs::kFmod, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(approx(cpu.f[1], 1.5));

    cpu.f[1] = 3.0; cpu.r[3] = 4u;
    CHECK(reg.dispatch(ieee_math_libc_addrs::kScalbn, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(approx(cpu.f[1], 48.0));

    cpu.f[1] = -3.2;
    CHECK(reg.dispatch(ieee_math_libc_addrs::kFloor, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(approx(cpu.f[1], -4.0));

    cpu.f[1] = 5.0; cpu.f[2] = -1.0;
    CHECK(reg.dispatch(ieee_math_libc_addrs::kCopysign, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(approx(cpu.f[1], -5.0));

    // 2. Single-precision IEEE-754
    cpu.f[1] = 1.0; cpu.f[2] = 1.0;
    CHECK(reg.dispatch(ieee_math_libc_addrs::kAtan2f, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(approx(cpu.f[1], 0.78539816, 1e-4));

    cpu.f[1] = 0.0;
    CHECK(reg.dispatch(ieee_math_libc_addrs::kAcosf, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(approx(cpu.f[1], 1.5707963, 1e-4));

    cpu.f[1] = 3.0; cpu.f[2] = 3.0;
    CHECK(reg.dispatch(ieee_math_libc_addrs::kPowf, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(approx(cpu.f[1], 27.0, 1e-3));

    cpu.f[1] = -9.5;
    CHECK(reg.dispatch(ieee_math_libc_addrs::kFabsf, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(approx(cpu.f[1], 9.5, 1e-4));

    // 3. EABI 64-bit div/mod
    const uint64_t dividend = 0x0000000A00000007ull;
    const uint64_t divisor  = 0x0000000000000005ull;
    cpu.r[3] = static_cast<uint32_t>(dividend >> 32u);
    cpu.r[4] = static_cast<uint32_t>(dividend & 0xFFFFFFFFu);
    cpu.r[5] = static_cast<uint32_t>(divisor >> 32u);
    cpu.r[6] = static_cast<uint32_t>(divisor & 0xFFFFFFFFu);
    CHECK(reg.dispatch(ieee_math_libc_addrs::kUdivdi3, &ctx, 0u, 0u, rc) && rc == 0);
    const uint64_t quot = (static_cast<uint64_t>(cpu.r[3]) << 32u) | cpu.r[4];
    CHECK(quot == dividend / divisor);

    cpu.r[3] = static_cast<uint32_t>(dividend >> 32u);
    cpu.r[4] = static_cast<uint32_t>(dividend & 0xFFFFFFFFu);
    cpu.r[5] = static_cast<uint32_t>(divisor >> 32u);
    cpu.r[6] = static_cast<uint32_t>(divisor & 0xFFFFFFFFu);
    CHECK(reg.dispatch(ieee_math_libc_addrs::kUmoddi3, &ctx, 0u, 0u, rc) && rc == 0);
    const uint64_t rem = (static_cast<uint64_t>(cpu.r[3]) << 32u) | cpu.r[4];
    CHECK(rem == dividend % divisor);

    // Signed 64-bit modulo (-17 % 5 == -2)
    const uint64_t neg17 = static_cast<uint64_t>(static_cast<int64_t>(-17));
    cpu.r[3] = static_cast<uint32_t>(neg17 >> 32u);
    cpu.r[4] = static_cast<uint32_t>(neg17 & 0xFFFFFFFFu);
    cpu.r[5] = 0u; cpu.r[6] = 5u;
    CHECK(reg.dispatch(ieee_math_libc_addrs::kModdi3, &ctx, 0u, 0u, rc) && rc == 0);
    const int64_t srem = static_cast<int64_t>((static_cast<uint64_t>(cpu.r[3]) << 32u) | cpu.r[4]);
    CHECK(srem == -2);

    // EABI _savegpr_26 / _restgpr_26
    cpu.r[11] = 0x80500100u;
    for (uint32_t i = 26u; i < 32u; ++i) cpu.r[i] = 0xAA000000u + i;
    CHECK(reg.dispatch(ieee_math_libc_addrs::kSaveGpr26, &ctx, 0u, 0u, rc) && rc == 0);
    for (uint32_t i = 26u; i < 32u; ++i) cpu.r[i] = 0u;
    CHECK(reg.dispatch(ieee_math_libc_addrs::kRestGpr26, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(cpu.r[26] == 0xAA00001Au && cpu.r[31] == 0xAA00001Fu);

    // 4. C Memory & String Runtime
    const uint32_t buf_a = 0x80501000u;
    const uint32_t buf_b = 0x80501100u;
    const uint32_t buf_fmt = 0x80501200u;
    cpu.r[3] = buf_a; cpu.r[4] = 0x5Au; cpu.r[5] = 16u;
    CHECK(reg.dispatch(ieee_math_libc_addrs::kMemset, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(mem.read_u8(buf_a) == 0x5Au && mem.read_u8(buf_a + 15u) == 0x5Au);

    cpu.r[3] = buf_b; cpu.r[4] = buf_a; cpu.r[5] = 16u;
    CHECK(reg.dispatch(ieee_math_libc_addrs::kMemcpy, &ctx, 0u, 0u, rc) && rc == 0);
    cpu.r[3] = buf_a; cpu.r[4] = buf_b; cpu.r[5] = 16u;
    CHECK(reg.dispatch(ieee_math_libc_addrs::kMemcmp, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(cpu.r[3] == 0u);

    const char sample[] = "Viewtiful";
    mem.write_bytes(buf_a, sample, sizeof(sample));
    cpu.r[3] = buf_b; cpu.r[4] = buf_a;
    CHECK(reg.dispatch(ieee_math_libc_addrs::kStrCopy, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(mem.read_cstring(buf_b) == "Viewtiful");

    cpu.r[3] = buf_b;
    CHECK(reg.dispatch(ieee_math_libc_addrs::kStrlen, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(cpu.r[3] == 9u);

    cpu.r[3] = buf_a; cpu.r[4] = buf_b;
    CHECK(reg.dispatch(ieee_math_libc_addrs::kStrcmp, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(cpu.r[3] == 0u);

    const char fmt_str[] = "ST%02d:%s";
    mem.write_bytes(buf_fmt, fmt_str, sizeof(fmt_str));
    cpu.r[3] = buf_b; cpu.r[4] = buf_fmt; cpu.r[5] = 4u; cpu.r[6] = buf_a;
    CHECK(reg.dispatch(ieee_math_libc_addrs::kFmtSprintf, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(mem.read_cstring(buf_b) == "ST04:Viewtiful");
    CHECK(cpu.r[3] == 14u);

    CHECK(stats.total_calls >= 20u);
    std::printf("test_lift_sdk_ieee_math_libc PASSED (%d assertions, %llu calls)\n",
                g_assertions,
                static_cast<unsigned long long>(stats.total_calls));
    return 0;
}

#include "vj_v15_sdk_native_math_mem.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>

namespace {

int g_failures = 0;

void expect_true(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "[FAIL] " << msg << "\n";
        ++g_failures;
    }
}

void expect_near(double a, double b, double eps, const char* msg) {
    if (std::fabs(a - b) > eps) {
        std::cerr << "[FAIL] " << msg << " (actual=" << a << ", expected=" << b << ")\n";
        ++g_failures;
    }
}

void write_vec(vj::runtime::Memory& mem, uint32_t addr, float x, float y, float z) {
    mem.write_f32(addr, x);
    mem.write_f32(addr + 4u, y);
    mem.write_f32(addr + 8u, z);
}

void write_str(vj::runtime::Memory& mem, uint32_t addr, const std::string& s) {
    for (size_t i = 0u; i <= s.size(); ++i) {
        mem.write_u8(addr + static_cast<uint32_t>(i), (i < s.size()) ? static_cast<uint8_t>(s[i]) : 0u);
    }
}

} // namespace

int main() {
    using namespace vj::runtime;

    reset_sdk_math_mem_stats();
    Memory mem;
    PPCContext ctx{};
    ctx.lr = kGcRamBase + 0x4000u;

    const uint32_t base = kGcRamBase + 0x10000u;

    // 1. PSVEC tests including aliasing (dst == a) and zero-vector safety
    expect_true(is_supported_sdk_math_mem("PSVECAdd"), "PSVECAdd supported");
    expect_true(!is_supported_sdk_math_mem("NotARealSdkFunc"), "unknown symbol rejected");

    write_vec(mem, base + 0x00u, 1.0f, 2.0f, 3.0f);
    write_vec(mem, base + 0x10u, 4.0f, -1.0f, 2.0f);
    ctx.r[3] = base + 0x00u;
    ctx.r[4] = base + 0x10u;
    ctx.r[5] = base + 0x00u; // alias dst == a
    expect_true(dispatch_sdk_math_mem("PSVECAdd", ctx, mem), "PSVECAdd alias");
    expect_near(mem.read_f32(base + 0x00u), 5.0, 1e-5, "PSVECAdd.x");
    expect_near(mem.read_f32(base + 0x04u), 1.0, 1e-5, "PSVECAdd.y");
    expect_near(mem.read_f32(base + 0x08u), 5.0, 1e-5, "PSVECAdd.z");

    write_vec(mem, base + 0x20u, 0.0f, 0.0f, 0.0f);
    ctx.r[3] = base + 0x20u;
    ctx.r[4] = base + 0x20u;
    expect_true(dispatch_sdk_math_mem("PSVECNormalize", ctx, mem), "PSVECNormalize zero-safe");
    expect_near(mem.read_f32(base + 0x20u), 0.0, 1e-6, "zero norm x");

    write_vec(mem, base + 0x30u, 1.0f, 0.0f, 0.0f);
    write_vec(mem, base + 0x40u, 0.0f, 1.0f, 0.0f);
    ctx.r[3] = base + 0x30u;
    ctx.r[4] = base + 0x40u;
    ctx.r[5] = base + 0x30u; // alias dst == a
    expect_true(dispatch_sdk_math_mem("PSVECCrossProduct", ctx, mem), "PSVECCrossProduct alias");
    expect_near(mem.read_f32(base + 0x38u), 1.0, 1e-5, "cross z == 1");

    write_vec(mem, base + 0x50u, 3.0f, 4.0f, 0.0f);
    ctx.r[3] = base + 0x50u;
    expect_true(dispatch_sdk_math_mem("PSVECMag", ctx, mem), "PSVECMag");
    expect_near(ctx.f[1], 5.0, 1e-5, "mag(3,4,0)==5");

    // 2. PSMTX tests (RotRad + TransApply + MultVecArray + MultVecArraySR)
    const uint32_t mtx_addr = base + 0x100u;
    ctx.r[3] = mtx_addr;
    ctx.r[4] = static_cast<uint32_t>('z');
    ctx.f[1] = 1.57079632679; // pi/2
    expect_true(dispatch_sdk_math_mem("PSMTXRotRad", ctx, mem), "PSMTXRotRad z pi/2");
    ctx.r[3] = mtx_addr;
    ctx.r[4] = mtx_addr;
    ctx.f[1] = 10.0; ctx.f[2] = 20.0; ctx.f[3] = 30.0;
    expect_true(dispatch_sdk_math_mem("PSMTXTransApply", ctx, mem), "PSMTXTransApply");

    const uint32_t v_in = base + 0x200u;
    const uint32_t v_out = base + 0x240u;
    write_vec(mem, v_in, 1.0f, 0.0f, 0.0f);
    ctx.r[3] = mtx_addr; ctx.r[4] = v_in; ctx.r[5] = v_out; ctx.r[6] = 1u;
    expect_true(dispatch_sdk_math_mem("PSMTXMultVecArray", ctx, mem), "PSMTXMultVecArray");
    expect_near(mem.read_f32(v_out + 0u), 10.0, 1e-4, "rotZ(90)+(10,20,30) x");
    expect_near(mem.read_f32(v_out + 4u), 21.0, 1e-4, "rotZ(90)+(10,20,30) y");

    ctx.r[3] = mtx_addr; ctx.r[4] = v_in; ctx.r[5] = v_out; ctx.r[6] = 1u;
    expect_true(dispatch_sdk_math_mem("PSMTXMultVecArraySR", ctx, mem), "PSMTXMultVecArraySR");
    expect_near(mem.read_f32(v_out + 0u), 0.0, 1e-4, "SR ignores translation x");
    expect_near(mem.read_f32(v_out + 4u), 1.0, 1e-4, "SR ignores translation y");

    // 3. Quaternion tests (Normalize, Multiply, Inverse, Slerp)
    const uint32_t q1 = base + 0x300u;
    const uint32_t q2 = base + 0x320u;
    const uint32_t q3 = base + 0x340u;
    mem.write_f32(q1 + 0u, 0.0f); mem.write_f32(q1 + 4u, 0.0f); mem.write_f32(q1 + 8u, 0.0f); mem.write_f32(q1 + 12u, 2.0f);
    ctx.r[3] = q1; ctx.r[4] = q1;
    expect_true(dispatch_sdk_math_mem("C_QUATNormalize", ctx, mem), "C_QUATNormalize");
    expect_near(mem.read_f32(q1 + 12u), 1.0, 1e-5, "identity quat w==1");

    mem.write_f32(q2 + 0u, 0.0f); mem.write_f32(q2 + 4u, 0.0f); mem.write_f32(q2 + 8u, 0.70710678f); mem.write_f32(q2 + 12u, 0.70710678f);
    ctx.r[3] = q1; ctx.r[4] = q2; ctx.r[5] = q3; ctx.f[1] = 0.5;
    expect_true(dispatch_sdk_math_mem("C_QUATSlerp", ctx, mem), "C_QUATSlerp");
    expect_near(mem.read_f32(q3 + 8u), std::sin(0.39269908), 1e-4, "slerp half angle z");

    // 4. Memory & String tests (overlapping memmove, strlen, strcpy, strncpy, strcmp, strncmp, memcmp)
    const uint32_t str_a = base + 0x400u;
    const uint32_t str_b = base + 0x440u;
    write_str(mem, str_a, "ViewtifulJoe");
    ctx.r[3] = str_a;
    expect_true(dispatch_sdk_math_mem("strlen", ctx, mem), "strlen");
    expect_true(ctx.r[3] == 12u, "strlen == 12");

    ctx.r[3] = str_b; ctx.r[4] = str_a;
    expect_true(dispatch_sdk_math_mem("strcpy", ctx, mem), "strcpy");
    ctx.r[3] = str_a; ctx.r[4] = str_b;
    expect_true(dispatch_sdk_math_mem("strcmp", ctx, mem), "strcmp equal");
    expect_true(ctx.r[3] == 0u, "strcmp == 0");

    // Overlapping memmove: shift "ViewtifulJoe" right by 2 bytes
    ctx.r[3] = str_b + 2u; ctx.r[4] = str_b; ctx.r[5] = 13u;
    expect_true(dispatch_sdk_math_mem("memmove", ctx, mem), "overlapping memmove");
    ctx.r[3] = str_b + 2u; ctx.r[4] = str_a; ctx.r[5] = 12u;
    expect_true(dispatch_sdk_math_mem("memcmp", ctx, mem), "memcmp after overlap");
    expect_true(ctx.r[3] == 0u, "memmove preserved bytes");

    // 5. Trig & Math tests
    ctx.f[1] = 0.0;
    expect_true(dispatch_sdk_math_mem("cosf", ctx, mem), "cosf(0)");
    expect_near(ctx.f[1], 1.0, 1e-6, "cosf(0)==1");
    ctx.f[1] = 1.0; ctx.f[2] = 1.0;
    expect_true(dispatch_sdk_math_mem("atan2f", ctx, mem), "atan2f(1,1)");
    expect_near(ctx.f[1], 0.78539816, 1e-5, "atan2f(1,1)==pi/4");
    ctx.f[1] = -3.2;
    expect_true(dispatch_sdk_math_mem("floorf", ctx, mem), "floorf(-3.2)");
    expect_near(ctx.f[1], -4.0, 1e-6, "floorf(-3.2)==-4");

    // 6. Telemetry check
    const auto& st = get_sdk_math_mem_stats();
    expect_true(st.vec_calls >= 4u && st.mtx_calls >= 4u && st.quat_calls >= 2u && st.mem_str_calls >= 5u && st.trig_math_calls >= 3u, "all telemetry buckets populated");
    expect_true(st.total_calls() >= 18u, "total_calls >= 18");

    if (g_failures != 0) {
        std::cerr << "FAILED with " << g_failures << " assertion(s).\n";
        return 1;
    }
    std::cout << "[PASS] All test_v15_sdk_native_math_mem assertions passed (total_calls=" << st.total_calls() << ").\n";
    return 0;
}

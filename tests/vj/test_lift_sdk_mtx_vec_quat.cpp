#include "decompiled/vj_lift_sdk_mtx_vec_quat.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>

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

bool approx(float a, float b, float eps = 1e-4f) {
    return std::fabs(a - b) <= eps;
}

} // namespace

int main() {
    using namespace vj::decompiled;
    using namespace vj::runtime;

    DecompDispatchRegistry reg(0x80003100u, 0x801F6760u);
    size_t sym_count = 0u;
    const MtxVecQuatVerifiedSymbolEntry* syms = mtx_vec_quat_verified_symbols(sym_count);
    CHECK(sym_count == 24u);

    for (size_t i = 0u; i < sym_count; ++i) {
        CHECK(reg.register_known_entry_point(syms[i].ppc_va, syms[i].symbol_name));
    }

    // Reject non-entry offset
    CHECK(reg.register_handler(
              mtx_vec_quat_addrs::kPSMTXConcat + 4u,
              "bad_offset",
              [](void*, uint32_t, uint32_t) -> int32_t { return 0; }) ==
          DispatchRegisterStatus::NonEntryHookRejected);

    const auto reg_res = register_mtx_vec_quat_hooks(reg);
    CHECK(reg_res.total_attempted == 24u);
    CHECK(reg_res.registered_count == 24u);
    CHECK(reg_res.failed_count == 0u);

    Memory mem;
    PPCContext cpu{};
    cpu.reset(0x80003100u);
    cpu.lr = 0x80003200u;
    MtxVecQuatStats stats{};
    MtxVecQuatLiftContext ctx{ &cpu, &mem, &stats };
    int32_t rc = -999;

    const uint32_t m_a = 0x80400000u;
    const uint32_t m_b = 0x80400040u;
    const uint32_t m_c = 0x80400080u;
    const uint32_t m_inv = 0x804000C0u;
    const uint32_t m_44 = 0x80400100u;

    // 1. PSMTXIdentity + PSMTXTrans + PSMTXScale + PSMTXConcat + PSMTXInverse
    cpu.r[3] = m_a;
    CHECK(reg.dispatch(mtx_vec_quat_addrs::kPSMTXIdentity, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(approx(mem.read_f32(m_a + 0u), 1.0f) && approx(mem.read_f32(m_a + 20u), 1.0f));

    cpu.r[3] = m_a; cpu.f[1] = 10.0; cpu.f[2] = -5.0; cpu.f[3] = 2.0;
    CHECK(reg.dispatch(mtx_vec_quat_addrs::kPSMTXTrans, &ctx, 0u, 0u, rc) && rc == 0);
    cpu.r[3] = m_b; cpu.f[1] = 2.0; cpu.f[2] = 3.0; cpu.f[3] = 4.0;
    CHECK(reg.dispatch(mtx_vec_quat_addrs::kPSMTXScale, &ctx, 0u, 0u, rc) && rc == 0);
    cpu.r[3] = m_a; cpu.r[4] = m_b; cpu.r[5] = m_c;
    CHECK(reg.dispatch(mtx_vec_quat_addrs::kPSMTXConcat, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(approx(mem.read_f32(m_c + 0u), 2.0f) && approx(mem.read_f32(m_c + 12u), 10.0f));

    cpu.r[3] = m_c; cpu.r[4] = m_inv;
    CHECK(reg.dispatch(mtx_vec_quat_addrs::kPSMTXInverse, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(cpu.r[3] == 1u);
    CHECK(approx(mem.read_f32(m_inv + 0u), 0.5f) && approx(mem.read_f32(m_inv + 12u), -5.0f));

    // Singular inverse returns r3 == 0
    mem.zero_range(m_a, 48u);
    cpu.r[3] = m_a; cpu.r[4] = m_inv;
    CHECK(reg.dispatch(mtx_vec_quat_addrs::kPSMTXInverse, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(cpu.r[3] == 0u && stats.singular_inverts == 1u);

    // 2. PSMTXRotTrig + PSMTXTranspose + PSMTXReorder
    cpu.r[3] = m_a; cpu.r[4] = static_cast<uint32_t>('z'); cpu.f[1] = 1.0; cpu.f[2] = 0.0;
    CHECK(reg.dispatch(mtx_vec_quat_addrs::kPSMTXRotTrig, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(approx(mem.read_f32(m_a + 4u), -1.0f) && approx(mem.read_f32(m_a + 16u), 1.0f));

    cpu.r[3] = m_a; cpu.r[4] = m_b;
    CHECK(reg.dispatch(mtx_vec_quat_addrs::kPSMTXTranspose, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(approx(mem.read_f32(m_b + 4u), 1.0f) && approx(mem.read_f32(m_b + 16u), -1.0f));

    cpu.r[3] = m_a; cpu.r[4] = m_b;
    CHECK(reg.dispatch(mtx_vec_quat_addrs::kPSMTXReorder, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(approx(mem.read_f32(m_b + 4u), 1.0f)); // col 0, row 1

    // 3. PSMTXMultVec & PSMTXMultVecSR
    const uint32_t v_a = 0x80400200u;
    const uint32_t v_b = 0x80400210u;
    const uint32_t v_c = 0x80400220u;
    mem.write_f32(v_a + 0u, 1.0f); mem.write_f32(v_a + 4u, 2.0f); mem.write_f32(v_a + 8u, 3.0f);
    cpu.r[3] = m_c; cpu.r[4] = v_a; cpu.r[5] = v_b;
    CHECK(reg.dispatch(mtx_vec_quat_addrs::kPSMTXMultVec, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(approx(mem.read_f32(v_b + 0u), 12.0f) && approx(mem.read_f32(v_b + 4u), 1.0f) && approx(mem.read_f32(v_b + 8u), 14.0f));

    cpu.r[3] = m_c; cpu.r[4] = v_a; cpu.r[5] = v_b;
    CHECK(reg.dispatch(mtx_vec_quat_addrs::kPSMTXMultVecSR, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(approx(mem.read_f32(v_b + 0u), 2.0f) && approx(mem.read_f32(v_b + 4u), 6.0f) && approx(mem.read_f32(v_b + 8u), 12.0f));

    // 4. C_MTXPerspective, C_MTXOrtho, C_MTXLookAt, C_MTXLightPerspective
    cpu.r[3] = m_44; cpu.f[1] = 90.0; cpu.f[2] = 1.3333334; cpu.f[3] = 1.0; cpu.f[4] = 100.0;
    CHECK(reg.dispatch(mtx_vec_quat_addrs::kCMTXPerspective, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(approx(mem.read_f32(m_44 + 20u), 1.0f) && approx(mem.read_f32(m_44 + 56u), -1.0f));

    cpu.r[3] = m_44; cpu.f[1] = 480.0; cpu.f[2] = 0.0; cpu.f[3] = 0.0; cpu.f[4] = 640.0; cpu.f[5] = 0.0; cpu.f[6] = 1.0;
    CHECK(reg.dispatch(mtx_vec_quat_addrs::kCMTXOrtho, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(approx(mem.read_f32(m_44 + 0u), 2.0f / 640.0f) && approx(mem.read_f32(m_44 + 60u), 1.0f));

    mem.write_f32(v_a + 0u, 0.0f); mem.write_f32(v_a + 4u, 0.0f); mem.write_f32(v_a + 8u, 10.0f);
    mem.write_f32(v_b + 0u, 0.0f); mem.write_f32(v_b + 4u, 1.0f); mem.write_f32(v_b + 8u, 0.0f);
    mem.write_f32(v_c + 0u, 0.0f); mem.write_f32(v_c + 4u, 0.0f); mem.write_f32(v_c + 8u, 0.0f);
    cpu.r[3] = m_a; cpu.r[4] = v_a; cpu.r[5] = v_b; cpu.r[6] = v_c;
    CHECK(reg.dispatch(mtx_vec_quat_addrs::kCMTXLookAt, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(approx(mem.read_f32(m_a + 44u), -10.0f));

    cpu.r[3] = m_a; cpu.f[1] = 60.0; cpu.f[2] = 1.3333334; cpu.f[3] = 0.5; cpu.f[4] = -0.5; cpu.f[5] = 0.5; cpu.f[6] = 0.5;
    CHECK(reg.dispatch(mtx_vec_quat_addrs::kCMTXLightPerspective, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(approx(mem.read_f32(m_a + 40u), -1.0f));

    // 5. vec.o (Add, Subtract, Scale, Normalize, Mag, Dot, Cross)
    mem.write_f32(v_a + 0u, 3.0f); mem.write_f32(v_a + 4u, 4.0f); mem.write_f32(v_a + 8u, 0.0f);
    mem.write_f32(v_b + 0u, 1.0f); mem.write_f32(v_b + 4u, 2.0f); mem.write_f32(v_b + 8u, 3.0f);
    cpu.r[3] = v_a; cpu.r[4] = v_b; cpu.r[5] = v_c;
    CHECK(reg.dispatch(mtx_vec_quat_addrs::kPSVECAdd, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(approx(mem.read_f32(v_c + 0u), 4.0f) && approx(mem.read_f32(v_c + 4u), 6.0f) && approx(mem.read_f32(v_c + 8u), 3.0f));

    cpu.r[3] = v_a; cpu.r[4] = v_b; cpu.r[5] = v_c;
    CHECK(reg.dispatch(mtx_vec_quat_addrs::kPSVECSubtract, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(approx(mem.read_f32(v_c + 0u), 2.0f) && approx(mem.read_f32(v_c + 8u), -3.0f));

    cpu.r[3] = v_a; cpu.r[4] = v_c; cpu.f[1] = 2.0;
    CHECK(reg.dispatch(mtx_vec_quat_addrs::kPSVECScale, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(approx(mem.read_f32(v_c + 0u), 6.0f) && approx(mem.read_f32(v_c + 4u), 8.0f));

    cpu.r[3] = v_a;
    CHECK(reg.dispatch(mtx_vec_quat_addrs::kPSVECMag, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(approx(static_cast<float>(cpu.f[1]), 5.0f));

    cpu.r[3] = v_a; cpu.r[4] = v_c;
    CHECK(reg.dispatch(mtx_vec_quat_addrs::kPSVECNormalize, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(approx(mem.read_f32(v_c + 0u), 0.6f) && approx(mem.read_f32(v_c + 4u), 0.8f));

    cpu.r[3] = v_a; cpu.r[4] = v_b;
    CHECK(reg.dispatch(mtx_vec_quat_addrs::kPSVECDotProduct, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(approx(static_cast<float>(cpu.f[1]), 11.0f));

    mem.write_f32(v_a + 0u, 1.0f); mem.write_f32(v_a + 4u, 0.0f); mem.write_f32(v_a + 8u, 0.0f);
    mem.write_f32(v_b + 0u, 0.0f); mem.write_f32(v_b + 4u, 1.0f); mem.write_f32(v_b + 8u, 0.0f);
    cpu.r[3] = v_a; cpu.r[4] = v_b; cpu.r[5] = v_c;
    CHECK(reg.dispatch(mtx_vec_quat_addrs::kPSVECCrossProduct, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(approx(mem.read_f32(v_c + 8u), 1.0f));

    // 6. quat.o (C_QUATMtx -> PSMTXQuat roundtrip + C_QUATSlerp)
    const uint32_t q_a = 0x80400300u;
    const uint32_t q_b = 0x80400310u;
    const uint32_t q_c = 0x80400320u;
    cpu.r[3] = m_a; cpu.r[4] = static_cast<uint32_t>('y'); cpu.f[1] = 1.0; cpu.f[2] = 0.0;
    CHECK(reg.dispatch(mtx_vec_quat_addrs::kPSMTXRotTrig, &ctx, 0u, 0u, rc) && rc == 0);
    cpu.r[3] = q_a; cpu.r[4] = m_a;
    CHECK(reg.dispatch(mtx_vec_quat_addrs::kCQUATMtx, &ctx, 0u, 0u, rc) && rc == 0);
    cpu.r[3] = m_b; cpu.r[4] = q_a;
    CHECK(reg.dispatch(mtx_vec_quat_addrs::kPSMTXQuat, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(approx(mem.read_f32(m_b + 8u), 1.0f) && approx(mem.read_f32(m_b + 32u), -1.0f));

    // Identity quat -> 90 deg Y quat slerp at t=0.5 => 45 deg Y (w = cos(22.5 deg) ~= 0.92388)
    mem.write_f32(q_b + 0u, 0.0f); mem.write_f32(q_b + 4u, 0.0f); mem.write_f32(q_b + 8u, 0.0f); mem.write_f32(q_b + 12u, 1.0f);
    cpu.r[3] = q_b; cpu.r[4] = q_a; cpu.r[5] = q_c; cpu.f[1] = 0.5;
    CHECK(reg.dispatch(mtx_vec_quat_addrs::kCQUATSlerp, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(approx(mem.read_f32(q_c + 12u), 0.92388f, 1e-3f));

    CHECK(stats.total_calls >= 24u);
    std::printf("test_lift_sdk_mtx_vec_quat PASSED (%d assertions, %llu calls)\n",
                g_assertions,
                static_cast<unsigned long long>(stats.total_calls));
    return 0;
}

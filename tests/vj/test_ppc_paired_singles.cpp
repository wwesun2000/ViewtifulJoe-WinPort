#include "vj_ppc_runtime.hpp"

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

using namespace vj::runtime;

namespace {

int g_passed = 0;

void check(bool cond, const char* expr, int line) {
    if (!cond) {
        std::fprintf(stderr, "ASSERTION FAILED at line %d: %s\n", line, expr);
        std::exit(1);
    }
    ++g_passed;
}

#define VJ_ASSERT(expr) check((expr), #expr, __LINE__)

bool near_f32(float a, float b, float eps = 1e-5f) noexcept {
    return std::fabs(a - b) <= eps;
}

bool near_f64(double a, double b, double eps = 1e-9) noexcept {
    return std::fabs(a - b) <= eps;
}

constexpr uint32_t enc_d(uint32_t op, uint32_t rd, uint32_t ra, int32_t imm16) noexcept {
    return (op << 26u) | ((rd & 31u) << 21u) | ((ra & 31u) << 16u) | (static_cast<uint32_t>(imm16) & 0xFFFFu);
}

constexpr uint32_t enc_x(uint32_t op, uint32_t rd, uint32_t ra, uint32_t rb, uint32_t xo10, uint32_t rc = 0u) noexcept {
    return (op << 26u) | ((rd & 31u) << 21u) | ((ra & 31u) << 16u) | ((rb & 31u) << 11u) | ((xo10 & 0x3FFu) << 1u) | (rc & 1u);
}

constexpr uint32_t enc_a(uint32_t op, uint32_t rd, uint32_t ra, uint32_t rb, uint32_t rc_reg, uint32_t xo5, uint32_t rc = 0u) noexcept {
    return (op << 26u) | ((rd & 31u) << 21u) | ((ra & 31u) << 16u) | ((rb & 31u) << 11u) | ((rc_reg & 31u) << 6u) | ((xo5 & 31u) << 1u) | (rc & 1u);
}

constexpr uint32_t enc_psq(uint32_t op, uint32_t frd, uint32_t ra, bool w, uint32_t gqr_i, int32_t d12) noexcept {
    return (op << 26u) | ((frd & 31u) << 21u) | ((ra & 31u) << 16u) | (w ? (1u << 15u) : 0u) | ((gqr_i & 7u) << 12u) | (static_cast<uint32_t>(d12) & 0xFFFu);
}

constexpr uint32_t enc_psqx(uint32_t frd, uint32_t ra, uint32_t rb, bool w, uint32_t gqr_i, uint32_t xo6) noexcept {
    return (4u << 26u) | ((frd & 31u) << 21u) | ((ra & 31u) << 16u) | ((rb & 31u) << 11u) | (w ? (1u << 10u) : 0u) | ((gqr_i & 7u) << 7u) | ((xo6 & 0x3Fu) << 1u);
}

StepStatus exec_single(PpcInterpreter& interp, PPCContext& ctx, Memory& mem, uint32_t insn) {
    constexpr uint32_t kCodeAddr = 0x80010000u;
    mem.write_u32(kCodeAddr, insn);
    ctx.pc = kCodeAddr;
    uint32_t fetched = 0u;
    return interp.step_one(ctx, mem, fetched);
}

void test_gqr_and_psq_load_store_update() {
    Memory mem;
    PPCContext ctx;
    PpcInterpreter interp;
    ctx.reset(0x80010000u);

    constexpr uint32_t kBuf = 0x80020000u;

    // 1. GQR encoding & decoding
    const uint32_t gqr_u8 = PPCContext::encode_gqr(4, 4u, 4, 4u);
    VJ_ASSERT(gqr_u8 == 0x04040404u);
    VJ_ASSERT(PPCContext::decode_gqr_scale6(0x3Cu) == -4);
    VJ_ASSERT(PPCContext::decode_gqr_scale6(0x06u) == 6);
    VJ_ASSERT(PPCContext::gqr_elem_size(0u) == 4u);
    VJ_ASSERT(PPCContext::gqr_elem_size(4u) == 1u);
    VJ_ASSERT(PPCContext::gqr_elem_size(5u) == 2u);
    VJ_ASSERT(PPCContext::gqr_elem_size(6u) == 1u);
    VJ_ASSERT(PPCContext::gqr_elem_size(7u) == 2u);

    // 2. psq_stu (op 61) + psq_lu (op 57) with GQR6 = U8 scale 4 (W=0)
    ctx.gqr[6] = gqr_u8;
    ctx.r[3]   = kBuf;
    ctx.ps0[1] = 1.5f;  // * 16 = 24
    ctx.ps1[1] = 20.0f; // * 16 = 320 -> clamp 255
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_psq(61u, 1u, 3u, false, 6u, 8)) == StepStatus::Ok);
    VJ_ASSERT(ctx.r[3] == kBuf + 8u);
    VJ_ASSERT(mem.read_u8(kBuf + 8u) == 24u);
    VJ_ASSERT(mem.read_u8(kBuf + 9u) == 255u);

    ctx.r[4] = kBuf;
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_psq(57u, 2u, 4u, false, 6u, 8)) == StepStatus::Ok);
    VJ_ASSERT(ctx.r[4] == kBuf + 8u);
    VJ_ASSERT(near_f32(ctx.ps0[2], 1.5f));
    VJ_ASSERT(near_f32(ctx.ps1[2], 255.0f / 16.0f));
    VJ_ASSERT(near_f64(ctx.f[2], static_cast<double>(ctx.ps0[2])));

    // 3. psq_stu / psq_lu with W=1 (single element; ps1 must load as 1.0f; second byte untouched)
    mem.write_u8(kBuf + 17u, 0xAAu);
    ctx.r[3]   = kBuf + 8u;
    ctx.ps0[1] = -5.0f; // U8 clamp -> 0
    ctx.ps1[1] = 7.0f;
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_psq(61u, 1u, 3u, true, 6u, 8)) == StepStatus::Ok);
    VJ_ASSERT(ctx.r[3] == kBuf + 16u);
    VJ_ASSERT(mem.read_u8(kBuf + 16u) == 0u);
    VJ_ASSERT(mem.read_u8(kBuf + 17u) == 0xAAu);

    ctx.r[4] = kBuf + 8u;
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_psq(57u, 5u, 4u, true, 6u, 8)) == StepStatus::Ok);
    VJ_ASSERT(ctx.r[4] == kBuf + 16u);
    VJ_ASSERT(ctx.ps0[5] == 0.0f && ctx.ps1[5] == 1.0f);

    // 4. S8 with scale 2 + NaN -> -128 via psq_st (op 60) / psq_l (op 56) with negative d12 (-4)
    ctx.gqr[2] = PPCContext::encode_gqr(2, 6u, 2, 6u);
    ctx.r[3]   = kBuf + 36u;
    ctx.ps0[6] = -10.75f; // * 4 = -43
    ctx.ps1[6] = std::numeric_limits<float>::quiet_NaN(); // -> -128
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_psq(60u, 6u, 3u, false, 2u, -4)) == StepStatus::Ok);
    VJ_ASSERT(ctx.r[3] == kBuf + 36u); // non-update form keeps r3 unchanged
    VJ_ASSERT(mem.read_s8(kBuf + 32u) == -43);
    VJ_ASSERT(mem.read_s8(kBuf + 33u) == -128);
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_psq(56u, 7u, 3u, false, 2u, -4)) == StepStatus::Ok);
    VJ_ASSERT(near_f32(ctx.ps0[7], -10.75f));
    VJ_ASSERT(near_f32(ctx.ps1[7], -32.0f));

    // 5. U16 scale 8 + S16 scale 12 via psq_stux / psq_lux (op 4 xo6=39 / 38)
    ctx.gqr[3] = PPCContext::encode_gqr(8, 5u, 8, 5u);
    ctx.r[5] = kBuf + 64u;
    ctx.r[6] = 4u;
    ctx.ps0[8] = 128.5f; // * 256 = 32896
    ctx.ps1[8] = std::numeric_limits<float>::quiet_NaN(); // -> 0
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_psqx(8u, 5u, 6u, false, 3u, 39u)) == StepStatus::Ok);
    VJ_ASSERT(ctx.r[5] == kBuf + 68u);
    VJ_ASSERT(mem.read_u16(kBuf + 68u) == 32896u);
    VJ_ASSERT(mem.read_u16(kBuf + 70u) == 0u);

    ctx.gqr[4] = PPCContext::encode_gqr(12, 7u, 12, 7u);
    ctx.r[5] = kBuf + 80u;
    ctx.r[6] = 0u;
    ctx.ps0[9] = 9.0f; // * 4096 = 36864 -> clamp 32767
    ctx.ps1[9] = std::numeric_limits<float>::quiet_NaN(); // -> -32768
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_psqx(9u, 5u, 6u, false, 4u, 7u)) == StepStatus::Ok);
    VJ_ASSERT(mem.read_s16(kBuf + 80u) == 32767);
    VJ_ASSERT(mem.read_s16(kBuf + 82u) == -32768);
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_psqx(10u, 5u, 6u, false, 4u, 38u)) == StepStatus::Ok);
    VJ_ASSERT(near_f32(ctx.ps0[10], 32767.0f / 4096.0f));
    VJ_ASSERT(near_f32(ctx.ps1[10], -8.0f));

    // 6. GQR0 float32 fast path (psq_st / psq_l)
    ctx.gqr[0] = 0u;
    ctx.r[3]   = kBuf + 96u;
    ctx.ps0[11] = -3.25f;
    ctx.ps1[11] = 6.75f;
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_psq(60u, 11u, 3u, false, 0u, 0)) == StepStatus::Ok);
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_psq(56u, 12u, 3u, false, 0u, 0)) == StepStatus::Ok);
    VJ_ASSERT(ctx.ps0[12] == -3.25f && ctx.ps1[12] == 6.75f);
}

void test_paired_singles_alu_instructions() {
    Memory mem;
    PPCContext ctx;
    PpcInterpreter interp;
    ctx.reset(0x80010000u);

    ctx.ps0[1] = 1.0f; ctx.ps1[1] = 2.0f;
    ctx.ps0[2] = 3.0f; ctx.ps1[2] = 4.0f;
    ctx.ps0[3] = 5.0f; ctx.ps1[3] = 6.0f;

    // ps_merge00 / 01 / 10 / 11
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_x(4u, 10u, 1u, 2u, 528u)) == StepStatus::Ok);
    VJ_ASSERT(ctx.ps0[10] == 1.0f && ctx.ps1[10] == 3.0f);
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_x(4u, 11u, 1u, 2u, 560u)) == StepStatus::Ok);
    VJ_ASSERT(ctx.ps0[11] == 1.0f && ctx.ps1[11] == 4.0f);
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_x(4u, 12u, 1u, 2u, 592u)) == StepStatus::Ok);
    VJ_ASSERT(ctx.ps0[12] == 2.0f && ctx.ps1[12] == 3.0f);
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_x(4u, 13u, 1u, 2u, 624u)) == StepStatus::Ok);
    VJ_ASSERT(ctx.ps0[13] == 2.0f && ctx.ps1[13] == 4.0f);

    // ps_sum0 (xo5=10), ps_sum1 (xo5=11)
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_a(4u, 14u, 1u, 2u, 3u, 10u)) == StepStatus::Ok);
    VJ_ASSERT(ctx.ps0[14] == 5.0f && ctx.ps1[14] == 6.0f);
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_a(4u, 15u, 1u, 2u, 3u, 11u)) == StepStatus::Ok);
    VJ_ASSERT(ctx.ps0[15] == 5.0f && ctx.ps1[15] == 5.0f);

    // ps_muls0 (12), ps_muls1 (13), ps_add (21), ps_sub (20), ps_mul (25)
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_a(4u, 16u, 1u, 0u, 3u, 12u)) == StepStatus::Ok);
    VJ_ASSERT(ctx.ps0[16] == 5.0f && ctx.ps1[16] == 10.0f);
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_a(4u, 17u, 1u, 0u, 3u, 13u)) == StepStatus::Ok);
    VJ_ASSERT(ctx.ps0[17] == 6.0f && ctx.ps1[17] == 12.0f);
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_a(4u, 18u, 1u, 2u, 0u, 21u)) == StepStatus::Ok);
    VJ_ASSERT(ctx.ps0[18] == 4.0f && ctx.ps1[18] == 6.0f);
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_a(4u, 19u, 2u, 1u, 0u, 20u)) == StepStatus::Ok);
    VJ_ASSERT(ctx.ps0[19] == 2.0f && ctx.ps1[19] == 2.0f);
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_a(4u, 20u, 1u, 0u, 2u, 25u)) == StepStatus::Ok);
    VJ_ASSERT(ctx.ps0[20] == 3.0f && ctx.ps1[20] == 8.0f);

    // ps_madds0 (14) FMA precision test
    const float a_val = std::bit_cast<float>(0x3F800001u);
    const float c_val = std::bit_cast<float>(0x3F7FFFFFu);
    ctx.ps0[4] = a_val; ctx.ps1[4] = 3.0f;
    ctx.ps0[5] = c_val; ctx.ps1[5] = 99.0f;
    ctx.ps0[6] = -1.0f; ctx.ps1[6] = 1.5f;
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_a(4u, 21u, 4u, 6u, 5u, 14u)) == StepStatus::Ok);
    const float exp0 = static_cast<float>(std::fma(static_cast<double>(a_val), static_cast<double>(c_val), -1.0));
    const float exp1 = static_cast<float>(std::fma(3.0, static_cast<double>(c_val), 1.5));
    VJ_ASSERT(std::bit_cast<uint32_t>(ctx.ps0[21]) == std::bit_cast<uint32_t>(exp0));
    VJ_ASSERT(std::bit_cast<uint32_t>(ctx.ps1[21]) == std::bit_cast<uint32_t>(exp1));

    // ps_madds1 (15), ps_msub (28), ps_madd (29), ps_nmsub (30), ps_nmadd (31)
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_a(4u, 22u, 1u, 2u, 3u, 15u)) == StepStatus::Ok);
    VJ_ASSERT(ctx.ps0[22] == 9.0f && ctx.ps1[22] == 16.0f);
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_a(4u, 23u, 1u, 2u, 3u, 28u)) == StepStatus::Ok);
    VJ_ASSERT(ctx.ps0[23] == 2.0f && ctx.ps1[23] == 8.0f);
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_a(4u, 24u, 1u, 2u, 3u, 29u)) == StepStatus::Ok);
    VJ_ASSERT(ctx.ps0[24] == 8.0f && ctx.ps1[24] == 16.0f);
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_a(4u, 25u, 1u, 2u, 3u, 30u)) == StepStatus::Ok);
    VJ_ASSERT(ctx.ps0[25] == -2.0f && ctx.ps1[25] == -8.0f);
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_a(4u, 26u, 1u, 2u, 3u, 31u)) == StepStatus::Ok);
    VJ_ASSERT(ctx.ps0[26] == -8.0f && ctx.ps1[26] == -16.0f);

    // ps_neg (40), ps_mr (72), ps_abs (264), ps_nabs (136), ps_sel (23), ps_cmpu0 (0)
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_x(4u, 27u, 0u, 1u, 40u)) == StepStatus::Ok);
    VJ_ASSERT(ctx.ps0[27] == -1.0f && ctx.ps1[27] == -2.0f);
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_x(4u, 28u, 0u, 27u, 264u)) == StepStatus::Ok);
    VJ_ASSERT(ctx.ps0[28] == 1.0f && ctx.ps1[28] == 2.0f);
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_x(4u, 29u, 0u, 28u, 136u)) == StepStatus::Ok);
    VJ_ASSERT(ctx.ps0[29] == -1.0f && ctx.ps1[29] == -2.0f);
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_x(4u, 30u, 0u, 2u, 72u)) == StepStatus::Ok);
    VJ_ASSERT(ctx.ps0[30] == 3.0f && ctx.ps1[30] == 4.0f);

    ctx.ps0[7] = -0.0f; ctx.ps1[7] = std::numeric_limits<float>::quiet_NaN();
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_a(4u, 31u, 7u, 2u, 3u, 23u)) == StepStatus::Ok);
    VJ_ASSERT(ctx.ps0[31] == 5.0f && ctx.ps1[31] == 4.0f);

    VJ_ASSERT(exec_single(interp, ctx, mem, enc_x(4u, 4u << 2u, 1u, 2u, 0u)) == StepStatus::Ok);
    VJ_ASSERT(ctx.cr[4] == 0x8u); // 1.0 < 3.0

    // dcbz_l (op 4, xo10=1014) zeroes 32-byte aligned block
    constexpr uint32_t kLc = 0xE0000100u;
    mem.write_u32(kLc + 4u, 0xDEADBEEFu);
    ctx.r[3] = kLc;
    ctx.r[4] = 12u;
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_x(4u, 0u, 3u, 4u, 1014u)) == StepStatus::Ok);
    VJ_ASSERT(mem.read_u32(kLc + 4u) == 0u);
}

void test_update_forms_byte_reversed_mcrxr_and_cache_ops() {
    Memory mem;
    PPCContext ctx;
    PpcInterpreter interp;
    ctx.reset(0x80010000u);

    constexpr uint32_t kMem = 0x80030000u;

    // 1. Float update-form: stfsu (53), lfsu (49), stfdu (55), lfdu (51)
    ctx.r[3] = kMem;
    ctx.f[1] = 12.75;
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_d(53u, 1u, 3u, 4)) == StepStatus::Ok);
    VJ_ASSERT(ctx.r[3] == kMem + 4u);
    ctx.r[4] = kMem;
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_d(49u, 2u, 4u, 4)) == StepStatus::Ok);
    VJ_ASSERT(ctx.r[4] == kMem + 4u);
    VJ_ASSERT(near_f32(ctx.ps0[2], 12.75f) && near_f32(ctx.ps1[2], 12.75f));

    ctx.r[3] = kMem + 16u;
    ctx.f[3] = -3.14159265358979;
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_d(55u, 3u, 3u, 8)) == StepStatus::Ok);
    VJ_ASSERT(ctx.r[3] == kMem + 24u);
    ctx.r[4] = kMem + 16u;
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_d(51u, 4u, 4u, 8)) == StepStatus::Ok);
    VJ_ASSERT(ctx.r[4] == kMem + 24u);
    VJ_ASSERT(near_f64(ctx.f[4], -3.14159265358979));

    // Indexed float lfdx (599) / stfdx (727) / lfsx (535) / stfsx (663)
    ctx.r[5] = kMem + 40u;
    ctx.r[6] = 8u;
    ctx.f[5] = 42.125;
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_x(31u, 5u, 5u, 6u, 727u)) == StepStatus::Ok);
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_x(31u, 6u, 5u, 6u, 599u)) == StepStatus::Ok);
    VJ_ASSERT(near_f64(ctx.f[6], 42.125));
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_x(31u, 5u, 5u, 6u, 663u)) == StepStatus::Ok);
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_x(31u, 7u, 5u, 6u, 535u)) == StepStatus::Ok);
    VJ_ASSERT(near_f32(ctx.ps0[7], 42.125f));

    // 2. Integer update-form: stwu(37)/lwzu(33), stbu(39)/lbzu(35), sthu(45)/lhzu(41)/lhau(43)
    ctx.r[10] = kMem + 100u;
    ctx.r[11] = 0x12345678u;
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_d(37u, 11u, 10u, 4)) == StepStatus::Ok);
    VJ_ASSERT(ctx.r[10] == kMem + 104u);
    ctx.r[12] = kMem + 100u;
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_d(33u, 13u, 12u, 4)) == StepStatus::Ok);
    VJ_ASSERT(ctx.r[12] == kMem + 104u && ctx.r[13] == 0x12345678u);

    ctx.r[10] = kMem + 120u;
    ctx.r[11] = 0xABu;
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_d(39u, 11u, 10u, 1)) == StepStatus::Ok);
    VJ_ASSERT(ctx.r[10] == kMem + 121u);
    ctx.r[12] = kMem + 120u;
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_d(35u, 14u, 12u, 1)) == StepStatus::Ok);
    VJ_ASSERT(ctx.r[12] == kMem + 121u && ctx.r[14] == 0xABu);

    ctx.r[10] = kMem + 140u;
    ctx.r[11] = 0xFF80u; // -128 signed 16-bit
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_d(45u, 11u, 10u, 2)) == StepStatus::Ok);
    VJ_ASSERT(ctx.r[10] == kMem + 142u);
    ctx.r[12] = kMem + 140u;
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_d(41u, 15u, 12u, 2)) == StepStatus::Ok);
    VJ_ASSERT(ctx.r[12] == kMem + 142u && ctx.r[15] == 0xFF80u);
    ctx.r[12] = kMem + 140u;
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_d(43u, 16u, 12u, 2)) == StepStatus::Ok);
    VJ_ASSERT(ctx.r[12] == kMem + 142u && ctx.r[16] == 0xFFFFFF80u);

    // 3. Byte-reversed loads/stores: stwbrx(662), lwbrx(534), sthbrx(918), lhbrx(790)
    ctx.r[20] = kMem + 200u;
    ctx.r[21] = 4u;
    ctx.r[22] = 0x11223344u;
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_x(31u, 22u, 20u, 21u, 662u)) == StepStatus::Ok);
    VJ_ASSERT(mem.read_u32(kMem + 204u) == 0x44332211u);
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_x(31u, 23u, 20u, 21u, 534u)) == StepStatus::Ok);
    VJ_ASSERT(ctx.r[23] == 0x11223344u);

    ctx.r[22] = 0xBEEFu;
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_x(31u, 22u, 20u, 21u, 918u)) == StepStatus::Ok);
    VJ_ASSERT(mem.read_u16(kMem + 204u) == 0xEFBEu);
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_x(31u, 24u, 20u, 21u, 790u)) == StepStatus::Ok);
    VJ_ASSERT(ctx.r[24] == 0xBEEFu);

    // 4. mcrxr (op 31 xo=512): copies XER[0:3] -> CR[crfD] and clears XER[0:3]
    ctx.xer = 0xA000007Fu; // SO=1, OV=0, CA=1, low bits=0x7F
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_x(31u, 3u << 2u, 0u, 0u, 512u)) == StepStatus::Ok);
    VJ_ASSERT(ctx.cr[3] == 0xAu);
    VJ_ASSERT(ctx.xer == 0x0000007Fu);

    // 5. Cache/sync barriers & sc: dcbf(86), dcbst(54), sync(598), icbi(982), sc(17)
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_x(31u, 0u, 20u, 21u, 86u)) == StepStatus::Ok);
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_x(31u, 0u, 20u, 21u, 54u)) == StepStatus::Ok);
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_x(31u, 0u, 0u, 0u, 598u)) == StepStatus::Ok);
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_x(31u, 0u, 20u, 21u, 982u)) == StepStatus::Ok);
    VJ_ASSERT(exec_single(interp, ctx, mem, (17u << 26u) | 2u) == StepStatus::Ok);
}

void test_op59_fma_and_op63_fpscr_and_rounding() {
    Memory mem;
    PPCContext ctx;
    PpcInterpreter interp;
    ctx.reset(0x80010000u);

    // op 59 fmadds single-rounding FMA check
    const float a_val = std::bit_cast<float>(0x3F800001u);
    const float c_val = std::bit_cast<float>(0x3F7FFFFFu);
    ctx.f[1] = static_cast<double>(a_val);
    ctx.f[2] = static_cast<double>(c_val);
    ctx.f[3] = -1.0;
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_a(59u, 4u, 1u, 3u, 2u, 29u)) == StepStatus::Ok);
    const float exp_fma = static_cast<float>(std::fma(ctx.f[1], ctx.f[2], ctx.f[3]));
    VJ_ASSERT(std::bit_cast<uint32_t>(ctx.ps0[4]) == std::bit_cast<uint32_t>(exp_fma));
    VJ_ASSERT(ctx.ps1[4] == ctx.ps0[4]);

    // op 63 mtfsf protects FEX/VX read-only summary bits, auto-computes VX/FEX, mffs/mcrfs
    const uint64_t raw_try = 0xFFF8000060000000ull;
    std::memcpy(&ctx.f[5], &raw_try, sizeof(double));
    const uint32_t mtfsf_all = (63u << 26u) | (0xFFu << 17u) | (5u << 11u) | (711u << 1u);
    VJ_ASSERT(exec_single(interp, ctx, mem, mtfsf_all) == StepStatus::Ok);
    VJ_ASSERT((ctx.fpscr & 0x60000000u) == 0u);

    const uint64_t raw_vx = 0xFFF8000081000080ull; // FX + VXSNAN + VE
    std::memcpy(&ctx.f[5], &raw_vx, sizeof(double));
    VJ_ASSERT(exec_single(interp, ctx, mem, mtfsf_all) == StepStatus::Ok);
    VJ_ASSERT((ctx.fpscr & 0x20000000u) != 0u); // VX
    VJ_ASSERT((ctx.fpscr & 0x40000000u) != 0u); // FEX

    // mffs (583)
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_x(63u, 6u, 0u, 0u, 583u)) == StepStatus::Ok);
    uint64_t read_back = 0ull;
    std::memcpy(&read_back, &ctx.f[6], sizeof(double));
    VJ_ASSERT(static_cast<uint32_t>(read_back & 0xFFFFFFFFu) == ctx.fpscr);

    // mcrfs (64) copies field 0 and clears FX
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_x(63u, 2u << 2u, 0u, 0u, 64u)) == StepStatus::Ok);
    VJ_ASSERT((ctx.cr[2] & 0x8u) != 0u);
    VJ_ASSERT((ctx.fpscr & 0x80000000u) == 0u);

    // fctiw (14) respects FPSCR[RN] & fctiwz (15) truncates
    ctx.fpscr = 3u; // RN = toward -inf
    ctx.f[7] = -2.2;
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_x(63u, 8u, 0u, 7u, 14u)) == StepStatus::Ok);
    std::memcpy(&read_back, &ctx.f[8], sizeof(double));
    VJ_ASSERT(static_cast<int32_t>(static_cast<uint32_t>(read_back & 0xFFFFFFFFu)) == -3);

    VJ_ASSERT(exec_single(interp, ctx, mem, enc_x(63u, 9u, 0u, 7u, 15u)) == StepStatus::Ok);
    std::memcpy(&read_back, &ctx.f[9], sizeof(double));
    VJ_ASSERT(static_cast<int32_t>(static_cast<uint32_t>(read_back & 0xFFFFFFFFu)) == -2);

    // frsp (12) syncs ps0 with f
    ctx.f[10] = 1.23456789012345;
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_x(63u, 11u, 0u, 10u, 12u)) == StepStatus::Ok);
    VJ_ASSERT(ctx.ps0[11] == static_cast<float>(1.23456789012345));
    VJ_ASSERT(ctx.f[11] == static_cast<double>(ctx.ps0[11]));
}


void test_jump_to_zero_stack_backtrace_and_edge_instructions() {
    Memory mem;
    PPCContext ctx;
    PpcInterpreter interp;

    // 1. Build a 4-frame EABI big-endian r1 backchain and execute blrl with LR=0 (jump-to-zero)
    constexpr uint32_t kSp0 = 0x817FF000u;
    constexpr uint32_t kSp1 = 0x817FF040u;
    constexpr uint32_t kSp2 = 0x817FF080u;
    constexpr uint32_t kSp3 = 0x817FF0C0u;
    mem.write_u32(kSp0, kSp1);
    mem.write_u32(kSp1, kSp2);
    mem.write_u32(kSp1 + 4u, 0x800E1D88u); // caller 0 LR
    mem.write_u32(kSp2, kSp3);
    mem.write_u32(kSp2 + 4u, 0x8019EA4Cu); // caller 1 LR
    mem.write_u32(kSp3, 0u);
    mem.write_u32(kSp3 + 4u, 0x80003100u); // root caller LR

    constexpr uint32_t kCallSite = 0x80015000u;
    constexpr uint32_t kBlrl     = (19u << 26u) | (20u << 21u) | (16u << 1u) | 1u; // blrl
    mem.write_u32(kCallSite, kBlrl);

    ctx.reset(kCallSite, kSp0);
    ctx.lr  = 0u; // Intentional null function pointer in LR
    ctx.ctr = 0x12345678u;

    std::string captured_log;
    interp.set_halt_log_callback([&](const StepResult&, const std::string& msg) {
        captured_log = msg;
    });

    const StepResult r = interp.run_budget(ctx, mem, 8u);
    VJ_ASSERT(r.status == StepStatus::HaltedReturnToZero);
    VJ_ASSERT(r.fault_pc == 0u);
    VJ_ASSERT(r.last_pc == kCallSite);
    VJ_ASSERT(r.last_insn == kBlrl);
    VJ_ASSERT(r.lr == kCallSite + 4u); // blrl updated LR to return address
    VJ_ASSERT(r.ctr == 0x12345678u);
    VJ_ASSERT(r.sp == kSp0);
    VJ_ASSERT(r.backtrace_depth == 3u);
    VJ_ASSERT(r.backtrace[0].sp == kSp0 && r.backtrace[0].lr == 0x800E1D88u);
    VJ_ASSERT(r.backtrace[1].sp == kSp1 && r.backtrace[1].lr == 0x8019EA4Cu);
    VJ_ASSERT(r.backtrace[2].sp == kSp2 && r.backtrace[2].lr == 0x80003100u);
    VJ_ASSERT(captured_log.find("HaltedReturnToZero") != std::string::npos);
    VJ_ASSERT(captured_log.find("0x800E1D88") != std::string::npos);

    // 2. InvalidPc (out-of-range PC) also captures backtrace cleanly without infinite loop on cyclic SP
    mem.write_u32(kSp0, kSp0); // cyclic corrupted SP must stop after depth 1
    ctx.reset(0x70000000u, kSp0);
    const StepResult r_inv = interp.run_budget(ctx, mem, 4u);
    VJ_ASSERT(r_inv.status == StepStatus::InvalidPc);
    VJ_ASSERT(r_inv.fault_pc == 0x70000000u);
    VJ_ASSERT(r_inv.backtrace_depth == 1u);

    // 3. andis. (op 29) updates CR0 including XER[SO]
    ctx.reset(0x80010000u);
    ctx.xer  = 0x80000000u; // SO=1
    ctx.r[3] = 0x80200000u;
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_d(29u, 3u, 4u, 0x8000)) == StepStatus::Ok);
    VJ_ASSERT(ctx.r[4] == 0x80000000u);
    VJ_ASSERT(ctx.cr[0] == 0x9u); // LT (0x8) | SO (0x1)

    // 4. fres (op 59, xo5=24) & frsqrte (op 63, xo5=26) precision + zero/negative FPSCR flags
    ctx.fpscr = 0u;
    ctx.f[1]  = 4.0;
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_a(59u, 2u, 0u, 1u, 0u, 24u, 1u)) == StepStatus::Ok);
    VJ_ASSERT(near_f32(ctx.ps0[2], 0.25f) && near_f32(ctx.ps1[2], 0.25f));

    ctx.f[1] = 0.0;
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_a(59u, 3u, 0u, 1u, 0u, 24u, 1u)) == StepStatus::Ok);
    VJ_ASSERT(std::isinf(ctx.f[3]) && !std::signbit(ctx.f[3]));
    VJ_ASSERT((ctx.fpscr & 0x84000000u) == 0x84000000u); // FX | ZX

    ctx.fpscr = 0u;
    ctx.f[4]  = 9.0;
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_a(63u, 5u, 0u, 4u, 0u, 26u, 1u)) == StepStatus::Ok);
    VJ_ASSERT(near_f64(ctx.f[5], 1.0 / 3.0, 1e-6));

    ctx.fpscr = 0u;
    ctx.f[4]  = -4.0;
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_a(63u, 6u, 0u, 4u, 0u, 26u, 1u)) == StepStatus::Ok);
    VJ_ASSERT(std::isnan(ctx.f[6]));
    VJ_ASSERT((ctx.fpscr & 0xA0000200u) == 0xA0000200u); // FX | VX | VXSQRT

    // 5. stfiwx (op 31, xo10=983) stores raw low 32 bits after fctiwz
    ctx.f[7] = -42.9;
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_x(63u, 8u, 0u, 7u, 15u)) == StepStatus::Ok); // fctiwz
    ctx.r[9]  = 0x80040000u;
    ctx.r[10] = 8u;
    VJ_ASSERT(exec_single(interp, ctx, mem, enc_x(31u, 8u, 9u, 10u, 983u)) == StepStatus::Ok); // stfiwx
    VJ_ASSERT(mem.read_s32(0x80040008u) == -42);
}

void test_instruction_cache_tracks_guest_code_writes() {
    Memory mem;
    PPCContext ctx;
    PpcInterpreter interp;
    constexpr uint32_t code = kGcRamBase + 0x10000u;
    constexpr uint32_t alias = 0xC0010000u;
    constexpr uint32_t initial = enc_d(14u, 3u, 0u, -1);
    constexpr uint32_t replacement = enc_d(24u, 4u, 5u, 0x8000);

    VJ_ASSERT(mem.write_u32(code, initial));
    ctx.reset(code);
    uint32_t fetched = 0u;
    VJ_ASSERT(interp.step_one(ctx, mem, fetched) == StepStatus::Ok);
    VJ_ASSERT(fetched == initial && ctx.r[3] == 0xFFFFFFFFu);

    // Execute a guest store through the uncached alias into the next instruction.
    VJ_ASSERT(mem.write_u32(code - 4u, enc_d(36u, 3u, 6u, 0)));
    ctx.reset(code - 4u);
    ctx.r[3] = replacement;
    ctx.r[4] = 1u;
    ctx.r[6] = alias;
    const auto overwritten = interp.run_budget(ctx, mem, 2u);
    VJ_ASSERT(overwritten.status == StepStatus::Ok && overwritten.executed == 2u);
    VJ_ASSERT(overwritten.last_pc == code && overwritten.last_insn == replacement);
    VJ_ASSERT(ctx.r[5] == 0x8001u && ctx.insn_count == 2u && ctx.tb_ticks == 8u);

    mem.reset();
    ctx.reset(code);
    const auto cleared = interp.run_budget(ctx, mem, 1u);
    VJ_ASSERT(cleared.status == StepStatus::UnsupportedOpcode && cleared.executed == 0u);
    VJ_ASSERT(cleared.last_pc == code && cleared.last_insn == 0u);
}

void test_extended_decode_equivalence() {
    // Outside the compact decode window these instructions use the generic decoder.
    Memory mem;
    PpcInterpreter engine;
    const auto compare = [&](uint32_t word, bool tied) {
        constexpr uint32_t pc = kGcRamBase + 0x12000;
        const uint32_t rd = tied ? 4u : 3u;
        const auto op = word >> 26;
        word |= rd << 21 | 4u << 16;
        if (op == 31 || op == 19 || op == 4 || op == 59 || op == 63) word |= 5u << 11;
        auto execute = [&](uint32_t ip, std::array<uint8_t, 256>& bytes) {
            PPCContext c{};
            c.reset(ip);
            for (uint32_t i = 0; i < 32; ++i) {
                c.r[i] = 0xf1234567u + i;
                c.f[i] = double(i) - 7.0625;
                c.ps0[i] = float(i) - 1.3125f;
                c.ps1[i] = -float(i) + 0.625f;
            }
            c.r[4] = kGcRamBase + 0x5000;
            c.r[5] = 16;
            c.xer = 0xa0000000u;
            c.fpscr = 0x60000000u;
            for (size_t i=0; i<bytes.size(); ++i) bytes[i] = static_cast<uint8_t>(i*3);
            mem.write_bytes(c.r[4], bytes.data(), bytes.size());
            mem.write_u32(ip, word);
            const auto result = engine.run_budget(c, mem, 1);
            VJ_ASSERT(result.executed == 1 && result.status == StepStatus::Ok && c.pc == ip + 4);
            mem.read_bytes(kGcRamBase + 0x5000, bytes.data(), bytes.size());
            return c;
        };
        std::array<uint8_t, 256> cached_bytes{}, generic_bytes{};
        auto cached = execute(pc, cached_bytes);
        auto generic = execute(pc + 0x400000, generic_bytes);
        VJ_ASSERT(cached_bytes == generic_bytes && cached.xer == generic.xer &&
                  cached.fpscr == generic.fpscr && cached.pack_cr() == generic.pack_cr());
        VJ_ASSERT(std::memcmp(cached.r, generic.r, sizeof(cached.r)) == 0);
        VJ_ASSERT(std::memcmp(cached.f, generic.f, sizeof(cached.f)) == 0);
        VJ_ASSERT(std::memcmp(cached.ps0, generic.ps0, sizeof(cached.ps0)) == 0);
        VJ_ASSERT(std::memcmp(cached.ps1, generic.ps1, sizeof(cached.ps1)) == 0);
    };
    for (bool tied : {false,true}) {
        for (uint32_t rc : {0u,1u}) {
            for (uint32_t xo : {72u,528u,560u,592u,624u,21u,25u,28u,29u,14u,15u})
                compare((4u<<26) | (xo<<1) | rc, tied);
            for (uint32_t xo : {343u,151u,87u,215u,279u,407u,535u,663u,824u,24u,536u,922u,954u,26u,19u,144u,28u,316u})
                compare((31u<<26) | (xo<<1) | rc, tied);
            for (uint32_t xo : {0u,32u,15u,12u,40u,264u,18u,29u})
                compare((63u<<26) | (xo<<1) | rc, tied);
            for (uint32_t xo : {18u,30u}) compare((59u<<26) | (xo<<1) | rc, tied);
            compare((19u<<26) | (449u<<1), tied);
            for (uint32_t primary : {7u,8u,12u,13u,20u,46u,47u,49u,56u,57u,60u,61u})
                compare((primary<<26) | rc, tied);
        }
    }
    // In-place arithmetic shifts must calculate carry from the bits shifted out.
    for (uint32_t pc : {kGcRamBase + 0x12000u, kGcRamBase + 0x412000u}) {
        PPCContext ctx{};
        ctx.reset(pc);
        ctx.r[4] = 0x80000001u;
        mem.write_u32(pc, enc_x(31u, 4u, 4u, 5u, 824u, 1u));
        VJ_ASSERT(engine.run_budget(ctx, mem, 1u).executed == 1u);
        VJ_ASSERT(ctx.r[4] == 0xfc000000u && ctx.get_ca());
    }
}

} // namespace

int main() {
    test_extended_decode_equivalence();
    test_gqr_and_psq_load_store_update();
    test_paired_singles_alu_instructions();
    test_update_forms_byte_reversed_mcrxr_and_cache_ops();
    test_op59_fma_and_op63_fpscr_and_rounding();
    test_jump_to_zero_stack_backtrace_and_edge_instructions();
    test_instruction_cache_tracks_guest_code_writes();
    VJ_ASSERT(g_passed >= 130);
    std::printf("TEST_PPC_PAIRED_SINGLES_PASS assertions=%d\n", g_passed);
    return 0;
}

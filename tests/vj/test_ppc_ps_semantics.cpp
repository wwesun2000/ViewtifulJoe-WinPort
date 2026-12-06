#include "vj_ppc_ps_semantics.hpp"

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <vector>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check_true(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_EXPECT(expr) check_true(static_cast<bool>(expr), #expr, __LINE__)

void test_gqr_encoding_and_all_types() {
    vj::runtime::VjPpcPsSemantics ps;
    std::array<uint8_t, 64u> mem{};

    // Test signed 6-bit scale decoding boundaries: -32, -1, 0, +4, +31
    VJ_EXPECT(vj::runtime::VjPpcPsSemantics::decode_scale6(0x20u) == -32);
    VJ_EXPECT(vj::runtime::VjPpcPsSemantics::decode_scale6(0x3Fu) == -1);
    VJ_EXPECT(vj::runtime::VjPpcPsSemantics::decode_scale6(0x00u) == 0);
    VJ_EXPECT(vj::runtime::VjPpcPsSemantics::decode_scale6(0x04u) == 4);
    VJ_EXPECT(vj::runtime::VjPpcPsSemantics::decode_scale6(0x1Fu) == 31);

    // GQR1: U8 with scale +4 (1/16 step)
    vj::runtime::PsSemGqrConfig u8_cfg{4, vj::runtime::PsSemGqrType::U8, 4, vj::runtime::PsSemGqrType::U8};
    VJ_EXPECT(ps.set_gqr_config(1u, u8_cfg));
    VJ_EXPECT(ps.set_fpr(1u, vj::runtime::PsSemPair{1.5f, 20.0f})); // 20*16=320 -> saturates to 255 (15.9375)
    VJ_EXPECT(ps.psq_store(mem, 0u, 1u, false, 1u));
    VJ_EXPECT(mem[0] == 24u);
    VJ_EXPECT(mem[1] == 255u);
    VJ_EXPECT(ps.psq_load(mem, 0u, 2u, false, 1u));
    VJ_EXPECT(std::fabs(ps.fpr(2u).ps0 - 1.5f) < 1e-5f);
    VJ_EXPECT(std::fabs(ps.fpr(2u).ps1 - (255.0f / 16.0f)) < 1e-5f);

    // GQR2: S8 with scale +2 (1/4 step)
    vj::runtime::PsSemGqrConfig s8_cfg{2, vj::runtime::PsSemGqrType::S8, 2, vj::runtime::PsSemGqrType::S8};
    VJ_EXPECT(ps.set_gqr_config(2u, s8_cfg));
    VJ_EXPECT(ps.set_fpr(3u, vj::runtime::PsSemPair{-3.25f, 40.0f})); // -13, +127 (saturated)
    VJ_EXPECT(ps.psq_store(mem, 8u, 3u, false, 2u));
    VJ_EXPECT(static_cast<int8_t>(mem[8]) == -13);
    VJ_EXPECT(static_cast<int8_t>(mem[9]) == 127);
    VJ_EXPECT(ps.psq_load(mem, 8u, 4u, false, 2u));
    VJ_EXPECT(std::fabs(ps.fpr(4u).ps0 - (-3.25f)) < 1e-5f);
    VJ_EXPECT(std::fabs(ps.fpr(4u).ps1 - (127.0f / 4.0f)) < 1e-5f);

    // GQR3: U16 with scale +8 (1/256 step)
    vj::runtime::PsSemGqrConfig u16_cfg{8, vj::runtime::PsSemGqrType::U16, 8, vj::runtime::PsSemGqrType::U16};
    VJ_EXPECT(ps.set_gqr_config(3u, u16_cfg));
    VJ_EXPECT(ps.set_fpr(5u, vj::runtime::PsSemPair{12.5f, -5.0f})); // 3200, 0 (clamped)
    VJ_EXPECT(ps.psq_store(mem, 16u, 5u, false, 3u));
    VJ_EXPECT(ps.psq_load(mem, 16u, 6u, false, 3u));
    VJ_EXPECT(std::fabs(ps.fpr(6u).ps0 - 12.5f) < 1e-5f);
    VJ_EXPECT(std::fabs(ps.fpr(6u).ps1 - 0.0f) < 1e-5f);

    // GQR4: S16 with negative scale -2 (step = 4) and W=1 single-lane load (ps1 forced to 1.0f)
    vj::runtime::PsSemGqrConfig s16_cfg{-2, vj::runtime::PsSemGqrType::S16, -2, vj::runtime::PsSemGqrType::S16};
    VJ_EXPECT(ps.set_gqr_config(4u, s16_cfg));
    VJ_EXPECT(ps.set_fpr(7u, vj::runtime::PsSemPair{-400.0f, 999.0f}));
    VJ_EXPECT(ps.psq_store(mem, 24u, 7u, true, 4u)); // W=1 stores only ps0 (-100)
    VJ_EXPECT(ps.psq_load(mem, 24u, 8u, true, 4u));  // W=1 loads ps0=-400, ps1=1.0
    VJ_EXPECT(std::fabs(ps.fpr(8u).ps0 - (-400.0f)) < 1e-5f);
    VJ_EXPECT(std::fabs(ps.fpr(8u).ps1 - 1.0f) < 1e-5f);
}

void test_nan_and_denormal_preservation() {
    vj::runtime::VjPpcPsSemantics ps;
    std::array<uint8_t, 32u> mem{};

    // GQR0 is FLOAT by default: preserve exact NaN payload and subnormal/denormal bits
    const uint32_t custom_nan_bits = 0x7FC12345u;
    const uint32_t denormal_bits   = 0x00000007u;
    const float custom_nan         = std::bit_cast<float>(custom_nan_bits);
    const float denormal_val       = std::bit_cast<float>(denormal_bits);

    VJ_EXPECT(ps.set_fpr(10u, vj::runtime::PsSemPair{custom_nan, denormal_val}));
    VJ_EXPECT(ps.psq_store(mem, 0u, 10u, false, 0u));
    VJ_EXPECT(ps.psq_load(mem, 0u, 11u, false, 0u));

    VJ_EXPECT(std::bit_cast<uint32_t>(ps.fpr(11u).ps0) == custom_nan_bits);
    VJ_EXPECT(std::bit_cast<uint32_t>(ps.fpr(11u).ps1) == denormal_bits);

    // Storing NaN to S16 quantizes to 0x8000 (-32768)
    vj::runtime::PsSemGqrConfig s16_cfg{0, vj::runtime::PsSemGqrType::S16, 0, vj::runtime::PsSemGqrType::S16};
    VJ_EXPECT(ps.set_gqr_config(5u, s16_cfg));
    VJ_EXPECT(ps.psq_store(mem, 16u, 10u, true, 5u));
    VJ_EXPECT(mem[16] == 0x80u && mem[17] == 0x00u);
}

void test_paired_singles_alu_and_hid2_gating() {
    vj::runtime::VjPpcPsSemantics ps;

    const vj::runtime::PsSemPair a{2.0f, 3.0f};
    const vj::runtime::PsSemPair b{4.0f, 5.0f};
    const vj::runtime::PsSemPair c{6.0f, 7.0f};

    const auto s0 = ps.ps_sum0(a, b, c);
    VJ_EXPECT(std::fabs(s0.ps0 - 7.0f) < 1e-5f); // 2 + 5
    VJ_EXPECT(std::fabs(s0.ps1 - 7.0f) < 1e-5f); // c.ps1

    const auto ms0 = ps.ps_madds0(a, b, c);
    VJ_EXPECT(std::fabs(ms0.ps0 - 16.0f) < 1e-5f); // 2*6 + 4
    VJ_EXPECT(std::fabs(ms0.ps1 - 23.0f) < 1e-5f); // 3*6 + 5

    const auto m01 = ps.ps_merge01(a, b);
    VJ_EXPECT(std::fabs(m01.ps0 - 2.0f) < 1e-5f);
    VJ_EXPECT(std::fabs(m01.ps1 - 5.0f) < 1e-5f);

    const auto r = ps.ps_res(vj::runtime::PsSemPair{4.0f, -2.0f});
    VJ_EXPECT(std::fabs(r.ps0 - 0.25f) < 1e-5f);
    VJ_EXPECT(std::fabs(r.ps1 - (-0.5f)) < 1e-5f);

    const auto rsq = ps.ps_rsqrte(vj::runtime::PsSemPair{4.0f, 16.0f});
    VJ_EXPECT(std::fabs(rsq.ps0 - 0.5f) < 1e-5f);
    VJ_EXPECT(std::fabs(rsq.ps1 - 0.25f) < 1e-5f);

    // Disabling HID2 LSQE blocks psq_load/psq_store
    std::array<uint8_t, 16u> mem{};
    ps.set_hid2(vj::runtime::kPsSemHid2PseBit | vj::runtime::kPsSemHid2WpeBit);
    VJ_EXPECT(!ps.hid2_flags().lsqe);
    VJ_EXPECT(!ps.psq_load(mem, 0u, 0u, false, 0u));
    VJ_EXPECT(!ps.psq_store(mem, 0u, 0u, false, 0u));
}

void test_wgp_32byte_burst_fifo_flush() {
    vj::runtime::VjPpcPsSemantics ps;
    uint32_t burst_cb_count = 0u;
    ps.set_wgp_burst_callback([&](const vj::runtime::PsSemWgpBurstRecord& rec) {
        VJ_EXPECT(rec.burst_index == burst_cb_count);
        ++burst_cb_count;
    });

    // Write 31 bytes -> no burst emitted yet
    for (uint8_t i = 0u; i < 31u; ++i) {
        VJ_EXPECT(ps.wgp_write_u8(i));
    }
    VJ_EXPECT(ps.wgp_pending_size() == 31u);
    VJ_EXPECT(burst_cb_count == 0u);

    // 32nd byte triggers exactly 1 32-byte burst
    VJ_EXPECT(ps.wgp_write_u8(31u));
    VJ_EXPECT(ps.wgp_pending_size() == 0u);
    VJ_EXPECT(burst_cb_count == 1u);

    // Feed 4 paired-single float pairs (4 * 8 bytes = 32 bytes) via wgp_write_psq_store
    VJ_EXPECT(ps.set_fpr(12u, vj::runtime::PsSemPair{1.0f, 2.0f}));
    for (int i = 0; i < 4; ++i) {
        VJ_EXPECT(ps.wgp_write_psq_store(12u, false, 0u));
    }
    VJ_EXPECT(burst_cb_count == 2u);
    VJ_EXPECT(ps.wgp_pending_size() == 0u);

    // Flush all emitted bursts into FIFO byte buffer (64 bytes)
    std::vector<uint8_t> fifo_bytes;
    VJ_EXPECT(ps.wgp_flush_to_fifo_buffer(fifo_bytes) == 2u);
    VJ_EXPECT(fifo_bytes.size() == 64u);
    VJ_EXPECT(fifo_bytes[0] == 0u && fifo_bytes[31] == 31u);

    // Disabling HID2 WPE blocks WGP writes
    ps.set_hid2(vj::runtime::kPsSemHid2PseBit | vj::runtime::kPsSemHid2LsqeBit);
    VJ_EXPECT(!ps.wgp_write_u32_be(0xDEADBEEFu));

    const auto st = ps.stats();
    VJ_EXPECT(st.wgp_bursts_out == 2ull);
    VJ_EXPECT(st.wgp_bytes_in == 64ull);
}

} // namespace

int main() {
    test_gqr_encoding_and_all_types();
    test_nan_and_denormal_preservation();
    test_paired_singles_alu_and_hid2_gating();
    test_wgp_32byte_burst_fifo_flush();

    std::cout << "test_ppc_ps_semantics: " << g_assertions << " assertions, "
              << g_failures << " failures.\n";
    return (g_failures == 0) ? 0 : 1;
}

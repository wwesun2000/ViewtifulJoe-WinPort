#include "runtime/vj_os_exception_context.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <unordered_map>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

void test_776b_os_context_roundtrip() {
    using namespace vj::runtime;
    PPCContext src{};
    for (uint32_t i = 0u; i < 32u; ++i) {
        src.r[i] = 0x10000000u + i * 0x010203u;
        src.f[i] = static_cast<double>(i) * 1.25 - 7.5;
        src.ps0[i] = static_cast<float>(src.f[i]);
        src.ps1[i] = static_cast<float>(i) * 0.5f + 2.0f;
    }
    src.cr[0] = 0x9u;
    src.cr[3] = 0x4u;
    src.cr[7] = 0xEu;
    src.lr = 0x00012344u;
    src.ctr = 0x0000ABCDu;
    src.xer = 0xA0000004u;
    src.fpscr = 0x82004002u;
    src.srr0 = 0x00020010u;
    src.srr1 = 0x0000B032u;
    for (uint32_t i = 0u; i < 8u; ++i) {
        src.gqr[i] = 0x04050600u + i;
    }

    std::array<uint8_t, kOsExcContextBytes> buf{};
    const OsExcMeta meta_in{0x0001u, static_cast<uint16_t>(kOsExcStateFpSaved | kOsExcStateHasPs)};
    CHECK(VjOsExceptionContext::save_os_context(src, buf, meta_in));
    // Verify big-endian byte order for r[0] = 0x10000000
    CHECK(buf[0] == 0x10u && buf[1] == 0x00u && buf[2] == 0x00u && buf[3] == 0x00u);

    // Undersized buffer rejected cleanly
    std::array<uint8_t, 128u> small_buf{};
    CHECK(!VjOsExceptionContext::save_os_context(src, small_buf, meta_in));

    PPCContext dst{};
    OsExcMeta meta_out{};
    CHECK(VjOsExceptionContext::load_os_context(buf, dst, &meta_out));
    CHECK(meta_out.mode == meta_in.mode && meta_out.state == meta_in.state);

    bool gprs_ok = true;
    bool fprs_ok = true;
    bool ps1_ok = true;
    for (uint32_t i = 0u; i < 32u; ++i) {
        if (dst.r[i] != src.r[i]) gprs_ok = false;
        if (dst.f[i] != src.f[i]) fprs_ok = false;
        if (std::fabs(dst.ps1[i] - src.ps1[i]) > 1e-6f) ps1_ok = false;
    }
    CHECK(gprs_ok);
    CHECK(fprs_ok);
    CHECK(ps1_ok);
    CHECK(dst.pack_cr() == src.pack_cr());
    CHECK(dst.lr == src.lr);
    CHECK(dst.ctr == src.ctr);
    CHECK(dst.xer == src.xer);
    CHECK(dst.fpscr == src.fpscr);
    CHECK(dst.srr0 == src.srr0 && dst.srr1 == src.srr1);
    CHECK(dst.gqr[0] == src.gqr[0] && dst.gqr[7] == src.gqr[7]);
}

void test_exception_dispatch_and_backchain_walker() {
    using namespace vj::runtime;
    VjOsExceptionContext exc;
    PPCContext ctx{};
    ctx.msr = 0x0000B032u;

    uint32_t captured_dar = 0u;
    CHECK(exc.set_handler(OsExcVector::Dsi, [&](const OsExcEvent& ev, PPCContext& c) -> bool {
        captured_dar = ev.dar;
        c.r[3] = 0xDEAD0001u;
        return true;
    }));
    CHECK(exc.has_handler(OsExcVector::Dsi));
    CHECK(!exc.has_handler(OsExcVector::Alignment));

    const auto dsi_res = exc.dispatch(OsExcEvent{OsExcVector::Dsi, 0x00040020u, 0x40000000u, 0x00090004u}, ctx);
    CHECK(dsi_res.handled);
    CHECK(dsi_res.saved_srr0 == 0x00040020u);
    CHECK(dsi_res.saved_srr1 == 0x0000B032u);
    CHECK(captured_dar == 0x00090004u);
    CHECK(ctx.r[3] == 0xDEAD0001u);
    CHECK(exc.dispatch_count(OsExcVector::Dsi) == 1ull);

    // Unregistered Alignment exception returns handled=false cleanly
    const auto align_res = exc.dispatch(OsExcEvent{OsExcVector::Alignment, 0x00040040u, 0u, 0x00010001u}, ctx);
    CHECK(!align_res.handled);
    CHECK(exc.dispatch_count(OsExcVector::Alignment) == 1ull);
    CHECK(align_res.total_dispatches == 2ull);

    // Normal 3-frame backchain: 0x00100000 -> 0x00100020 -> 0x00100050 -> 0
    std::unordered_map<uint32_t, uint32_t> stack_words = {
        {0x00100000u, 0x00100020u}, {0x00100004u, 0x00005004u},
        {0x00100020u, 0x00100050u}, {0x00100024u, 0x00006008u},
        {0x00100050u, 0x00000000u}, {0x00100054u, 0x0000700Cu}
    };
    auto reader = [&](uint32_t addr, uint32_t& out) -> bool {
        const auto it = stack_words.find(addr);
        if (it == stack_words.end()) return false;
        out = it->second;
        return true;
    };

    const auto rep = VjOsExceptionContext::walk_backchain(0x00100000u, reader, 16u);
    CHECK(rep.terminated_by_zero);
    CHECK(!rep.terminated_by_cycle);
    CHECK(rep.frames.size() == 3u);
    CHECK(rep.frames[0].saved_lr == 0x00005004u);
    CHECK(rep.frames[1].saved_lr == 0x00006008u);
    CHECK(rep.frames[2].saved_lr == 0x0000700Cu);

    // Cyclic backchain guard: 0x00200000 -> 0x00200020 -> 0x00200000
    stack_words[0x00200000u] = 0x00200020u;
    stack_words[0x00200004u] = 0x00008004u;
    stack_words[0x00200020u] = 0x00200000u;
    stack_words[0x00200024u] = 0x00008008u;
    const auto cyc = VjOsExceptionContext::walk_backchain(0x00200000u, reader, 16u);
    CHECK(cyc.terminated_by_cycle);
    CHECK(cyc.frames.size() == 2u);

    // Unaligned SP guard
    const auto unaligned = VjOsExceptionContext::walk_backchain(0x00100002u, reader, 16u);
    CHECK(unaligned.terminated_by_unaligned);
    CHECK(unaligned.frames.empty());
}

} // namespace

int main() {
    test_776b_os_context_roundtrip();
    test_exception_dispatch_and_backchain_walker();

    std::cout << "VjOsExceptionContext tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}

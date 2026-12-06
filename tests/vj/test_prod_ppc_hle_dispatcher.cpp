#include "vj_prod_ppc_hle_dispatcher.hpp"

#include <cstdint>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

struct HookCounterCtx {
    uint32_t os_init_hits     = 0u;
    uint32_t vi_retrace_hits  = 0u;
    uint32_t pad_read_hits    = 0u;
};

int32_t hook_os_init(void* ctx, uint32_t /*arg0*/, uint32_t /*arg1*/) {
    auto* c = static_cast<HookCounterCtx*>(ctx);
    if (c != nullptr) {
        ++c->os_init_hits;
    }
    return 101;
}

int32_t hook_vi_wait_retrace(void* ctx, uint32_t /*arg0*/, uint32_t /*arg1*/) {
    auto* c = static_cast<HookCounterCtx*>(ctx);
    if (c != nullptr) {
        ++c->vi_retrace_hits;
    }
    return 202;
}

int32_t hook_pad_read(void* ctx, uint32_t /*arg0*/, uint32_t /*arg1*/) {
    auto* c = static_cast<HookCounterCtx*>(ctx);
    if (c != nullptr) {
        ++c->pad_read_hits;
    }
    return 303;
}

std::filesystem::path find_symbols_json() {
    std::error_code ec;
    std::filesystem::path cur = std::filesystem::current_path(ec);
    for (int depth = 0; depth < 5 && !cur.empty(); ++depth) {
        const auto cand = cur / "re_data" / "vj_text_symbols.json";
        if (std::filesystem::exists(cand, ec)) {
            return cand;
        }
        cur = cur.parent_path();
    }
    return {};
}

} // namespace

int main() {
    using namespace vj::runtime;

    VjProdPpcHleDispatcher disp;
    ProdPpcDispatcherConfig cfg{};
    cfg.text_start         = 0x80003100u;
    cfg.text_end           = 0x801F6760u;
    cfg.arena_lo           = 0x80340000u;
    cfg.arena_hi           = 0x817C0000u;
    cfg.ticks_per_vi_frame = VjProdPpcHleDispatcher::kTicksPerFrame60;
    cfg.insn_budget_frame  = 1000u;
    cfg.enable_locked_l1   = false;
    cfg.connected_pad_mask = 0x05u; // Port 0 and Port 2 connected -> popcount == 2
    disp.configure(cfg);

    // 1. Load verified GVFJ08 symbols from re_data/vj_text_symbols.json (or embedded verified subset if run out-of-tree)
    const auto sym_path = find_symbols_json();
    size_t loaded_syms = 0u;
    if (!sym_path.empty()) {
        CHECK(disp.load_text_symbols_file(sym_path, loaded_syms));
        CHECK(loaded_syms >= 5000u);
    } else {
        // Verified verbatim addresses from re_data/vj_text_symbols.json
        static constexpr std::string_view kVerifiedSubset = R"({
            "symbols": [
                {"address": 2147496192, "name": "__start"},
                {"address": 2149308088, "name": "OSInit"},
                {"address": 2149374012, "name": "VIInit"},
                {"address": 2149375212, "name": "VIWaitForRetrace"},
                {"address": 2149383432, "name": "PADRead"},
                {"address": 2149476828, "name": "GXInit"}
            ]
        })";
        loaded_syms = disp.load_text_symbols_json(kVerifiedSubset);
        CHECK(loaded_syms == 6u);
    }

    // Verified GVFJ08 entry points from re_data/vj_text_symbols.json
    constexpr uint32_t kStartVa          = 0x80003100u;
    constexpr uint32_t kOsInitVa         = 0x801BD6B8u;
    constexpr uint32_t kViInitVa         = 0x801CD83Cu;
    constexpr uint32_t kViWaitRetraceVa  = 0x801CDCECu;
    constexpr uint32_t kPadReadVa        = 0x801CFD08u;
    constexpr uint32_t kGxInitVa         = 0x801E69DCu;

    CHECK(disp.is_known_entry(kStartVa));
    CHECK(disp.is_known_entry(kOsInitVa));
    CHECK(disp.is_known_entry(kViInitVa));
    CHECK(disp.is_known_entry(kViWaitRetraceVa));
    CHECK(disp.is_known_entry(kPadReadVa));
    CHECK(disp.is_known_entry(kGxInitVa));

    // 2. Hook registration + strict Zero Non-Entry Hook Rule rejection
    CHECK(disp.register_hook(kOsInitVa, "OSInit", nullptr) == ProdHookStatus::NullHandler);
    CHECK(disp.register_hook(kOsInitVa + 2u, "Unaligned", &hook_os_init) == ProdHookStatus::UnalignedAddress);
    CHECK(disp.register_hook(0x80200000u, "OutOfText", &hook_os_init) == ProdHookStatus::OutOfTextSection);
    // Mid-function non-entry addresses (kStartVa + 4, kOsInitVa + 4) MUST be rejected!
    CHECK(disp.register_hook(kStartVa + 4u, "MidStart", &hook_os_init) == ProdHookStatus::NonEntryHookRejected);
    CHECK(disp.register_hook(kOsInitVa + 4u, "MidOsInit", &hook_os_init) == ProdHookStatus::NonEntryHookRejected);

    CHECK(disp.register_hook(kOsInitVa, "OSInit", &hook_os_init) == ProdHookStatus::Ok);
    CHECK(disp.register_hook(kOsInitVa, "OSInitDup", &hook_os_init, false) == ProdHookStatus::DuplicateEntry);
    CHECK(disp.register_hook(kOsInitVa, "OSInitOverride", &hook_os_init, true) == ProdHookStatus::Ok);
    CHECK(disp.register_hook(kViWaitRetraceVa, "VIWaitForRetrace", &hook_vi_wait_retrace) == ProdHookStatus::Ok);
    CHECK(disp.register_hook(kPadReadVa, "PADRead", &hook_pad_read) == ProdHookStatus::Ok);

    CHECK(disp.find_hook(kOsInitVa) != nullptr);
    CHECK(disp.find_hook(kStartVa + 4u) == nullptr);
    CHECK(prod_hook_status_name(ProdHookStatus::NonEntryHookRejected) == "NonEntryHookRejected");

    // 3. SI 4-bit bitmask & std::popcount parity
    CHECK(disp.poll_si_ports_mask() == 0x05u);
    CHECK(disp.poll_si_ports_count() == 2u);
    disp.set_connected_pad_mask(0xFFu); // masks to 4-bit 0x0F -> 4 ports
    CHECK(disp.poll_si_ports_mask() == 0x0Fu);
    CHECK(disp.poll_si_ports_count() == 4u);
    disp.set_connected_pad_mask(0x03u); // 2 ports
    CHECK(disp.poll_si_ports_count() == 2u);

    // 4. Instruction-budget frame step + VI/OS/SI tick parity + alarms
    disp.schedule_alarm(1u, VjProdPpcHleDispatcher::kTicksPerFrame60 * 2ull);
    HookCounterCtx ctx{};
    const std::vector<uint32_t> frame1_queue = { kOsInitVa, kViWaitRetraceVa, kPadReadVa };
    const auto r1 = disp.step_frame(frame1_queue, 300u, &ctx);
    CHECK(r1.frame_index == 1ull);
    CHECK(r1.vi_retrace_count == 1u);
    CHECK(r1.os_timebase_ticks == 675000ull);
    CHECK(r1.insns_executed == 900u);
    CHECK(!r1.budget_exhausted);
    CHECK(r1.hooks_dispatched == 3u);
    CHECK(r1.alarms_fired == 0u);
    CHECK(r1.si_polled_port_mask == 0x03u);
    CHECK(r1.si_polled_port_count == 2u);
    CHECK(r1.last_hook_return == 303);
    CHECK(ctx.os_init_hits == 1u && ctx.vi_retrace_hits == 1u && ctx.pad_read_hits == 1u);

    // Frame 2: budget exhaustion (4 * 300 > 1000) + alarm fires at tick 1,350,000
    const std::vector<uint32_t> frame2_queue = { kOsInitVa, kViWaitRetraceVa, kPadReadVa, kOsInitVa };
    const auto r2 = disp.step_frame(frame2_queue, 300u, &ctx);
    CHECK(r2.frame_index == 2ull);
    CHECK(r2.vi_retrace_count == 2u);
    CHECK(r2.os_timebase_ticks == 1350000ull);
    CHECK(r2.budget_exhausted);
    CHECK(r2.insns_executed == 900u);
    CHECK(r2.hooks_dispatched == 3u);
    CHECK(r2.alarms_fired == 1u);

    // 5. MMU bounds & arena checks
    CHECK(disp.classify_address(0x80003100u) == ProdMmuRegionKind::CachedMem1);
    CHECK(disp.classify_address(0xC0001000u) == ProdMmuRegionKind::UncachedMem1);
    CHECK(disp.classify_address(0xCC002000u) == ProdMmuRegionKind::HardwareMmio);
    CHECK(disp.classify_address(0xE0000000u) == ProdMmuRegionKind::Invalid); // Locked L1 disabled
    CHECK(disp.validate_mmu_access(0x80340000u, 4u, ProdMmuAccessKind::Read));
    CHECK(disp.validate_mmu_access(0x801BD6B8u, 4u, ProdMmuAccessKind::Fetch));
    CHECK(!disp.validate_mmu_access(0x801BD6BAu, 4u, ProdMmuAccessKind::Fetch)); // unaligned fetch
    CHECK(!disp.validate_mmu_access(0x817FFFFEu, 4u, ProdMmuAccessKind::Write)); // crosses MEM1 end
    CHECK(!disp.validate_mmu_access(0x90000000u, 4u, ProdMmuAccessKind::Read)); // invalid region
    CHECK(disp.is_in_arena(0x80340000u, 1024u));
    CHECK(!disp.is_in_arena(0x80003100u, 4u)); // below arena_lo

    const auto st = disp.stats();
    CHECK(st.rejected_null == 1u);
    CHECK(st.rejected_unaligned == 1u);
    CHECK(st.rejected_out_of_text == 1u);
    CHECK(st.rejected_non_entry == 2u);
    CHECK(st.rejected_duplicate == 1u);
    CHECK(st.total_mmu_faults == 3ull);

    disp.reset();
    CHECK(disp.stats().known_entry_points == 0u);
    CHECK(disp.vi_retrace_count() == 0u);

    std::cout << "test_prod_ppc_hle_dispatcher: " << g_assertions
              << " assertions, " << g_failures << " failures.\n";
    return (g_failures == 0 && g_assertions >= 32) ? 0 : 1;
}

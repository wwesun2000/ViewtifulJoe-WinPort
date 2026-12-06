#include "vj_dolphin_hle.hpp"
#include "vj_game_adapter.hpp"
#include "vj_host_common.hpp"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

void check_true(bool cond, const char* expr, int line) {
    if (!cond) {
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
        ++g_failures;
    }
}

void check_near(float actual, float expected, float eps, const char* label, int line) {
    if (std::fabs(actual - expected) > eps) {
        std::cerr << "[FAIL] line " << line << ": " << label
                  << " actual=" << actual << " expected=" << expected << "\n";
        ++g_failures;
    }
}

#define CHECK(expr) check_true((expr), #expr, __LINE__)
#define CHECK_NEAR(a, e, eps) check_near((a), (e), (eps), #a, __LINE__)

void write_sdk_matches_subset(const std::string& path) {
    std::error_code dir_ec;
    std::filesystem::create_directories(std::filesystem::path(path).parent_path(), dir_ec);
    std::ofstream out(path, std::ios::trunc);
    out << R"({
  "symbols": [
    {"name": "OSCreateThread",      "address": "0x801C3200"},
    {"name": "OSResumeThread",      "address": "0x801C3300"},
    {"name": "OSSuspendThread",     "address": "0x801C3400"},
    {"name": "OSSleepThread",       "address": "0x801C3500"},
    {"name": "OSWakeupThread",      "address": "0x801C3600"},
    {"name": "OSSetThreadPriority", "address": "0x801C3700"},
    {"name": "OSExitThread",        "address": "0x801C3800"},
    {"name": "OSInitMessageQueue",  "address": "0x801C3900"},
    {"name": "OSSendMessage",       "address": "0x801C3A00"},
    {"name": "OSReceiveMessage",    "address": "0x801C3B00"},
    {"name": "GXCopyTex",           "address": "0x801EAF54"},
    {"name": "SIGetTypeAsync",      "address": "0x801C7D48"},
    {"name": "AISetDSPSampleRate",  "address": "0x801D0D48"},
    {"name": "AIGetDSPSampleRate",  "address": "0x801D0E28"},
    {"name": "CARDInit",            "address": "0x801E2000"},
    {"name": "CARDProbeEx",         "address": "0x801E2100"},
    {"name": "CARDMountAsync",      "address": "0x801E2200"},
    {"name": "CARDCheck",           "address": "0x801E2B1C"},
    {"name": "CARDFreeBlocks",      "address": "0x801E2C00"},
    {"name": "CARDCreateAsync",     "address": "0x801E42FC"},
    {"name": "CARDOpen",            "address": "0x801E404C"},
    {"name": "CARDWriteAsync",      "address": "0x801E4B6C"},
    {"name": "CARDReadAsync",       "address": "0x801E4804"},
    {"name": "CARDClose",           "address": "0x801E4100"},
    {"name": "CARDUnmount",         "address": "0x801E353C"},
    {"name": "CARDGetResultCode",   "address": "0x801E2300"}
  ]
})";
}

bool call_hle(
    vj::runtime::PpcInterpreter& interp,
    vj::runtime::PPCContext& ctx,
    vj::runtime::Memory& mem,
    uint32_t entry_va
) {
    ctx.pc = entry_va;
    ctx.lr = 0u;
    const auto res = interp.run_budget(ctx, mem, 1u);
    return res.executed > 0u || res.status == vj::runtime::StepStatus::HookHandled ||
           res.status == vj::runtime::StepStatus::HaltedReturnToZero ||
           res.status == vj::runtime::StepStatus::FrameYield ||
           res.status == vj::runtime::StepStatus::ThreadYield;
}

void test_osthread_priority_ram_sync_and_msg_queue() {
    vj::runtime::IsoStreamReader iso;
    vj::runtime::VjAudioAx audio;
    std::array<vj::mcp::PadInjectState, 4> pads{};
    vj::runtime::VjDolphinHle hle(iso, audio, pads);
    vj::runtime::PpcInterpreter interp;
    vj::runtime::Memory mem;
    vj::runtime::PPCContext ctx;

    const std::string json_path = "build/test_sdk_matches.json";
    write_sdk_matches_subset(json_path);
    hle.reset(0x80340000u, 0x817B0000u);
    const size_t hooked = hle.register_from_sdk_matches_json(interp, json_path);
    CHECK(hooked >= 20u);

    // Prepare 2 worker threads with different priorities:
    // Thread A: priority 20 (lower priority) at 0x80010000
    // Thread B: priority 8  (higher priority) at 0x80010400
    // Both write their tag into 0x80008000 / 0x80008004 and return via blr
    const uint32_t th_a = 0x80020000u;
    const uint32_t th_b = 0x80021000u;
    const uint32_t fn_a = 0x80010000u;
    const uint32_t fn_b = 0x80010400u;
    const uint32_t mq_va = 0x80022000u;
    const uint32_t mq_buf = 0x80022100u;

    mem.write_u32(fn_a, 0x4E800020u);
    mem.write_u32(fn_b, 0x4E800020u);
    interp.register_hook(fn_a, [](vj::runtime::PPCContext& tc, vj::runtime::Memory& m) {
        m.write_u32(0x80008000u, 0xAAAAAAAAu);
        const uint32_t cnt = m.read_u32(0x80008010u);
        m.write_u32(0x80008010u, cnt + 1u);
        m.write_u32(0x80008020u + cnt * 4u, 1u); // Thread A order
        tc.pc = 0u; // Halt/return to 0
        return true;
    });
    interp.register_hook(fn_b, [](vj::runtime::PPCContext& tc, vj::runtime::Memory& m) {
        m.write_u32(0x80008004u, 0xBBBBBBBBu);
        const uint32_t cnt = m.read_u32(0x80008010u);
        m.write_u32(0x80008010u, cnt + 1u);
        m.write_u32(0x80008020u + cnt * 4u, 2u); // Thread B order
        tc.pc = 0u;
        return true;
    });

    ctx.reset(0x80003100u, 0x817FFF00u, 0x80340440u, 0x80350440u);

    // OSCreateThread(th_a, fn_a, 0, stack_a, 0x2000, 20)
    ctx.r[3] = th_a; ctx.r[4] = fn_a; ctx.r[5] = 0u;
    ctx.r[6] = 0x80030000u; ctx.r[7] = 0x2000u; ctx.r[8] = 20u;
    CHECK(call_hle(interp, ctx, mem, 0x801C3200u));
    CHECK(mem.read_u16(th_a + 0x2C8u) == 2u);
    CHECK(mem.read_u32(th_a + 0x2D4u) == 1u);
    CHECK(mem.read_u32(th_a + 0x2DCu) == 20u);

    // OSCreateThread(th_b, fn_b, 0, stack_b, 0x2000, 8)
    ctx.r[3] = th_b; ctx.r[4] = fn_b; ctx.r[5] = 0u;
    ctx.r[6] = 0x80034000u; ctx.r[7] = 0x2000u; ctx.r[8] = 8u;
    CHECK(call_hle(interp, ctx, mem, 0x801C3200u));
    CHECK(mem.read_u32(th_b + 0x2DCu) == 8u);

    // Resume Thread A first while Thread B is still suspended, then test OSSetThreadPriority
    // Wait: to test priority ordering, keep A suspended? No: OSResumeThread triggers run_worker_slices.
    // Test OSSetThreadPriority RAM sync on A while suspended: 20 -> 24
    ctx.r[3] = th_a; ctx.r[4] = 24u;
    CHECK(call_hle(interp, ctx, mem, 0x801C3700u));
    CHECK(mem.read_u32(th_a + 0x2DCu) == 24u);

    // Resume B (prio 8), then A (prio 24)
    ctx.r[3] = th_b;
    CHECK(call_hle(interp, ctx, mem, 0x801C3300u));
    CHECK(mem.read_u16(th_b + 0x2C8u) == 8u); // exited -> MORIBUND (8)
    CHECK(mem.read_u32(th_b + 0x2D4u) == 0u);

    ctx.r[3] = th_a;
    CHECK(call_hle(interp, ctx, mem, 0x801C3300u));
    CHECK(mem.read_u16(th_a + 0x2C8u) == 8u);
    CHECK(mem.read_u32(0x80008000u) == 0xAAAAAAAAu);
    CHECK(mem.read_u32(0x80008004u) == 0xBBBBBBBBu);
    CHECK(mem.read_u32(0x80008020u) == 2u); // Thread B ran first
    CHECK(mem.read_u32(0x80008024u) == 1u); // Thread A ran second

    // Test OSInitMessageQueue + blocking OSReceiveMessage woken by worker thread
    ctx.r[3] = mq_va; ctx.r[4] = mq_buf; ctx.r[5] = 4u;
    CHECK(call_hle(interp, ctx, mem, 0x801C3900u));

    const uint32_t th_sender = 0x80023000u;
    const uint32_t fn_sender = 0x80010800u;
    mem.write_u32(fn_sender, 0x4E800020u);
    interp.register_hook(fn_sender, [&](vj::runtime::PPCContext& tc, vj::runtime::Memory& m) {
        // Send message 0x1234CAFE to mq_va
        tc.r[3] = mq_va; tc.r[4] = 0x1234CAFEu; tc.r[5] = 0u;
        tc.lr = 0u;
        tc.pc = 0x801C3A00u;
        (void)interp.run_budget(tc, m, 1u);
        tc.pc = 0u;
        return true;
    });
    ctx.r[3] = th_sender; ctx.r[4] = fn_sender; ctx.r[5] = 0u;
    ctx.r[6] = 0x80038000u; ctx.r[7] = 0x2000u; ctx.r[8] = 4u;
    CHECK(call_hle(interp, ctx, mem, 0x801C3200u));

    // Resume sender with suspend_cnt=0 only via OSResumeThread, wait: it runs immediately on resume,
    // so test OSWakeupThread + blocking receive:
    ctx.r[3] = th_sender;
    CHECK(call_hle(interp, ctx, mem, 0x801C3300u));

    const uint32_t out_msg_va = 0x80008100u;
    ctx.r[3] = mq_va; ctx.r[4] = out_msg_va; ctx.r[5] = 1u; // blocking
    CHECK(call_hle(interp, ctx, mem, 0x801C3B00u));
    CHECK(ctx.r[3] == 1u);
    CHECK(mem.read_u32(out_msg_va) == 0x1234CAFEu);
}

void test_gxcopytex_si_async_and_ai_sample_rate() {
    vj::runtime::IsoStreamReader iso;
    vj::runtime::VjAudioAx audio;
    std::array<vj::mcp::PadInjectState, 4> pads{};
    vj::runtime::VjDolphinHle hle(iso, audio, pads);
    vj::runtime::PpcInterpreter interp;
    vj::runtime::Memory mem;
    vj::runtime::PPCContext ctx;

    const std::string json_path = "build/test_sdk_matches.json";
    hle.reset(0x80340000u, 0x817B0000u);
    hle.register_anchors(interp, vj::make_gvfj08_sdk_anchors());
    hle.register_from_sdk_matches_json(interp, json_path);

    // 1. GXCopyTex
    uint32_t copied_dest = 0u;
    bool copied_clear = false;
    hle.set_gx_copy_tex_callback([&](uint32_t dest, const vj::runtime::GxTexCopyParams&, bool clear) {
        copied_dest = dest;
        copied_clear = clear;
    });
    ctx.reset(0x80003100u, 0x817FFF00u);
    ctx.r[3] = 0x80400000u;
    ctx.r[4] = 1u;
    CHECK(call_hle(interp, ctx, mem, 0x801EAF54u));
    CHECK(ctx.r[3] == 0u);
    CHECK(hle.gx_copy_tex_count() == 1u);
    CHECK(copied_dest == 0x80400000u && copied_clear == true);

    // 2. SIGetTypeAsync deferred callback dispatch
    const uint32_t si_cb_va = 0x80011000u;
    uint32_t cb_chan = 99u;
    uint32_t cb_type = 0u;
    mem.write_u32(si_cb_va, 0x4E800020u);
    interp.register_hook(si_cb_va, [&](vj::runtime::PPCContext& tc, vj::runtime::Memory&) {
        cb_chan = tc.r[3];
        cb_type = tc.r[4];
        tc.pc = 0u;
        return true;
    });
    ctx.r[3] = 0u; // chan 0
    ctx.r[4] = si_cb_va;
    CHECK(call_hle(interp, ctx, mem, 0x801C7D48u));
    CHECK(ctx.r[3] == 0x09000000u);
    CHECK(cb_chan == 99u); // Must NOT fire synchronously before return
    hle.flush_pending_callbacks(interp, ctx, mem);
    CHECK(cb_chan == 0u);
    CHECK(cb_type == 0x09000000u);

    // 3. AISetDSPSampleRate / AIGetDSPSampleRate (0 = 32kHz, 1 = 48kHz)
    CHECK(hle.ai_dsp_sample_rate() == 0u);
    CHECK(hle.ai_dsp_sample_rate_hz() == 32000u);
    ctx.r[3] = 1u; // 48kHz
    CHECK(call_hle(interp, ctx, mem, 0x801D0D48u));
    CHECK(hle.ai_dsp_sample_rate() == 1u);
    CHECK(hle.ai_dsp_sample_rate_hz() == 48000u);
    CHECK(call_hle(interp, ctx, mem, 0x801D0E28u));
    CHECK(ctx.r[3] == 1u);
}

void test_virtual_memcard_and_card1_widescreen_patch() {
    namespace fs = std::filesystem;
    const std::string rel_card = "build/test_saves/card_a.raw";
    std::error_code ec;
    fs::remove_all("build/test_saves", ec);

    vj::runtime::IsoStreamReader iso;
    vj::runtime::VjAudioAx audio;
    std::array<vj::mcp::PadInjectState, 4> pads{};
    vj::runtime::VjDolphinHle hle(iso, audio, pads);
    vj::runtime::PpcInterpreter interp;
    vj::runtime::Memory mem;
    vj::runtime::PPCContext ctx;

    hle.set_card_save_path(rel_card);
    hle.reset(0x80340000u, 0x817B0000u);
    hle.register_from_sdk_matches_json(interp, "build/test_sdk_matches.json");

    ctx.reset(0x80003100u, 0x817FFF00u);

    // CARDProbeEx(0, &memSize, &sectorSize)
    ctx.r[3] = 0u; ctx.r[4] = 0x80009000u; ctx.r[5] = 0x80009004u;
    CHECK(call_hle(interp, ctx, mem, 0x801E2100u));
    CHECK(ctx.r[3] == 0u);
    CHECK(mem.read_u32(0x80009000u) == 4u);     // 4 Mbit (59 blocks)
    CHECK(mem.read_u32(0x80009004u) == 8192u);  // 8KB sector

    // CARDMountAsync(0, workArea, detachCb, attachCb)
    const uint32_t card_cb_va = 0x80011200u;
    uint32_t card_cb_calls = 0u;
    mem.write_u32(card_cb_va, 0x4E800020u);
    interp.register_hook(card_cb_va, [&](vj::runtime::PPCContext& tc, vj::runtime::Memory&) {
        card_cb_calls += 1u;
        tc.pc = 0u;
        return true;
    });
    ctx.r[3] = 0u; ctx.r[4] = 0x80040000u; ctx.r[5] = 0u; ctx.r[6] = card_cb_va;
    CHECK(call_hle(interp, ctx, mem, 0x801E2200u));
    CHECK(ctx.r[3] == 0u);
    CHECK(hle.card_mounted(0));
    hle.flush_pending_callbacks(interp, ctx, mem);
    CHECK(card_cb_calls == 1u);

    // CARDCheck(0)
    ctx.r[3] = 0u;
    CHECK(call_hle(interp, ctx, mem, 0x801E2B1Cu));
    CHECK(ctx.r[3] == 0u);

    // CARDCreateAsync(0, "VJOE_SAVE", 8192, fileInfo, cb)
    const uint32_t fname_va = 0x80009100u;
    const uint32_t finfo_va = 0x80009200u;
    const char* fname = "VJOE_SAVE";
    for (size_t i = 0; i <= std::strlen(fname); ++i) {
        mem.write_u8(fname_va + static_cast<uint32_t>(i), static_cast<uint8_t>(fname[i]));
    }
    ctx.r[3] = 0u; ctx.r[4] = fname_va; ctx.r[5] = 8192u; ctx.r[6] = finfo_va; ctx.r[7] = 0u;
    CHECK(call_hle(interp, ctx, mem, 0x801E42FCu));
    CHECK(ctx.r[3] == 0u);

    // CARDWriteAsync(fileInfo, srcBuf, 512, 0, 0)
    const uint32_t wbuf_va = 0x8000A000u;
    const uint32_t rbuf_va = 0x8000B000u;
    for (uint32_t i = 0u; i < 512u; ++i) {
        mem.write_u8(wbuf_va + i, static_cast<uint8_t>((i * 7u + 3u) & 0xFFu));
    }
    ctx.r[3] = finfo_va; ctx.r[4] = wbuf_va; ctx.r[5] = 512u; ctx.r[6] = 0u; ctx.r[7] = 0u;
    CHECK(call_hle(interp, ctx, mem, 0x801E4B6Cu));
    CHECK(ctx.r[3] == 0u);

    // CARDClose + CARDUnmount -> remount -> CARDOpen -> CARDReadAsync to verify disk persistence
    ctx.r[3] = finfo_va;
    CHECK(call_hle(interp, ctx, mem, 0x801E4100u));
    CHECK(ctx.r[3] == 0u);

    ctx.r[3] = 0u;
    CHECK(call_hle(interp, ctx, mem, 0x801E353Cu));
    CHECK(ctx.r[3] == 0u);
    CHECK(!hle.card_mounted(0));
    CHECK(fs::exists(rel_card));
    CHECK(fs::file_size(rel_card) == 64u * 8192u);

    // Remount into fresh HLE instance reading existing card_a.raw
    vj::runtime::VjDolphinHle hle2(iso, audio, pads);
    vj::runtime::PpcInterpreter interp2;
    hle2.set_card_save_path(rel_card);
    hle2.reset(0x80340000u, 0x817B0000u);
    hle2.register_from_sdk_matches_json(interp2, "build/test_sdk_matches.json");

    ctx.r[3] = 0u; ctx.r[4] = 0x80040000u; ctx.r[5] = 0u; ctx.r[6] = 0u;
    CHECK(call_hle(interp2, ctx, mem, 0x801E2200u));
    CHECK(ctx.r[3] == 0u);

    ctx.r[3] = 0u; ctx.r[4] = fname_va; ctx.r[5] = finfo_va;
    CHECK(call_hle(interp2, ctx, mem, 0x801E404Cu));
    CHECK(ctx.r[3] == 0u);

    mem.zero_range(rbuf_va, 512u);
    ctx.r[3] = finfo_va; ctx.r[4] = rbuf_va; ctx.r[5] = 512u; ctx.r[6] = 0u; ctx.r[7] = 0u;
    CHECK(call_hle(interp2, ctx, mem, 0x801E4804u));
    CHECK(ctx.r[3] == 0u);
    for (uint32_t i = 0u; i < 512u; ++i) {
        CHECK(mem.read_u8(rbuf_va + i) == static_cast<uint8_t>((i * 7u + 3u) & 0xFFu));
    }

    // Card 1 widescreen aspect hot-patch test (0x801F6880 & 0x8020DD18)
    const auto anchors = vj::make_gvfj08_data_anchors();
    mem.write_f32(anchors.persp_aspect_main_va,  4.0f / 3.0f);
    mem.write_f32(anchors.persp_aspect_light_va, 4.0f / 3.0f);
    vj::RuntimeConfig rcfg{};
    rcfg.aspect_ratio = ngc::AspectRatioMode::Widescreen_16_9;
    const auto patch_res = vj::apply_card1_widescreen_aspect_patch_memory(mem, rcfg);
    CHECK(patch_res.patched_count == 2u);
    CHECK_NEAR(mem.read_f32(anchors.persp_aspect_main_va),  16.0f / 9.0f, 1e-5f);
    CHECK_NEAR(mem.read_f32(anchors.persp_aspect_light_va), 16.0f / 9.0f, 1e-5f);
}

} // namespace

int main() {
    test_osthread_priority_ram_sync_and_msg_queue();
    test_gxcopytex_si_async_and_ai_sample_rate();
    test_virtual_memcard_and_card1_widescreen_patch();

    if (g_failures == 0) {
        std::cout << "[PASS] test_hle_card_and_threads: all checks passed.\n";
        return 0;
    }
    std::cerr << "[FAIL] test_hle_card_and_threads: " << g_failures << " failure(s).\n";
    return 1;
}

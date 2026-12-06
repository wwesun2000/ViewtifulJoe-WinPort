#include "runtime/vj_tas_savestate_rewind_mgr.hpp"

#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <utility>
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

#define VJ_CHECK(expr) check_true(static_cast<bool>(expr), #expr, __LINE__)

constexpr std::size_t kTestTrackedMem1Bytes = 65536u; // 16 pages of 4 KiB

void mutate_mem1_frame(
    vj::runtime::PPCContext& ctx,
    vj::runtime::Memory& mem,
    uint32_t frame,
    const vj::runtime::TasPadFrame& pad,
    std::vector<std::pair<std::size_t, std::size_t>>& out_dirty) {
    out_dirty.clear();
    const std::size_t off_a = static_cast<std::size_t>((frame * 137u) % (kTestTrackedMem1Bytes - 16u));
    const std::size_t off_b = static_cast<std::size_t>(((frame * 521u) + 4096u) % (kTestTrackedMem1Bytes - 16u));

    const uint32_t val_a = 0x10000000u ^ (frame * 0x01010101u) ^ static_cast<uint32_t>(pad.buttons);
    const uint32_t val_b = 0xA55A0000u + frame;

    (void)mem.write_u32(vj::runtime::kGcRamBase + static_cast<uint32_t>(off_a), val_a);
    (void)mem.write_u32(vj::runtime::kGcRamBase + static_cast<uint32_t>(off_b), val_b);
    out_dirty.emplace_back(off_a, 4u);
    out_dirty.emplace_back(off_b, 4u);

    ctx.r[3] = val_a;
    ctx.r[4] = val_b;
    ctx.r[5] = frame;
    ctx.pc   = vj::runtime::kGcRamBase + (frame * 4u);
    ctx.insn_count += 250ull;
}

} // namespace

int main() {
    using namespace vj::runtime;

    RewindMgrConfig cfg{};
    cfg.max_ring_frames        = 256u;
    cfg.canary_interval_frames = 25u;
    cfg.tracked_mem1_bytes     = kTestTrackedMem1Bytes;
    cfg.verifier_page_bytes    = 4096u;

    VjTasSavestateRewindMgr mgr(cfg);
    VJ_CHECK(mgr.mode() == RewindSupervisorMode::Idle);

    Memory mem;
    PPCContext ctx{};
    ctx.reset(vj::runtime::kGcRamBase);
    mem.reset();

    // Seed initial MEM1 pattern
    for (uint32_t i = 0u; i < 64u; ++i) {
        (void)mem.write_u32(kGcRamBase + i * 4u, 0xCAFE0000u + i);
    }

    TasMovieMetadata meta{};
    meta.game_id     = "GVFJ08";
    meta.seed        = 0x12345678u;
    meta.description = "200-frame rewind test";

    VJ_CHECK(mgr.begin_recording(meta, ctx, mem));
    VJ_CHECK(mgr.mode() == RewindSupervisorMode::Recording);
    VJ_CHECK(mgr.current_frame() == 0ull);
    VJ_CHECK(mgr.ring_size() == 1u);

    // Keep ground-truth byte snapshot of frame 50
    std::vector<uint8_t> frame50_mem_truth(kTestTrackedMem1Bytes, uint8_t{0});
    PPCContext frame50_ctx_truth{};
    uint32_t frame50_crc_truth = 0u;

    std::vector<std::pair<std::size_t, std::size_t>> dirty;
    for (uint32_t f = 1u; f <= 200u; ++f) {
        TasPadFrame pad{};
        pad.buttons   = static_cast<uint16_t>((f % 4u == 0u) ? 0x0100u : 0x0001u);
        pad.l_trigger = static_cast<uint8_t>(f & 0xFFu);
        pad.r_trigger = static_cast<uint8_t>((200u - f) & 0xFFu);
        pad.stick_x   = static_cast<int8_t>((f % 60u) - 30);
        pad.stick_y   = static_cast<int8_t>((f % 40u) - 20);

        mutate_mem1_frame(ctx, mem, f, pad, dirty);
        const auto step = mgr.step_record_frame(pad, ctx, mem, dirty);
        if (f == 1u || f == 50u || f == 100u || f == 200u) {
            VJ_CHECK(step.ok);
            VJ_CHECK(step.frame_index == f);
        }
        if (f == 50u) {
            std::memcpy(frame50_mem_truth.data(), mem.raw_ram(), kTestTrackedMem1Bytes);
            frame50_ctx_truth = ctx;
            frame50_crc_truth = step.mem1_crc32;
            VJ_CHECK(step.canary_added);
        }
    }

    VJ_CHECK(mgr.current_frame() == 200ull);
    VJ_CHECK(mgr.recorder().total_frames() == 200u);
    VJ_CHECK(mgr.ring_size() == 201u);
    VJ_CHECK(mgr.canaries().size() == 9u); // frames 0, 25, 50, 75, 100, 125, 150, 175, 200

    // Persist 200-frame .dtm movie before rewinding
    const std::filesystem::path tmp_dir =
        std::filesystem::temp_directory_path() / "vj_tas_rewind_mgr_test_w34";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir, ec);
    const std::filesystem::path dtm_path = tmp_dir / "vj_200f_run.dtm";

    VJ_CHECK(mgr.save_dtm_file(dtm_path) == TasDtmStatus::Ok);
    const auto loaded = VjTasSavestateRewindMgr::load_dtm_file(dtm_path, "GVFJ08");
    VJ_CHECK(loaded.status == TasDtmStatus::Ok);
    VJ_CHECK(loaded.movie.game_id == "GVFJ08");
    VJ_CHECK(loaded.movie.frames.size() == 200u);
    VJ_CHECK(loaded.movie.canaries.size() == 9u);

    // Confirm frame 200 MEM1 differs from frame 50 before rewind
    VJ_CHECK(std::memcmp(mem.raw_ram(), frame50_mem_truth.data(), kTestTrackedMem1Bytes) != 0);

    // Rewind 1 step: 200 -> 199
    uint64_t restored_one = 0ull;
    VJ_CHECK(mgr.rewind_one_step(ctx, mem, &restored_one));
    VJ_CHECK(restored_one == 199ull);
    VJ_CHECK(mgr.current_frame() == 199ull);

    // Instant rewind from frame 199 back to frame 50
    VJ_CHECK(mgr.rewind_to_frame(50ull, ctx, mem));
    VJ_CHECK(mgr.current_frame() == 50ull);
    VJ_CHECK(mgr.recorder().total_frames() == 50u);

    // Byte-identical MEM1 + exact PPCContext verification at frame 50
    VJ_CHECK(std::memcmp(mem.raw_ram(), frame50_mem_truth.data(), kTestTrackedMem1Bytes) == 0);
    VJ_CHECK(ctx.r[3] == frame50_ctx_truth.r[3]);
    VJ_CHECK(ctx.r[4] == frame50_ctx_truth.r[4]);
    VJ_CHECK(ctx.r[5] == 50u);
    VJ_CHECK(ctx.pc == frame50_ctx_truth.pc);
    VJ_CHECK(ctx.insn_count == frame50_ctx_truth.insn_count);

    // Desync verifier confirms zero mismatch at frame 50
    const auto desync_ok = mgr.check_desync_at_frame(50ull, ctx, mem);
    VJ_CHECK(desync_ok.identical);
    VJ_CHECK(!desync_ok.mem1_mismatch);
    VJ_CHECK(!desync_ok.gpr_mismatch);

    // Deliberate 1-bit MEM1 corruption triggers desync detection
    mem.raw_ram()[128] ^= 0x01u;
    const auto desync_bad = mgr.check_desync_at_frame(50ull, ctx, mem);
    VJ_CHECK(!desync_bad.identical);
    VJ_CHECK(desync_bad.mem1_mismatch);
    mem.raw_ram()[128] ^= 0x01u;

    // Replay the persisted 200-frame DTM movie from frame 0 and check canary at frame 50
    mem.reset();
    ctx.reset(vj::runtime::kGcRamBase);
    for (uint32_t i = 0u; i < 64u; ++i) {
        (void)mem.write_u32(kGcRamBase + i * 4u, 0xCAFE0000u + i);
    }
    VJ_CHECK(mgr.begin_replay_dtm(loaded.movie, ctx, mem));
    VJ_CHECK(mgr.mode() == RewindSupervisorMode::Replaying);

    bool frame50_canary_matched = false;
    for (uint32_t f = 1u; f <= 50u; ++f) {
        TasPadFrame replayed_pad{};
        mutate_mem1_frame(ctx, mem, f, VjTasSavestateRewindMgr::from_dtm_pad(loaded.movie.frames[f - 1u]), dirty);
        const auto step = mgr.step_replay_frame(replayed_pad, ctx, mem, dirty);
        if (f == 50u) {
            VJ_CHECK(step.ok);
            VJ_CHECK(step.mem1_crc32 == frame50_crc_truth);
            VJ_CHECK(step.canary_check.has_canary);
            frame50_canary_matched = step.canary_check.matched;
        }
    }
    VJ_CHECK(frame50_canary_matched);

    // Export .vjrec bytes check
    const auto vjrec = mgr.export_vjrec_bytes();
    VJ_CHECK(!vjrec.empty());

    std::filesystem::remove_all(tmp_dir, ec);

    std::cout << "work34 test_tas_savestate_rewind_mgr: "
              << g_assertions << " assertions, " << g_failures << " failures\n";
    return (g_failures == 0 && g_assertions >= 28) ? 0 : 1;
}

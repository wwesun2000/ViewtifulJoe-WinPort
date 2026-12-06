#include "vj_mcp_memory_watch.hpp"

#include <bit>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace {

int g_passed = 0;
int g_failed = 0;

void check_impl(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define CHECK(expr) check_impl((expr), #expr, __LINE__)

struct MockMem1 {
    std::vector<uint8_t> ram;

    MockMem1() : ram(vj::mcp::mem_anchors::kMem1SizeBytes, 0u) {}

    void write_be_u32(uint32_t vaddr, uint32_t val) {
        uint32_t off = 0u;
        if (!vj::mcp::VjMcpMemoryWatch::try_mem1_offset(vaddr, off) || off + 4u > ram.size()) {
            return;
        }
        ram[off + 0u] = static_cast<uint8_t>((val >> 24u) & 0xFFu);
        ram[off + 1u] = static_cast<uint8_t>((val >> 16u) & 0xFFu);
        ram[off + 2u] = static_cast<uint8_t>((val >> 8u) & 0xFFu);
        ram[off + 3u] = static_cast<uint8_t>(val & 0xFFu);
    }

    void write_be_f32(uint32_t vaddr, float val) {
        write_be_u32(vaddr, std::bit_cast<uint32_t>(val));
    }

    void write_u8(uint32_t vaddr, uint8_t val) {
        uint32_t off = 0u;
        if (!vj::mcp::VjMcpMemoryWatch::try_mem1_offset(vaddr, off) || off >= ram.size()) {
            return;
        }
        ram[off] = val;
    }

    uint32_t read_be_u32(uint32_t vaddr) const {
        uint32_t off = 0u;
        if (!vj::mcp::VjMcpMemoryWatch::try_mem1_offset(vaddr, off) || off + 4u > ram.size()) {
            return 0u;
        }
        return vj::mcp::VjMcpMemoryWatch::decode_be_u32(ram.data() + off);
    }

    vj::mcp::MemReadCallback make_reader() const {
        return [this](uint32_t vaddr, uint32_t length, std::vector<uint8_t>& out_bytes, std::string& out_err) -> bool {
            uint32_t off = 0u;
            if (!vj::mcp::VjMcpMemoryWatch::is_valid_mem1_range(vaddr, length) ||
                !vj::mcp::VjMcpMemoryWatch::try_mem1_offset(vaddr, off)) {
                out_err = "mock out of bounds";
                return false;
            }
            out_bytes.assign(ram.begin() + static_cast<std::ptrdiff_t>(off),
                             ram.begin() + static_cast<std::ptrdiff_t>(off + length));
            return true;
        };
    }

    vj::mcp::MemWriteCallback make_writer() {
        return [this](uint32_t vaddr, const uint8_t* data, uint32_t length, std::string& out_err) -> bool {
            uint32_t off = 0u;
            if (!vj::mcp::VjMcpMemoryWatch::is_valid_mem1_range(vaddr, length) ||
                !vj::mcp::VjMcpMemoryWatch::try_mem1_offset(vaddr, off)) {
                out_err = "mock write out of bounds";
                return false;
            }
            for (uint32_t i = 0u; i < length; ++i) {
                ram[off + i] = data[i];
            }
            return true;
        };
    }
};

void test_mem1_bounds_and_watchpoints() {
    using namespace vj::mcp;
    VjMcpMemoryWatch watch;
    std::string err;

    // 1) Boundary validation: cached + uncached MEM1 accepted; out-of-range rejected.
    CHECK(VjMcpMemoryWatch::is_valid_mem1_range(mem_anchors::kMem1CachedBase, 4u));
    CHECK(VjMcpMemoryWatch::is_valid_mem1_range(mem_anchors::kMem1UncachedBase + 0x4000u, 16u));
    CHECK(!VjMcpMemoryWatch::is_valid_mem1_range(mem_anchors::kMem1CachedBase + mem_anchors::kMem1SizeBytes, 4u));
    CHECK(!VjMcpMemoryWatch::is_valid_mem1_range(mem_anchors::kMem1CachedBase + mem_anchors::kMem1SizeBytes - 2u, 4u));
    CHECK(!VjMcpMemoryWatch::is_valid_mem1_range(0x00001000u, 4u));
    CHECK(!VjMcpMemoryWatch::is_valid_mem1_range(0xCC008000u, 4u));

    // 2) Add watchpoints and test Read / Write / Value-Change / Match-Value filtering.
    const uint32_t wp_bad = watch.add_watchpoint(0xCC008000u, 4u, WatchAccessKind::Write, "mmio", err);
    CHECK(wp_bad == 0u && !err.empty());

    const uint32_t wp_w = watch.add_watchpoint(
        mem_anchors::kGTitleCtxBssAddr, 16u, WatchAccessKind::Write, "title_fsm", err, true
    );
    CHECK(wp_w != 0u && err.empty());

    const uint32_t wp_r = watch.add_watchpoint(
        mem_anchors::kPort0HeldAddr, 4u, WatchAccessKind::Read, "pad_poll", err, false, 0x0100u
    );
    CHECK(wp_r != 0u && err.empty());

    // Same value write ignored because only_on_value_change=true
    CHECK(watch.notify_memory_access(
        mem_anchors::kGTitleCtxBssAddr, 4u, WatchAccessKind::Write, 0x04000000u, 0x04000000u,
        mem_anchors::kMem1CachedBase | 0x0019F2D0u, 100u
    ) == 0u);

    // Changed value inside [kGTitleCtxBssAddr, +16) triggers wp_w
    CHECK(watch.notify_memory_access(
        mem_anchors::kGTitleCtxBssAddr + 12u, 4u, WatchAccessKind::Write, 0u, 5u,
        mem_anchors::kMem1CachedBase | 0x001A5390u, 101u
    ) == 1u);

    // Read on port0_held with non-matching value ignored; matching value triggers wp_r
    CHECK(watch.notify_memory_access(
        mem_anchors::kPort0HeldAddr, 4u, WatchAccessKind::Read, 0u, 0x0000u,
        mem_anchors::kMem1CachedBase | 0x000F944Cu, 102u
    ) == 0u);
    CHECK(watch.notify_memory_access(
        mem_anchors::kPort0HeldAddr, 4u, WatchAccessKind::Read, 0u, 0x0100u,
        mem_anchors::kMem1CachedBase | 0x000F944Cu, 103u
    ) == 1u);

    CHECK(watch.hit_history().size() == 2u);
    CHECK(watch.hit_history()[0].watchpoint_id == wp_w);
    CHECK(watch.hit_history()[1].watchpoint_id == wp_r);

    // Disable & remove
    CHECK(watch.set_watchpoint_enabled(wp_w, false));
    CHECK(watch.notify_memory_access(
        mem_anchors::kGTitleCtxBssAddr, 4u, WatchAccessKind::Write, 1u, 2u,
        mem_anchors::kMem1CachedBase | 0x0019F2D0u, 104u
    ) == 0u);
    CHECK(watch.remove_watchpoint(wp_w));
    CHECK(!watch.remove_watchpoint(9999u));

    const std::string hits_json = VjMcpMemoryWatch::format_hit_history_json(watch.hit_history());
    CHECK(hits_json.find("\"count\":2") != std::string::npos);
    CHECK(hits_json.find("\"label\":\"title_fsm\"") != std::string::npos);
}

void test_freeze_engine_safety_and_apply() {
    using namespace vj::mcp;
    MockMem1 mem;
    VjMcpMemoryWatch watch;
    std::string err;

    // Low OS memory (< 0x3100), misaligned U32, and out-of-MEM1 must be rejected.
    CHECK(watch.add_freeze(mem_anchors::kMem1CachedBase | 0x00000100u, FreezeWidth::U32, 1u, "low_os", err) == 0u);
    CHECK(watch.add_freeze(mem_anchors::kMem1CachedBase | 0x00010002u, FreezeWidth::U32, 1u, "unaligned", err) == 0u);
    CHECK(watch.add_freeze(mem_anchors::kMem1CachedBase + mem_anchors::kMem1SizeBytes, FreezeWidth::U8, 1u, "oob", err) == 0u);

    // Valid U32, U16, U8 freezes in safe MEM1
    const uint32_t addr_u32 = mem_anchors::kMem1CachedBase | 0x00400100u;
    const uint32_t addr_u16 = mem_anchors::kMem1CachedBase | 0x00400104u;
    const uint32_t addr_u8  = mem_anchors::kMem1CachedBase | 0x00400106u;

    const uint32_t f32 = watch.add_freeze(addr_u32, FreezeWidth::U32, 0x12345678u, "vfx_gauge", err);
    const uint32_t f16 = watch.add_freeze(addr_u16, FreezeWidth::U16, 0xABCDu, "hp_val", err);
    const uint32_t f8  = watch.add_freeze(addr_u8,  FreezeWidth::U8,  0x5Au, "lives", err);
    CHECK(f32 != 0u && f16 != 0u && f8 != 0u);

    // Pause master gate -> all skipped
    watch.set_freeze_master_enabled(false);
    const FreezeApplyReport paused = watch.apply_freezes(mem.make_writer());
    CHECK(paused.applied_count == 0u && paused.skipped_count == 3u && paused.failed_count == 0u);

    // Re-enable master gate, disable f16 -> 2 applied, 1 skipped
    watch.set_freeze_master_enabled(true);
    CHECK(watch.set_freeze_enabled(f16, false));
    const FreezeApplyReport rep1 = watch.apply_freezes(mem.make_writer());
    CHECK(rep1.applied_count == 2u && rep1.skipped_count == 1u && rep1.failed_count == 0u);
    CHECK(mem.read_be_u32(addr_u32) == 0x12345678u);
    CHECK(mem.read_be_u32(addr_u16) == 0x00005A00u);

    // Update value & re-enable f16
    CHECK(watch.set_freeze_enabled(f16, true));
    CHECK(watch.update_freeze_value(f16, 0x000F1337u)); // masked to 0x1337
    const FreezeApplyReport rep2 = watch.apply_freezes(mem.make_writer());
    CHECK(rep2.applied_count == 3u && rep2.failed_count == 0u);
    CHECK(mem.read_be_u32(addr_u16) == 0x13375A00u);
}

void test_diff_be_ranges_and_snapshots() {
    using namespace vj::mcp;
    MockMem1 mem;
    VjMcpMemoryWatch watch;
    std::string err;

    const uint32_t base = mem_anchors::kMem1CachedBase | 0x00410000u;
    mem.write_be_u32(base + 0u,  0x00000010u);
    mem.write_be_u32(base + 4u,  0xAABBCCDDu);
    mem.write_be_u32(base + 8u,  0x00000020u);
    mem.write_be_u32(base + 12u, 0x11223344u);

    CHECK(watch.capture_snapshot("f10", base, 16u, 10u, mem.make_reader(), err));

    // Mutate word 0 (+5) and word 2 (byte +9 only)
    mem.write_be_u32(base + 0u, 0x00000015u);
    mem.write_u8(base + 9u, 0xFFu);

    RangeDiffResult live_diff;
    CHECK(watch.diff_snapshot_against_live("f10", mem.make_reader(), live_diff, err));
    CHECK(live_diff.bytes_compared == 16u);
    CHECK(live_diff.changed_byte_count == 2u);
    CHECK(live_diff.changed_word_count == 2u);
    CHECK(live_diff.byte_runs.size() == 2u);
    CHECK(live_diff.word_diffs.size() == 2u);
    CHECK(live_diff.word_diffs[0].offset == 0u);
    CHECK(live_diff.word_diffs[0].signed_delta == 5ll);
    CHECK(live_diff.word_diffs[1].offset == 8u);
    CHECK(live_diff.word_diffs[1].xor_mask == 0x00FF0000u);

    const std::string diff_json = VjMcpMemoryWatch::format_diff_json(live_diff);
    CHECK(diff_json.find("\"changed_word_count\":2") != std::string::npos);
    CHECK(diff_json.find("\"delta\":5") != std::string::npos);

    // Size mismatch rejected
    RangeDiffResult bad_diff;
    CHECK(!VjMcpMemoryWatch::diff_be_ranges(base, {1, 2, 3, 4}, {1, 2}, bad_diff, err));
    CHECK(!err.empty());
}

void test_gsys_and_title_ctx_decoders() {
    using namespace vj::mcp;
    MockMem1 mem;
    std::string err;

    // Populate g_sys pointer + flags + verified g_sys struct fields
    const uint32_t g_sys_addr = mem_anchors::kMem1CachedBase | 0x00500000u;
    mem.write_be_u32(mem_anchors::kGSysPtrAddr, g_sys_addr);
    mem.write_be_u32(mem_anchors::kGSysFlagsAddr, 0x08002000u); // soft_reset + fast_title_skip

    mem.write_be_u32(g_sys_addr + mem_anchors::kGSysOffViewportX, 0u);
    mem.write_be_u32(g_sys_addr + mem_anchors::kGSysOffViewportY, 0u);
    mem.write_be_u32(g_sys_addr + mem_anchors::kGSysOffViewportW, 640u);
    mem.write_be_u32(g_sys_addr + mem_anchors::kGSysOffViewportH, 480u);
    mem.write_be_u32(g_sys_addr + mem_anchors::kGSysOffMainLoopFrameCount, 4205u);
    mem.write_be_u32(g_sys_addr + mem_anchors::kGSysOffXfbFrontPtr, mem_anchors::kMem1CachedBase | 0x01000000u);
    mem.write_be_u32(g_sys_addr + mem_anchors::kGSysOffXfbBackPtr,  mem_anchors::kMem1CachedBase | 0x01100000u);
    mem.write_be_u32(g_sys_addr + mem_anchors::kGSysOffXfbActiveDrawPtr, mem_anchors::kMem1CachedBase | 0x01100000u);
    mem.write_be_u32(g_sys_addr + mem_anchors::kGSysOffLastViRetraceCount, 4206u);
    mem.write_be_u32(g_sys_addr + mem_anchors::kGSysOffDifficultyUnlocks, 0x03u); // V-Rated + Ultra V-Rated
    mem.write_be_u32(g_sys_addr + mem_anchors::kGSysOffVfxActiveBitmask, 0x00000005u);
    mem.write_u8(g_sys_addr + mem_anchors::kGSysOffDisplayFadeState, 2u);
    mem.write_be_f32(g_sys_addr + mem_anchors::kGSysOffCameraFovyDeg, 45.5f);

    DecodedGSys gsys;
    CHECK(VjMcpMemoryWatch::decode_g_sys_from_globals(mem.make_reader(), gsys, err));
    CHECK(gsys.base_vaddr == g_sys_addr);
    CHECK(gsys.viewport_w == 640u && gsys.viewport_h == 480u);
    CHECK(gsys.main_loop_frame_counter == 4205u);
    CHECK(gsys.difficulty_unlock_flags == 0x03u);
    CHECK(gsys.v_rated_unlocked && gsys.ultra_v_rated_unlocked);
    CHECK(gsys.vfx_active_bitmask == 0x00000005u);
    CHECK(gsys.display_fade_or_clear == 2u);
    CHECK(gsys.camera_fovy_finite && std::fabs(gsys.camera_fovy_deg - 45.5f) < 1e-4f);
    CHECK(gsys.has_g_sys_flags && gsys.soft_reset_requested && gsys.fast_title_skip_flag);

    const std::string gsys_json = VjMcpMemoryWatch::format_gsys_json(gsys);
    CHECK(gsys_json.find("\"main_loop_frame_counter\":4205") != std::string::npos);
    CHECK(gsys_json.find("\"camera_fovy_deg\":45.5000") != std::string::npos);

    // Populate g_title_ctx at verified BSS anchor (with g_title_ctx_ptr = 0 so fallback kicks in)
    const uint32_t tctx = mem_anchors::kGTitleCtxBssAddr;
    mem.write_u8(tctx + mem_anchors::kTitleOffMajorState, 6u);
    mem.write_u8(tctx + mem_anchors::kTitleOffSubState, 2u);
    mem.write_u8(tctx + mem_anchors::kTitleOffProgScanState, 1u);
    mem.write_u8(tctx + mem_anchors::kTitleOffProgScanCursor, 0u);
    mem.write_u8(tctx + mem_anchors::kTitleOffDifficultyReady, 1u);
    mem.write_be_u32(tctx + mem_anchors::kTitleOffProgScanTimer, 125u);
    mem.write_be_f32(tctx + mem_anchors::kTitleOffTransitionParam, 0.75f);
    mem.write_be_u32(tctx + mem_anchors::kTitleOffIntroFrameCounter, 360u);
    mem.write_be_u32(tctx + mem_anchors::kTitleOffAsyncDatReqHandle, 0x00000007u);
    mem.write_u8(tctx + mem_anchors::kTitleOffTitleMenuPhase, 9u);
    mem.write_be_u32(tctx + mem_anchors::kTitleOffLogoRootObj, mem_anchors::kMem1CachedBase | 0x00600000u);
    mem.write_be_u32(tctx + mem_anchors::kTitleOffDifficultyHdrObj, mem_anchors::kMem1CachedBase | 0x00600400u);

    DecodedGTitleCtx decoded_ctx;
    CHECK(VjMcpMemoryWatch::decode_g_title_ctx_from_globals(mem.make_reader(), decoded_ctx, err));
    CHECK(decoded_ctx.base_vaddr == tctx);
    CHECK(decoded_ctx.major_state == 6 && decoded_ctx.sub_state == 2);
    CHECK(decoded_ctx.stage_label == "6_difficulty_select");
    CHECK(decoded_ctx.prog_scan_timer_frames == 125u);
    CHECK(decoded_ctx.transition_param_finite && std::fabs(decoded_ctx.title_transition_param - 0.75f) < 1e-5f);
    CHECK(decoded_ctx.intro_frame_counter == 360u);
    CHECK(decoded_ctx.title_menu_phase == 9);

    const std::string ctx_json = VjMcpMemoryWatch::format_title_ctx_json(decoded_ctx);
    CHECK(ctx_json.find("\"stage_label\":\"6_difficulty_select\"") != std::string::npos);

    // Non-finite camera_fovy_deg serializes safely to null (valid JSON)
    mem.write_be_u32(g_sys_addr + mem_anchors::kGSysOffCameraFovyDeg, 0x7FC00000u); // quiet NaN
    DecodedGSys nan_sys;
    CHECK(VjMcpMemoryWatch::decode_g_sys_at(g_sys_addr, mem.make_reader(), nan_sys, err));
    CHECK(!nan_sys.camera_fovy_finite);
    CHECK(VjMcpMemoryWatch::format_gsys_json(nan_sys).find("\"camera_fovy_deg\":null") != std::string::npos);
}

} // namespace

int main() {
    test_mem1_bounds_and_watchpoints();
    test_freeze_engine_safety_and_apply();
    test_diff_be_ranges_and_snapshots();
    test_gsys_and_title_ctx_decoders();

    std::cout << "test_mcp_memory_watch: " << g_passed << " passed, " << g_failed << " failed\n";
    return g_failed == 0 ? 0 : 1;
}

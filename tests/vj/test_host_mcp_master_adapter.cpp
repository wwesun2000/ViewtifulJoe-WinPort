#include "mcp/vj_host_mcp_master_adapter.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

int g_assertions = 0;

void require_true(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expr);
        std::exit(1);
    }
}

#define CHECK(expr) require_true((expr), #expr, __LINE__)

void write_be_u32(std::vector<uint8_t>& mem, uint32_t offset, uint32_t val) {
    mem[offset + 0u] = static_cast<uint8_t>((val >> 24u) & 0xFFu);
    mem[offset + 1u] = static_cast<uint8_t>((val >> 16u) & 0xFFu);
    mem[offset + 2u] = static_cast<uint8_t>((val >> 8u) & 0xFFu);
    mem[offset + 3u] = static_cast<uint8_t>(val & 0xFFu);
}

void write_be_f32(std::vector<uint8_t>& mem, uint32_t offset, float val) {
    uint32_t bits = 0u;
    std::memcpy(&bits, &val, sizeof(bits));
    write_be_u32(mem, offset, bits);
}

class MockMcpDebugTarget final : public vj::mcp::IMcpDebugTarget {
public:
    MockMcpDebugTarget()
        : mem1_(vj::mcp::struct_insp_anchors::kMem1SizeBytes, uint8_t{0}) {
        using namespace vj::mcp::struct_insp_anchors;
        const uint32_t g_sys_va = kMem1CachedBase | 0x00400000u;
        write_be_u32(mem1_, kGSysPtrAddr & 0x01FFFFFFu, g_sys_va);
        const uint32_t g_sys_off = g_sys_va & 0x01FFFFFFu;
        write_be_f32(mem1_, g_sys_off + kGSysOffViewportX, 0.0f);
        write_be_f32(mem1_, g_sys_off + kGSysOffViewportY, 0.0f);
        write_be_f32(mem1_, g_sys_off + kGSysOffViewportW, 640.0f);
        write_be_f32(mem1_, g_sys_off + kGSysOffViewportH, 480.0f);
        write_be_u32(mem1_, g_sys_off + kGSysOffMainLoopFrameCount, 420u);
        write_be_u32(mem1_, g_sys_off + kGSysOffVfxActiveBitmask, kVfxBitSlow | kVfxBitZoom);
        write_be_u32(mem1_, g_sys_off + kGSysOffDifficultyUnlocks, kUnlockBitVRated);
        write_be_f32(mem1_, g_sys_off + kGSysOffCameraFovyDeg, 45.0f);

        write_be_u32(mem1_, kGTitleCtxPtrAddr & 0x01FFFFFFu, kGTitleCtxBssAddr);
        const uint32_t title_off = kGTitleCtxBssAddr & 0x01FFFFFFu;
        mem1_[title_off + kTitleOffMajorState] = 2u;
        write_be_u32(mem1_, title_off + kTitleOffTitleMenuPhase, 3u);

        write_be_u32(mem1_, kPort0HeldAddr & 0x01FFFFFFu, 0x00000100u);
        write_be_u32(mem1_, kPort0TrigAddr & 0x01FFFFFFu, 0x00000100u);
    }

    bool mcp_boot(const std::string&, std::string& out_msg) override { out_msg = "booted"; return true; }
    bool mcp_reset(std::string& out_msg) override { out_msg = "reset"; return true; }
    uint32_t mcp_step_frames(uint32_t count, uint32_t, std::string& out_summary) override {
        frame_count_ += count;
        out_summary = "stepped";
        return count;
    }
    bool mcp_inject_pad(const vj::mcp::PadInjectState&, std::string& out_msg) override { out_msg = "ok"; return true; }
    vj::mcp::FramebufferInfo mcp_framebuffer_info() const override { return {}; }
    bool mcp_save_screenshot_bmp(const std::string&, vj::mcp::FramebufferInfo&, std::string&) const override { return true; }
    bool mcp_read_be_u32(uint32_t vaddr, uint32_t& out_val, std::string& out_err) const override {
        const uint32_t off = vaddr & 0x01FFFFFFu;
        if (off + 4u > mem1_.size()) { out_err = "oob"; return false; }
        out_val = (static_cast<uint32_t>(mem1_[off]) << 24u) |
                  (static_cast<uint32_t>(mem1_[off + 1u]) << 16u) |
                  (static_cast<uint32_t>(mem1_[off + 2u]) << 8u) |
                  static_cast<uint32_t>(mem1_[off + 3u]);
        return true;
    }
    bool mcp_write_be_u32(uint32_t vaddr, uint32_t val, std::string& out_err) override {
        const uint32_t off = vaddr & 0x01FFFFFFu;
        if (off + 4u > mem1_.size()) { out_err = "oob"; return false; }
        write_be_u32(mem1_, off, val);
        return true;
    }
    vj::mcp::RegSnapshot mcp_read_regs() const override {
        vj::mcp::RegSnapshot r{};
        r.frame_count = frame_count_;
        return r;
    }
    vj::mcp::GxDiagInfo mcp_gx_diag() const override { return {}; }
    vj::mcp::IsoInfo mcp_iso_info() const override {
        vj::mcp::IsoInfo info{};
        info.loaded = true;
        info.game_id = "GVFJ08";
        return info;
    }
    std::vector<std::string> mcp_list_fst(const std::string&, size_t) const override { return {}; }
    bool mcp_read_be_range(uint32_t vaddr, uint32_t length, std::vector<uint8_t>& out_bytes, std::string& out_err) const override {
        const uint32_t off = vaddr & 0x01FFFFFFu;
        if (off + length > mem1_.size()) { out_err = "oob"; return false; }
        out_bytes.assign(mem1_.begin() + static_cast<std::ptrdiff_t>(off),
                         mem1_.begin() + static_cast<std::ptrdiff_t>(off + length));
        return true;
    }

private:
    std::vector<uint8_t> mem1_;
    uint32_t frame_count_ = 0u;
};

} // namespace

int main() {
    using namespace vj::mcp;

    MockMcpDebugTarget target;
    VjHostMcpMasterAdapter master(target);

    // 1. Unified 22-tool router check
    CHECK(master.router().tool_count() == VjMcpUnifiedRouter::kExpectedUnifiedToolCount);
    CHECK(!master.is_paused());

    // 2. GVFJ08 g_sys / g_title_ctx / Port 0 PAD live struct decode
    const StructInspFullReport full = master.struct_inspector().inspect_all();
    CHECK(full.g_sys.valid);
    CHECK(full.g_sys.main_loop_frame_counter == 420u);
    CHECK(full.g_sys.vfx_slow_active);
    CHECK(!full.g_sys.vfx_mach_active);
    CHECK(full.g_sys.vfx_zoom_active);
    CHECK(full.g_sys.unlocked_v_rated);
    CHECK(std::fabs(full.g_sys.camera_fovy_deg - 45.0f) < 1e-4f);
    CHECK(full.g_title_ctx.valid);
    CHECK(full.g_title_ctx.title_major_state == 2u);
    CHECK(full.g_title_ctx.title_menu_phase == 3u);
    CHECK(full.port0_pad.valid);
    CHECK(full.port0_pad.held_mask == 0x00000100u);

    // 3. Breakpoint hit pause & resume lifecycle
    std::string err;
    const uint32_t bp_id = master.breakpoints().add_exec_breakpoint(
        struct_insp_anchors::kGSysPtrAddr, "g_sys_watch", err
    );
    CHECK(bp_id != 0u);
    CHECK(!master.on_ppc_exec(struct_insp_anchors::kGTitleCtxPtrAddr, 10u).has_value());
    CHECK(!master.is_paused());

    const auto hit = master.on_ppc_exec(struct_insp_anchors::kGSysPtrAddr, 11u);
    CHECK(hit.has_value());
    CHECK(hit->reason == McpBpBreakReason::ExecBreakpoint);
    CHECK(master.is_paused());
    CHECK(master.last_break().has_value());

    const uint32_t wp_id = master.breakpoints().add_data_watchpoint(
        struct_insp_anchors::kPort0HeldAddr, 4u, McpBpWatchAccess::Write, 0x00000100u, "pad_a", err
    );
    CHECK(wp_id != 0u);
    const auto w_hits = master.on_memory_access(
        struct_insp_anchors::kPort0HeldAddr, 4u, McpBpWatchAccess::Write, 0u, 0x00000100u,
        struct_insp_anchors::kGSysPtrAddr, 12u
    );
    CHECK(w_hits.size() == 1u);

    // 4. Frame profiler trace recording & Chrome/Perfetto JSON export
    CHECK(master.profiler().begin_span(ProfilerSpanCategory::PPC, "ppc_frame", 1000ull, 12u, err));
    CHECK(master.profiler().begin_span(ProfilerSpanCategory::GX, "gx_draw", 1200ull, 12u, err));
    CHECK(master.profiler().end_span(1900ull, err));
    CHECK(master.profiler().end_span(2500ull, err));
    CHECK(master.profiler().stored_span_count() == 2u);

    // 5. GX draw capture per-frame classification
    CHECK(master.draw_capturer().begin_frame(12u, err));
    DrawCapInput d3d{};
    d3d.matrix_class = DrawCapMatrixClass::Persp3D;
    d3d.tev_stage_count = 3u;
    d3d.vertex_count = 360u;
    d3d.label = "joe_hero_mesh";
    CHECK(master.draw_capturer().capture_draw(d3d, err));
    DrawCapInput d2d{};
    d2d.matrix_class = DrawCapMatrixClass::Ortho2D;
    d2d.tev_stage_count = 1u;
    d2d.vertex_count = 6u;
    d2d.label = "vfx_hud_bar";
    CHECK(master.draw_capturer().capture_draw(d2d, err));
    CHECK(master.draw_capturer().end_frame(err));
    CHECK(master.draw_capturer().last_completed_frame() != nullptr);
    CHECK(master.draw_capturer().last_completed_frame()->summary.total_draws == 2u);

    // 6. L10n live debugger event capture
    L10nDbgSubmission lsub{};
    lsub.frame_index = 12u;
    lsub.kind = L10nDbgItemKind::Dialogue;
    lsub.raw_key = "DLG_001";
    lsub.localized_text = "变身！<04>红侠乔伊！";
    lsub.requested_x = 40.0f;
    lsub.requested_y = 320.0f;
    lsub.box_width = 240.0f;
    lsub.box_height = 60.0f;
    const L10nDbgEvent lev = master.l10n_debugger().record_submission(lsub);
    CHECK(lev.emitted);
    CHECK(lev.total_pages == 2u);

    // 7. Content-Length framed JSON-RPC 2.0 batch dispatch through --mcp-stdio harness
    const std::string batch_payload =
        "["
        "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"session/status\"},"
        "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"debug/inspect_structs\"},"
        "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"profile/export_trace\"},"
        "{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"gfx/last_draw_summary\"},"
        "{\"jsonrpc\":\"2.0\",\"id\":5,\"method\":\"debug/resume\"},"
        "{\"jsonrpc\":\"2.0\",\"id\":6,\"method\":\"ping\"}"
        "]";
    const std::string framed = VjMcpBatchStdioHarness::encode_frame(
        batch_payload, StdioFrameMode::ContentLength
    );

    // Feed in 2 split chunks to verify streaming reassembly
    const size_t split_pos = framed.size() / 2u;
    const auto r_part1 = master.feed_stdio_chunk(std::string_view(framed).substr(0u, split_pos));
    CHECK(r_part1.empty());
    const auto r_part2 = master.feed_stdio_chunk(std::string_view(framed).substr(split_pos));
    CHECK(r_part2.size() == 1u);
    CHECK(r_part2[0].find("Content-Length:") == 0u);
    CHECK(r_part2[0].find("\"paused_on_break\":true") != std::string::npos);
    CHECK(r_part2[0].find("\"traceEvents\"") != std::string::npos);
    CHECK(r_part2[0].find("\"total_draws\":2") != std::string::npos);
    CHECK(r_part2[0].find("\"resumed\":true") != std::string::npos);
    CHECK(!master.is_paused());

    const HostMcpSessionStatus st = master.status();
    CHECK(st.total_rpc_requests == 6ull);
    CHECK(st.master_tool_requests == 5ull);
    CHECK(st.router_requests == 1ull);

    std::printf("ALL %d ASSERTIONS PASSED (test_host_mcp_master_adapter)\n", g_assertions);
    return 0;
}

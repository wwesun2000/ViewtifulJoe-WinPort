#include "mcp/vj_prod_mcp_live_session_supervisor.hpp"

#include <cstdint>
#include <iostream>
#include <string>
#include <unordered_map>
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

#define VJ_CHECK(expr) check((expr), #expr, __LINE__)

class MockStage1DebugTarget final : public vj::mcp::IMcpDebugTarget {
public:
    bool mcp_boot(const std::string& iso_path, std::string& out_msg) override {
        iso_.loaded         = true;
        iso_.path           = iso_path;
        iso_.game_id        = "GVFJ08";
        iso_.title          = "Viewtiful Joe";
        iso_.fst_file_count = 42u;
        frame_count_        = 0u;
        insn_count_         = 0ull;
        pc_                 = 0x00003100u;
        out_msg             = "Booted synthetic GVFJ08 target";
        return true;
    }

    bool mcp_reset(std::string& out_msg) override {
        frame_count_ = 0u;
        insn_count_  = 0ull;
        pad_         = vj::mcp::PadInjectState{};
        out_msg      = "Reset OK";
        return true;
    }

    uint32_t mcp_step_frames(uint32_t count, uint32_t max_insns_per_frame, std::string& out_summary) override {
        frame_count_ += count;
        insn_count_  += static_cast<uint64_t>(count) * static_cast<uint64_t>(max_insns_per_frame / 10u);
        pc_          += count * 4u;
        vfx_slow_     = (pad_.buttons & 0x0040u) != 0u;
        vfx_mach_     = (pad_.buttons & 0x0020u) != 0u;
        vfx_zoom_     = (pad_.buttons & 0x0010u) != 0u;
        out_summary   = "Stepped " + std::to_string(count) + " frames";
        return count;
    }

    bool mcp_inject_pad(const vj::mcp::PadInjectState& pad, std::string& out_msg) override {
        pad_    = pad;
        out_msg = "Pad injected";
        return true;
    }

    vj::mcp::FramebufferInfo mcp_framebuffer_info() const override {
        vj::mcp::FramebufferInfo fb{};
        fb.width       = 1920u;
        fb.height      = 1080u;
        fb.frame_count = frame_count_;
        fb.has_pixels  = true;
        fb.hash_fnv1a  = 0x123456789ABCDEF0ull + frame_count_;
        return fb;
    }

    bool mcp_save_screenshot_bmp(
        const std::string&,
        vj::mcp::FramebufferInfo& out_info,
        std::string& out_err
    ) const override {
        out_info = mcp_framebuffer_info();
        out_err.clear();
        return true;
    }

    bool mcp_read_be_u32(uint32_t vaddr, uint32_t& out_val, std::string& out_err) const override {
        const auto it = mem_.find(vaddr);
        out_val = (it != mem_.end()) ? it->second : 0u;
        out_err.clear();
        return true;
    }

    bool mcp_write_be_u32(uint32_t vaddr, uint32_t val, std::string& out_err) override {
        mem_[vaddr] = val;
        out_err.clear();
        return true;
    }

    vj::mcp::RegSnapshot mcp_read_regs() const override {
        vj::mcp::RegSnapshot r{};
        r.pc          = pc_;
        r.frame_count = frame_count_;
        r.insn_count  = insn_count_;
        return r;
    }

    vj::mcp::GxDiagInfo mcp_gx_diag() const override {
        vj::mcp::GxDiagInfo gx{};
        gx.frame_count        = frame_count_;
        gx.aspect_mode        = 1u; // 16:9
        gx.target_aspect      = 16.0f / 9.0f;
        gx.ortho_left         = -106.667f;
        gx.ortho_right        = 746.667f; // width = 853.334
        gx.ortho_top          = 0.0f;
        gx.ortho_bottom       = 480.0f;
        gx.overlay_text_count = 3u;
        return gx;
    }

    vj::mcp::IsoInfo mcp_iso_info() const override { return iso_; }

    std::vector<std::string> mcp_list_fst(const std::string&, size_t) const override {
        return { "title.h4m", "stage01.dat" };
    }

    vj::mcp::RuntimeDiagInfo mcp_runtime_diag() const override {
        vj::mcp::RuntimeDiagInfo d{};
        d.pc                    = pc_;
        d.frame_count           = frame_count_;
        d.insn_count            = insn_count_;
        d.active_thread_count   = 2u;
        d.vfx_slow_active       = vfx_slow_;
        d.vfx_mach_speed_active = vfx_mach_;
        d.vfx_zoom_active       = vfx_zoom_;
        d.vfx_mode_flags        = (vfx_slow_ ? 1u : 0u) | (vfx_mach_ ? 2u : 0u) | (vfx_zoom_ ? 4u : 0u);
        return d;
    }

private:
    vj::mcp::IsoInfo                         iso_{};
    vj::mcp::PadInjectState                  pad_{};
    uint32_t                                 frame_count_ = 0u;
    uint64_t                                 insn_count_  = 0ull;
    uint32_t                                 pc_          = 0u;
    bool                                     vfx_slow_    = false;
    bool                                     vfx_mach_    = false;
    bool                                     vfx_zoom_    = false;
    std::unordered_map<uint32_t, uint32_t>   mem_{};
};

} // namespace

int main() {
    using namespace vj::mcp;

    MockStage1DebugTarget target;
    ProdMcpSupervisorConfig cfg{};
    cfg.mode                   = ProdMcpRunMode::HeadlessBatch;
    cfg.profiler_ring_capacity = 64u;
    cfg.pause_on_breakpoint    = true;
    VjProdMcpLiveSessionSupervisor sup(target, cfg);

    // 1. JSON-RPC 2.0 initialize + tools/list + Content-Length & NDJSON stdio framing
    {
        const std::string init_req =
            "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{}}";
        const std::string list_req =
            "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/list\",\"params\":{}}";
        const std::string stream =
            VjProdMcpLiveSessionSupervisor::frame_content_length(init_req) +
            list_req + "\n";

        const auto resps = sup.feed_stdio_chunk(stream);
        VJ_CHECK(resps.size() == 2u);
        VJ_CHECK(resps[0].find("\"protocolVersion\"") != std::string::npos);
        VJ_CHECK(resps[1].find("\"tools\"") != std::string::npos);
        VJ_CHECK(sup.status().total_rpc_requests == 2ull);
        VJ_CHECK(sup.status().server_rpc_forwarded == 2ull);
    }

    // 2. Scripted JSON-RPC boot -> step_frames -> runtime_diag
    {
        const std::string boot_req =
            "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/call\","
            "\"params\":{\"name\":\"boot\",\"arguments\":{\"iso_path\":\"synthetic_gvfj08.iso\"}}}";
        const std::string step_req =
            "{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"tools/call\","
            "\"params\":{\"name\":\"step_frames\",\"arguments\":{\"frames\":5,\"max_insns_per_frame\":50000}}}";
        const std::string diag_req =
            "{\"jsonrpc\":\"2.0\",\"id\":5,\"method\":\"tools/call\","
            "\"params\":{\"name\":\"runtime_diag\",\"arguments\":{}}}";

        const std::string r_boot = sup.handle_jsonrpc_message(boot_req);
        const std::string r_step = sup.handle_jsonrpc_message(step_req);
        const std::string r_diag = sup.handle_jsonrpc_message(diag_req);

        VJ_CHECK(r_boot.find("\"isError\":false") != std::string::npos || r_boot.find("\"result\"") != std::string::npos);
        VJ_CHECK(r_step.find("\"result\"") != std::string::npos);
        VJ_CHECK(r_diag.find("\"result\"") != std::string::npos);
        VJ_CHECK(sup.status().last_stepped_frame == 5u);
    }

    // 3. Exec breakpoint & masked data watchpoint pause/resume lifecycle
    {
        const uint32_t bp_id = sup.add_exec_breakpoint(0x00003114u, "stage1_vfx_hook", 1ull, false);
        VJ_CHECK(bp_id != 0u);
        VJ_CHECK(!sup.is_paused());

        // Non-matching PC does not pause
        VJ_CHECK(!sup.on_ppc_exec(0x00003100u, 5u).has_value());
        VJ_CHECK(!sup.is_paused());

        // Matching PC triggers pause
        const auto hit = sup.on_ppc_exec(0x00003114u, 6u);
        VJ_CHECK(hit.has_value());
        VJ_CHECK(hit->reason == McpBpBreakReason::ExecBreakpoint);
        VJ_CHECK(hit->entry_id == bp_id);
        VJ_CHECK(hit->label == "stage1_vfx_hook");
        VJ_CHECK(sup.is_paused());
        VJ_CHECK(sup.status().total_exec_breaks == 1ull);

        // Resume via supervisor JSON-RPC tool
        const std::string resume_req =
            "{\"jsonrpc\":\"2.0\",\"id\":6,\"method\":\"tools/call\","
            "\"params\":{\"name\":\"supervisor_resume\",\"arguments\":{}}}";
        const std::string r_res = sup.handle_jsonrpc_message(resume_req);
        VJ_CHECK(r_res.find("resumed") != std::string::npos);
        VJ_CHECK(!sup.is_paused());

        // Masked watchpoint only fires when masked bits change
        const uint32_t wp_id = sup.add_data_watchpoint(
            0x00002000u, 4u, McpBpWatchAccess::Write, 0x00000007u, "vfx_mask_watch", true, 1ull
        );
        VJ_CHECK(wp_id != 0u);
        // Unmasked bit change (0x100 -> 0x200) must NOT fire
        const auto w0 = sup.on_memory_access(0x00002000u, 4u, McpBpWatchAccess::Write, 0x100u, 0x200u, 0x3114u, 7u);
        VJ_CHECK(w0.empty());
        VJ_CHECK(!sup.is_paused());

        // Masked bit change (0x000 -> 0x001) MUST fire and pause
        const auto w1 = sup.on_memory_access(0x00002000u, 4u, McpBpWatchAccess::Write, 0x000u, 0x001u, 0x3118u, 8u);
        VJ_CHECK(w1.size() == 1u);
        VJ_CHECK(w1[0].reason == McpBpBreakReason::DataWatchpoint);
        VJ_CHECK(sup.is_paused());
        VJ_CHECK(sup.status().total_watch_breaks == 1ull);

        sup.resume_execution();
        VJ_CHECK(sup.remove_exec_breakpoint(bp_id));
        VJ_CHECK(sup.remove_data_watchpoint(wp_id));
    }

    // 4. Stage 1 VFX Regression + 16:9 Ortho verification + Perfetto trace dump
    {
        ProdMcpVfxScenarioConfig sc{};
        sc.iso_path        = "synthetic_gvfj08.iso";
        sc.warmup_frames   = 6u;
        sc.vfx_hold_frames = 3u;
        const auto rep = sup.run_stage1_vfx_regression(sc);
        VJ_CHECK(rep.all_passed);
        VJ_CHECK(rep.boot_ok);
        VJ_CHECK(rep.step_ok);
        VJ_CHECK(rep.ortho_ok);
        VJ_CHECK(rep.slow_verified);
        VJ_CHECK(rep.mach_verified);
        VJ_CHECK(rep.zoom_verified);
        VJ_CHECK(rep.total_frames >= 15u);

        const std::string trace_json = sup.export_perfetto_trace_json();
        VJ_CHECK(trace_json.find("\"displayTimeUnit\":\"ms\"") != std::string::npos);
        VJ_CHECK(trace_json.find("\"traceEvents\":[") != std::string::npos);
        VJ_CHECK(trace_json.find("vfx_slow") != std::string::npos);
        VJ_CHECK(trace_json.find("vfx_mach") != std::string::npos);
        VJ_CHECK(trace_json.find("vfx_zoom") != std::string::npos);
        VJ_CHECK(sup.stored_trace_span_count() >= 5u);

        const std::string status_req =
            "{\"jsonrpc\":\"2.0\",\"id\":7,\"method\":\"tools/call\","
            "\"params\":{\"name\":\"supervisor_status\",\"arguments\":{}}}";
        const std::string r_stat = sup.handle_jsonrpc_message(status_req);
        VJ_CHECK(r_stat.find("stored_trace_spans") != std::string::npos);
    }

    std::cout << "test_prod_mcp_live_session_supervisor: " << g_assertions
              << " assertions, " << g_failures << " failures.\n";
    return (g_failures == 0) ? 0 : 1;
}

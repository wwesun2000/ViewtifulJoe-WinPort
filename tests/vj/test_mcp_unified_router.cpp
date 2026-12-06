#include "vj_mcp_unified_router.hpp"

#include <cstdint>
#include <iostream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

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

#define VJ_CHECK(expr) check(static_cast<bool>(expr), #expr, __LINE__)

class MockMcpDebugTarget final : public vj::mcp::IMcpDebugTarget {
public:
    bool booted = false;
    uint32_t frame_count = 10u;
    uint64_t insn_count = 250000ull;
    vj::mcp::PadInjectState last_pad{};
    std::unordered_map<uint32_t, uint32_t> mem_words{};

    bool mcp_boot(const std::string& iso_path, std::string& out_msg) override {
        booted = !iso_path.empty();
        out_msg = "booted:" + iso_path;
        return booted;
    }

    bool mcp_reset(std::string& out_msg) override {
        frame_count = 0u;
        out_msg = "reset_ok";
        return true;
    }

    uint32_t mcp_step_frames(uint32_t count, uint32_t max_insns_per_frame, std::string& out_summary) override {
        frame_count += count;
        insn_count += static_cast<uint64_t>(count) * static_cast<uint64_t>(max_insns_per_frame);
        out_summary = "stepped_ok";
        return count;
    }

    bool mcp_inject_pad(const vj::mcp::PadInjectState& pad, std::string& out_msg) override {
        last_pad = pad;
        out_msg = "pad_ok";
        return true;
    }

    vj::mcp::FramebufferInfo mcp_framebuffer_info() const override {
        vj::mcp::FramebufferInfo fb{};
        fb.width = 1280u;
        fb.height = 720u;
        fb.frame_count = frame_count;
        fb.hash_fnv1a = 0x123456789ABCDEF0ull;
        fb.has_pixels = true;
        return fb;
    }

    bool mcp_save_screenshot_bmp(const std::string& out_path, vj::mcp::FramebufferInfo& out_info, std::string& out_err) const override {
        if (out_path.empty()) {
            out_err = "empty_path";
            return false;
        }
        out_info = mcp_framebuffer_info();
        return true;
    }

    bool mcp_read_be_u32(uint32_t vaddr, uint32_t& out_val, std::string& out_err) const override {
        const auto it = mem_words.find(vaddr);
        if (it == mem_words.end()) {
            out_err = "unmapped";
            return false;
        }
        out_val = it->second;
        return true;
    }

    bool mcp_write_be_u32(uint32_t vaddr, uint32_t val, std::string& /*out_err*/) override {
        mem_words[vaddr] = val;
        return true;
    }

    vj::mcp::RegSnapshot mcp_read_regs() const override {
        vj::mcp::RegSnapshot r{};
        r.pc = vj::mcp::mem_anchors::kMem1CachedBase | 0x00004000u;
        r.lr = vj::mcp::mem_anchors::kMem1CachedBase | 0x00004020u;
        r.frame_count = frame_count;
        r.insn_count = insn_count;
        return r;
    }

    vj::mcp::GxDiagInfo mcp_gx_diag() const override {
        vj::mcp::GxDiagInfo g{};
        g.fifo_bytes = 4096ull;
        g.fifo_writes = 16ull;
        g.frame_count = frame_count;
        g.target_aspect = 16.0f / 9.0f;
        return g;
    }

    vj::mcp::IsoInfo mcp_iso_info() const override {
        vj::mcp::IsoInfo info{};
        info.loaded = booted;
        info.game_id = "GVFJ08";
        info.title = "Synthetic Test Disc";
        info.fst_file_count = 3u;
        return info;
    }

    std::vector<std::string> mcp_list_fst(const std::string& filter, size_t limit) const override {
        const std::vector<std::string> all = {
            "stage/act01.dat",
            "stage/act02.dat",
            "ui/title_banner.dat"
        };
        std::vector<std::string> out{};
        for (const std::string& s : all) {
            if (filter.empty() || s.find(filter) != std::string::npos) {
                out.push_back(s);
                if (out.size() >= limit) {
                    break;
                }
            }
        }
        return out;
    }

    bool mcp_read_be_range(
        uint32_t vaddr,
        uint32_t length,
        std::vector<uint8_t>& out_bytes,
        std::string& out_err
    ) const override {
        if (length == 0u || length > 256u) {
            out_err = "bad_length";
            return false;
        }
        out_bytes.assign(length, uint8_t{0x5Au});
        const auto it = mem_words.find(vaddr);
        if (it != mem_words.end() && length >= 4u) {
            out_bytes[0] = static_cast<uint8_t>((it->second >> 24u) & 0xFFu);
            out_bytes[1] = static_cast<uint8_t>((it->second >> 16u) & 0xFFu);
            out_bytes[2] = static_cast<uint8_t>((it->second >> 8u) & 0xFFu);
            out_bytes[3] = static_cast<uint8_t>(it->second & 0xFFu);
        }
        return true;
    }

    vj::mcp::L10nDiagInfo mcp_l10n_diag() const override {
        vj::mcp::L10nDiagInfo l{};
        l.overlay_enabled = true;
        l.active_locale = "zh_CN";
        l.dictionary_entries = 128u;
        l.frame_count = frame_count;
        return l;
    }

    vj::mcp::AudioDiagInfo mcp_audio_diag() const override {
        vj::mcp::AudioDiagInfo a{};
        a.sample_rate_hz = 32000u;
        a.active_voices = 6u;
        a.mixed_frames = 4800ull;
        return a;
    }

    vj::mcp::RuntimeDiagInfo mcp_runtime_diag() const override {
        vj::mcp::RuntimeDiagInfo rt{};
        rt.frame_count = frame_count;
        rt.insn_count = insn_count;
        rt.active_thread_count = 1u;
        rt.vfx_slow_active = true;
        return rt;
    }
};

} // namespace

int main() {
    using namespace vj::mcp;

    MockMcpDebugTarget target{};
    VjMcpMemoryWatch mem_watch{};
    VjMcpGxInspector gx_inspector{};
    vj::runtime::VjPerfTelemetry perf_telemetry{};
    vj::runtime::VjTasPlayer tas_player{};

    McpExtendedContext ext_ctx{};
    ext_ctx.mem_watch = &mem_watch;
    ext_ctx.mem_reader = [&target](uint32_t vaddr, uint32_t len, std::vector<uint8_t>& out, std::string& err) {
        return target.mcp_read_be_range(vaddr, len, out, err);
    };
    ext_ctx.gx_inspector = &gx_inspector;
    ext_ctx.perf_telemetry = &perf_telemetry;
    ext_ctx.tas_player = &tas_player;

    VjMcpUnifiedRouter router(target, ext_ctx);

    // 1. Verify merged tools/list count == 22 and zero duplicates
    VJ_CHECK(router.tool_count() == 22u);
    VJ_CHECK(router.tool_schemas().size() == 22u);
    {
        std::unordered_set<std::string> unique_names{};
        for (const McpToolSchema& s : router.tool_schemas()) {
            VJ_CHECK(!s.name.empty());
            VJ_CHECK(unique_names.insert(s.name).second);
        }
        VJ_CHECK(unique_names.size() == 22u);
    }

    const std::string list_resp = router.handle_jsonrpc_request(
        "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/list\"}"
    );
    VJ_CHECK(list_resp.find("\"jsonrpc\":\"2.0\"") != std::string::npos);
    VJ_CHECK(list_resp.find("\"boot\"") != std::string::npos);
    VJ_CHECK(list_resp.find("\"runtime_diag\"") != std::string::npos);
    VJ_CHECK(list_resp.find("\"mem_watch_add\"") != std::string::npos);
    VJ_CHECK(list_resp.find("\"perf_summary\"") != std::string::npos);
    VJ_CHECK(list_resp.find("\"tas_replay_status\"") != std::string::npos);

    // 2. Core tool routing via dispatch_tool_call & tools/call
    const std::string boot_resp = router.dispatch_tool_call("boot", "{\"iso_path\":\"synthetic/disc.img\"}", "2");
    VJ_CHECK(boot_resp.find("\"ok\":true") != std::string::npos);
    VJ_CHECK(target.booted);

    const std::string iso_resp = router.dispatch_tool_call("iso_info", "{}", "3");
    VJ_CHECK(iso_resp.find("\"game_id\":\"GVFJ08\"") != std::string::npos);

    const std::string step_resp = router.dispatch_tool_call(
        "step_frames", "{\"count\":5,\"max_insns_per_frame\":1000}", "4"
    );
    VJ_CHECK(step_resp.find("\"frames_stepped\":5") != std::string::npos);
    VJ_CHECK(target.frame_count == 15u);

    const uint32_t safe_vaddr = mem_anchors::kMem1CachedBase | 0x00100000u;
    const std::string wr_resp = router.dispatch_tool_call(
        "write_be_u32",
        "{\"vaddr\":" + std::to_string(safe_vaddr) + ",\"val\":305419896}",
        "5"
    );
    VJ_CHECK(wr_resp.find("\"ok\":true") != std::string::npos);

    const std::string rd_resp = router.dispatch_tool_call(
        "read_be_u32",
        "{\"vaddr\":" + std::to_string(safe_vaddr) + "}",
        "6"
    );
    VJ_CHECK(rd_resp.find("0x12345678") != std::string::npos);

    const std::string rng_resp = router.dispatch_tool_call(
        "read_be_range",
        "{\"vaddr\":" + std::to_string(safe_vaddr) + ",\"length\":4}",
        "7"
    );
    VJ_CHECK(rng_resp.find("\"hex\":\"12345678\"") != std::string::npos);

    const std::string fst_resp = router.dispatch_tool_call("list_fst", "{\"filter\":\"stage\",\"limit\":10}", "8");
    VJ_CHECK(fst_resp.find("\"count\":2") != std::string::npos);

    const std::string pad_resp = router.dispatch_tool_call("inject_pad", "{\"port\":0,\"buttons\":256}", "9");
    VJ_CHECK(pad_resp.find("\"ok\":true") != std::string::npos);
    VJ_CHECK(target.last_pad.buttons == 256u);

    const std::string l10n_resp = router.dispatch_tool_call("l10n_diag", "{}", "10");
    VJ_CHECK(l10n_resp.find("\"active_locale\":\"zh_CN\"") != std::string::npos);

    const std::string audio_resp = router.dispatch_tool_call("audio_diag", "{}", "11");
    VJ_CHECK(audio_resp.find("\"active_voices\":6") != std::string::npos);

    const std::string rt_resp = router.dispatch_tool_call("runtime_diag", "{}", "12");
    VJ_CHECK(rt_resp.find("\"vfx_slow_active\":true") != std::string::npos);

    // 3. Extended tool routing via unified router
    const std::string watch_add_resp = router.dispatch_tool_call(
        "mem_watch_add",
        "{\"vaddr\":" + std::to_string(safe_vaddr) + ",\"size_bytes\":4,\"label\":\"test_hp\"}",
        "13"
    );
    VJ_CHECK(watch_add_resp.find("\"result\"") != std::string::npos);

    const std::string watch_list_resp = router.dispatch_tool_call("mem_watch_list", "{}", "14");
    VJ_CHECK(watch_list_resp.find("\"result\"") != std::string::npos);

    const std::string perf_resp = router.dispatch_tool_call("perf_summary", "{}", "15");
    VJ_CHECK(perf_resp.find("\"total_frames_recorded\"") != std::string::npos);

    const std::string tas_resp = router.dispatch_tool_call("tas_replay_status", "{}", "16");
    VJ_CHECK(tas_resp.find("\"result\"") != std::string::npos);

    const std::string tools_call_resp = router.handle_jsonrpc_request(
        "{\"jsonrpc\":\"2.0\",\"id\":17,\"method\":\"tools/call\","
        "\"params\":{\"name\":\"framebuffer_info\",\"arguments\":{}}}"
    );
    VJ_CHECK(tools_call_resp.find("\"width\":1280") != std::string::npos);

    // 4. Error codes: -32601 (MethodNotFound), -32602 (InvalidParams), -32700 (ParseError)
    const std::string err_unknown_tool = router.dispatch_tool_call("nonexistent_tool_xyz", "{}", "18");
    VJ_CHECK(err_unknown_tool.find("-32601") != std::string::npos);

    const std::string err_unknown_method = router.handle_jsonrpc_request(
        "{\"jsonrpc\":\"2.0\",\"id\":19,\"method\":\"does/not/exist\"}"
    );
    VJ_CHECK(err_unknown_method.find("-32601") != std::string::npos);

    const std::string err_missing_param = router.dispatch_tool_call("read_be_u32", "{}", "20");
    VJ_CHECK(err_missing_param.find("-32602") != std::string::npos);

    const std::string err_bad_range = router.dispatch_tool_call(
        "read_be_range",
        "{\"vaddr\":" + std::to_string(safe_vaddr) + ",\"length\":512}",
        "21"
    );
    VJ_CHECK(err_bad_range.find("-32602") != std::string::npos);

    const std::string err_bad_boot = router.dispatch_tool_call("boot", "{}", "22");
    VJ_CHECK(err_bad_boot.find("-32602") != std::string::npos);

    const std::string err_bad_json = router.handle_jsonrpc_request("{not valid json");
    VJ_CHECK(err_bad_json.find("-32700") != std::string::npos);

    std::cout << "test_mcp_unified_router: passed=" << g_passed << " failed=" << g_failed << "\n";
    return (g_failed == 0) ? 0 : 1;
}

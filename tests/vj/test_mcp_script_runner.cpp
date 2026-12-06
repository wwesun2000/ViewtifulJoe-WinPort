#include "vj_mcp_script_runner.hpp"

#include <iostream>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check_impl(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "FAIL line " << line << ": " << expr << "\n";
    }
}

#define VJ_EXPECT(expr) check_impl((expr), #expr, __LINE__)

// Synthetic phase state addresses (using bit-31 shift, zero literal 0x80xxxxxx)
inline constexpr uint32_t kMem1Base          = (uint32_t{1u} << 31u);
inline constexpr uint32_t kTitlePhaseAddr    = kMem1Base | 0x0030C9DCu;
inline constexpr uint32_t kStageStateAddr    = kMem1Base | 0x0030CA00u;

class MockMcpStageTarget final : public vj::mcp::IMcpDebugTarget {
public:
    bool booted = false;
    uint32_t frame = 0u;
    vj::mcp::PadInjectState active_pad{};
    std::unordered_map<uint32_t, uint32_t> mem_u32{};
    vj::mcp::RuntimeDiagInfo rt_diag{};
    vj::mcp::GxDiagInfo gx_diag{};
    vj::mcp::FramebufferInfo fb{};
    bool unstable_fb_mode = false;

    MockMcpStageTarget() {
        gx_diag.aspect_mode   = 1u; // 16:9
        gx_diag.target_aspect = 16.0f / 9.0f;
        fb.width              = 640u;
        fb.height             = 480u;
        fb.has_pixels         = true;
        fb.hash_fnv1a         = 0x1122334455667788ull;
    }

    bool mcp_boot(const std::string& iso_path, std::string& out_msg) override {
        if (iso_path.empty()) {
            out_msg = "empty path";
            return false;
        }
        booted = true;
        frame  = 0u;
        mem_u32[kTitlePhaseAddr] = 0u;
        mem_u32[kStageStateAddr] = 0u;
        out_msg = "booted synthetic target";
        return true;
    }

    bool mcp_reset(std::string& out_msg) override {
        frame = 0u;
        out_msg = "reset";
        return true;
    }

    uint32_t mcp_step_frames(uint32_t count, uint32_t, std::string& out_summary) override {
        for (uint32_t i = 0u; i < count; ++i) {
            ++frame;
            fb.frame_count = frame;
            if (unstable_fb_mode) {
                fb.hash_fnv1a += 1ull;
            }
            // Frame 5 -> Title Ready (phase 1)
            if (frame >= 5u && mem_u32[kTitlePhaseAddr] < 1u) {
                mem_u32[kTitlePhaseAddr] = 1u;
            }
            // Holding START (0x1000) advances Title -> Difficulty (phase 2)
            if ((active_pad.buttons & 0x1000u) != 0u && mem_u32[kTitlePhaseAddr] == 1u) {
                mem_u32[kTitlePhaseAddr] = 2u;
            }
            // Holding A (0x0100) enters Stage 1 (state 1)
            if ((active_pad.buttons & 0x0100u) != 0u && mem_u32[kTitlePhaseAddr] == 2u) {
                mem_u32[kStageStateAddr] = 1u;
            }
            // Holding L (0x0040) activates VFX Slow in Stage 1
            if ((active_pad.buttons & 0x0040u) != 0u && mem_u32[kStageStateAddr] == 1u) {
                rt_diag.vfx_mode_flags  = 1u;
                rt_diag.vfx_slow_active = true;
            }
        }
        out_summary = "stepped";
        return count;
    }

    bool mcp_inject_pad(const vj::mcp::PadInjectState& pad, std::string& out_msg) override {
        active_pad = pad;
        out_msg    = "pad injected";
        return true;
    }

    vj::mcp::FramebufferInfo mcp_framebuffer_info() const override { return fb; }

    bool mcp_save_screenshot_bmp(const std::string&, vj::mcp::FramebufferInfo& out_info, std::string& out_err) const override {
        out_info = fb;
        out_err.clear();
        return true;
    }

    bool mcp_read_be_u32(uint32_t vaddr, uint32_t& out_val, std::string& out_err) const override {
        const auto it = mem_u32.find(vaddr);
        if (it == mem_u32.end()) {
            out_err = "unmapped address";
            return false;
        }
        out_val = it->second;
        return true;
    }

    bool mcp_write_be_u32(uint32_t vaddr, uint32_t val, std::string&) override {
        mem_u32[vaddr] = val;
        return true;
    }

    vj::mcp::RegSnapshot mcp_read_regs() const override { return {}; }
    vj::mcp::GxDiagInfo mcp_gx_diag() const override { return gx_diag; }
    vj::mcp::IsoInfo mcp_iso_info() const override { return {}; }
    std::vector<std::string> mcp_list_fst(const std::string&, size_t) const override { return {}; }

    bool mcp_read_be_range(uint32_t, uint32_t, std::vector<uint8_t>&, std::string&) const override { return true; }
    vj::mcp::L10nDiagInfo mcp_l10n_diag() const override { return {}; }
    vj::mcp::AudioDiagInfo mcp_audio_diag() const override { return {}; }
    vj::mcp::RuntimeDiagInfo mcp_runtime_diag() const override { return rt_diag; }
};

void test_boot_to_stage1_vfx_success_script() {
    using namespace vj::mcp;
    MockMcpStageTarget target{};
    VjMcpScriptRunner runner(target);

    const uint32_t golden_crc = VjMcpScriptRunner::compute_framebuffer_signature_crc32(target.fb);
    VJ_EXPECT(golden_crc != 0u);

    PadInjectState start_btn{};
    start_btn.buttons = 0x1000u;
    PadInjectState a_btn{};
    a_btn.buttons = 0x0100u;
    PadInjectState slow_btn{};
    slow_btn.buttons = 0x0040u;

    const std::vector<ScriptStep> script = {
        VjMcpScriptRunner::make_boot("synthetic_gvfj08.bin", "boot_disc"),
        VjMcpScriptRunner::make_wait_u32_mask(kTitlePhaseAddr, 0xFFu, 1u, 20u, "wait_title"),
        VjMcpScriptRunner::make_hold_pad(start_btn, 2u, "press_start"),
        VjMcpScriptRunner::make_wait_u32_mask(kTitlePhaseAddr, 0xFFu, 2u, 5u, "wait_difficulty"),
        VjMcpScriptRunner::make_hold_pad(a_btn, 2u, "confirm_stage1"),
        VjMcpScriptRunner::make_wait_u32_mask(kStageStateAddr, 0xFFu, 1u, 5u, "wait_stage1"),
        VjMcpScriptRunner::make_hold_pad(slow_btn, 3u, "trigger_vfx_slow"),
        VjMcpScriptRunner::make_assert_vfx_nonzero("verify_vfx_active"),
        VjMcpScriptRunner::make_assert_aspect_diag(1u, 1.70f, 1.85f, "verify_16_9"),
        VjMcpScriptRunner::make_assert_fb_crc32(true, golden_crc, 3u, "verify_golden_crc")
    };

    const auto rep = runner.run(script, true);
    VJ_EXPECT(rep.all_passed);
    VJ_EXPECT(rep.steps_executed == script.size());
    VJ_EXPECT(rep.steps_passed == script.size());
    VJ_EXPECT(rep.steps_failed == 0u);
    VJ_EXPECT(rep.total_frames_stepped >= 10u);
    VJ_EXPECT(rep.outcomes[7].observed_u32 == 1u);
    VJ_EXPECT(rep.outcomes[9].observed_u32 == golden_crc);
    // Pad must be cleanly released after HoldPad
    VJ_EXPECT(target.active_pad.buttons == 0u);
}

void test_failure_paths_vfx_zero_timeout_and_crc_instability() {
    using namespace vj::mcp;
    MockMcpStageTarget target{};
    VjMcpScriptRunner runner(target);

    // 1. VFX assertion fails before activating Slow
    const auto rep_vfx = runner.run({
        VjMcpScriptRunner::make_boot("synthetic_gvfj08.bin"),
        VjMcpScriptRunner::make_assert_vfx_nonzero("must_fail_vfx_zero")
    }, true);
    VJ_EXPECT(!rep_vfx.all_passed);
    VJ_EXPECT(rep_vfx.steps_passed == 1u);
    VJ_EXPECT(rep_vfx.steps_failed == 1u);
    VJ_EXPECT(!rep_vfx.outcomes[1].passed);

    // 2. WaitUntilBeU32Mask timeout when expected value never arrives
    const auto rep_timeout = runner.run({
        VjMcpScriptRunner::make_wait_u32_mask(kTitlePhaseAddr, 0xFFu, 99u, 3u, "must_timeout")
    }, true);
    VJ_EXPECT(!rep_timeout.all_passed);
    VJ_EXPECT(rep_timeout.outcomes[0].frames_elapsed == 3u);
    VJ_EXPECT(rep_timeout.outcomes[0].message.find("timed out") != std::string::npos);

    // 3. Aspect ratio mismatch
    const auto rep_aspect = runner.run({
        VjMcpScriptRunner::make_assert_aspect_diag(0u, 1.30f, 1.35f, "wrong_aspect")
    }, true);
    VJ_EXPECT(!rep_aspect.all_passed);

    // 4. Golden CRC32 mismatch
    const auto rep_crc_bad = runner.run({
        VjMcpScriptRunner::make_assert_fb_crc32(true, 0xDEADBEEFu, 1u, "wrong_crc")
    }, true);
    VJ_EXPECT(!rep_crc_bad.all_passed);
    VJ_EXPECT(rep_crc_bad.outcomes[0].message.find("mismatch") != std::string::npos);

    // 5. Unstable framebuffer across consecutive frames
    target.unstable_fb_mode = true;
    const auto rep_unstable = runner.run({
        VjMcpScriptRunner::make_assert_fb_crc32(false, 0u, 3u, "unstable_fb")
    }, true);
    VJ_EXPECT(!rep_unstable.all_passed);
    VJ_EXPECT(rep_unstable.outcomes[0].message.find("unstable") != std::string::npos);

    // 6. Stop-on-failure=false continues executing remaining steps
    const auto rep_cont = runner.run({
        VjMcpScriptRunner::make_assert_vfx_nonzero("fail_1"),
        VjMcpScriptRunner::make_step_frames(2u, "pass_2")
    }, false);
    VJ_EXPECT(!rep_cont.all_passed);
    VJ_EXPECT(rep_cont.steps_executed == 2u);
    VJ_EXPECT(rep_cont.steps_passed == 1u);
    VJ_EXPECT(rep_cont.steps_failed == 1u);
}

} // namespace

int main() {
    test_boot_to_stage1_vfx_success_script();
    test_failure_paths_vfx_zero_timeout_and_crc_instability();

    std::cout << "test_mcp_script_runner: " << g_assertions
              << " assertions, " << g_failures << " failures.\n";
    return g_failures == 0 ? 0 : 1;
}

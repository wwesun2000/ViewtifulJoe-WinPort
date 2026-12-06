#include "vj_mcp_regression_runner_cli.hpp"

#include <cstdint>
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

#define VJ_EXPECT(expr) check((expr), #expr, __LINE__)

struct RichMockTarget {
    static constexpr uint32_t kMockGSysBase = 0x80420000u;

    bool     booted           = false;
    uint32_t frame_counter    = 0u;
    uint16_t pad_held         = 0u;
    uint16_t prev_pad_held    = 0u;
    uint32_t title_word       = 0x00010000u;
    uint32_t vfx_bitmask      = 0u;
    uint32_t difficulty_flags = 0x00000003u;
    bool     saw_prog_a       = false;
    bool     saw_intro_start  = false;
    bool     in_stage1        = false;

    // Fault injection toggles for negative diagnostic tests
    bool break_vfx_mach       = false;
    bool break_ortho_21_9     = false;
    bool stall_title_state    = false;

    vj::mcp::RegressionTargetOps make_ops() {
        vj::mcp::RegressionTargetOps ops{};
        ops.boot = [this](const std::string& iso_path, std::string& out_err) -> bool {
            if (iso_path.empty()) {
                out_err = "Empty ISO path";
                return false;
            }
            booted = true;
            frame_counter = 0u;
            pad_held = 0u;
            prev_pad_held = 0u;
            title_word = 0x00010000u;
            vfx_bitmask = 0u;
            saw_prog_a = false;
            saw_intro_start = false;
            in_stage1 = false;
            return true;
        };

        ops.step_frames = [this](uint32_t frames, std::string& out_err) -> bool {
            if (!booted) {
                out_err = "Target not booted";
                return false;
            }
            for (uint32_t i = 0u; i < frames; ++i) {
                ++frame_counter;
                const uint16_t pad_trig = static_cast<uint16_t>(pad_held & static_cast<uint16_t>(~prev_pad_held));
                prev_pad_held = pad_held;

                if ((pad_trig & vj::mcp::regression_anchors::kPadBitA) != 0u) {
                    if (!saw_prog_a) {
                        saw_prog_a = true;
                        title_word = 0x03000000u;
                    } else if ((title_word & 0xFF000000u) == 0x05000000u) {
                        title_word = 0x06000000u;
                    } else if ((title_word & 0xFF000000u) == 0x06000000u) {
                        title_word = 0x07000000u;
                        in_stage1 = true;
                    }
                }
                if ((pad_trig & vj::mcp::regression_anchors::kPadBitStart) != 0u && saw_prog_a) {
                    saw_intro_start = true;
                    if (!stall_title_state && (title_word & 0xFF000000u) < 0x05000000u) {
                        title_word = 0x05000000u;
                    }
                }
                if (in_stage1) {
                    vfx_bitmask = 0u;
                    if ((pad_held & vj::mcp::regression_anchors::kPadBitL) != 0u) {
                        vfx_bitmask |= vj::mcp::regression_anchors::kVfxBitSlow;
                    }
                    if ((pad_held & vj::mcp::regression_anchors::kPadBitR) != 0u && !break_vfx_mach) {
                        vfx_bitmask |= vj::mcp::regression_anchors::kVfxBitMach;
                    }
                    if ((pad_held & vj::mcp::regression_anchors::kPadBitZ) != 0u) {
                        vfx_bitmask |= vj::mcp::regression_anchors::kVfxBitZoom;
                    }
                }
            }
            return true;
        };

        ops.inject_pad = [this](uint16_t mask, std::string&) -> bool {
            pad_held = mask;
            return true;
        };

        ops.read_be_u32 = [this](uint32_t vaddr, uint32_t& out_val, std::string& out_err) -> bool {
            using namespace vj::mcp::regression_anchors;
            if (vaddr == kMem1HeaderAddr) {
                out_val = 0x4756464Au; // "GVFJ"
                return true;
            }
            if (vaddr == kGTitleCtxBssAddr) {
                out_val = title_word;
                return true;
            }
            if (vaddr == kGSysPtrAddr) {
                out_val = kMockGSysBase;
                return true;
            }
            if (vaddr == kMockGSysBase + kGSysOffDifficultyUnlock) {
                out_val = difficulty_flags;
                return true;
            }
            if (vaddr == kMockGSysBase + kGSysOffVfxActiveBitmask) {
                out_val = vfx_bitmask;
                return true;
            }
            out_err = "Unmapped mock address";
            return false;
        };

        ops.query_ortho_bounds = [this](uint32_t mode, vj::mcp::OrthoBoundsSample& out_sample, std::string&) -> bool {
            out_sample.aspect_mode = mode;
            out_sample.ortho_top = 0.0f;
            out_sample.ortho_bottom = 480.0f;
            out_sample.valid = true;
            if (mode == 0u) {
                out_sample.target_aspect = 4.0f / 3.0f;
                out_sample.ortho_left    = 0.0f;
                out_sample.ortho_right   = 640.0f;
            } else if (mode == 1u) {
                out_sample.target_aspect = 16.0f / 9.0f;
                out_sample.ortho_left    = -106.6667f;
                out_sample.ortho_right   = 746.6667f;
            } else {
                out_sample.target_aspect = 21.0f / 9.0f;
                if (break_ortho_21_9) {
                    // Intentional clipped 4:3 ortho bounds on 21:9 aspect
                    out_sample.ortho_left  = 0.0f;
                    out_sample.ortho_right = 640.0f;
                } else {
                    out_sample.ortho_left  = -240.0f;
                    out_sample.ortho_right = 880.0f;
                }
            }
            return true;
        };
        return ops;
    }
};

} // namespace

int main() {
    using namespace vj::mcp;

    // 1. Full pass scenario: Boot -> ProgScan -> Title 0x05000000 -> Difficulty 0x06000000 -> Stage 1 VFX + 4:3/16:9/21:9 ortho
    RichMockTarget pass_mock{};
    RegressionRunConfig cfg = VjMcpRegressionRunnerCli::make_default_config("synthetic/GVFJ08_mock.iso");
    VjMcpRegressionRunnerCli pass_cli(pass_mock.make_ops(), cfg);

    std::string pass_json;
    const int pass_rc = pass_cli.run_cli(pass_json);
    VJ_EXPECT(pass_rc == 0);
    VJ_EXPECT(pass_mock.booted);
    VJ_EXPECT(pass_mock.in_stage1);
    VJ_EXPECT(pass_json.find("\"all_passed\": true") != std::string::npos);
    VJ_EXPECT(pass_json.find("\"observed_title_word\": \"0x05000000\"") != std::string::npos);
    VJ_EXPECT(pass_json.find("\"observed_difficulty_word\": \"0x06000000\"") != std::string::npos);
    VJ_EXPECT(pass_json.find("\"observed_g_sys_ptr\": \"0x80420000\"") != std::string::npos);
    VJ_EXPECT(pass_json.find("\"observed_vfx_slow_mask\": \"0x00000001\"") != std::string::npos);
    VJ_EXPECT(pass_json.find("\"observed_vfx_mach_mask\": \"0x00000002\"") != std::string::npos);
    VJ_EXPECT(pass_json.find("\"observed_vfx_zoom_mask\": \"0x00000004\"") != std::string::npos);
    VJ_EXPECT(pass_json.find("\"stage_id\": \"ortho_bounds_4:3\"") != std::string::npos);
    VJ_EXPECT(pass_json.find("\"stage_id\": \"ortho_bounds_16:9\"") != std::string::npos);
    VJ_EXPECT(pass_json.find("\"stage_id\": \"ortho_bounds_21:9\"") != std::string::npos);

    const RegressionRunReport pass_report = pass_cli.run();
    VJ_EXPECT(pass_report.all_passed);
    VJ_EXPECT(pass_report.stages_failed == 0u);
    VJ_EXPECT(pass_report.stages_passed == 11u);
    VJ_EXPECT(pass_report.ortho_samples.size() == 3u);
    VJ_EXPECT(pass_report.observed_difficulty_unlocks == 0x00000003u);
    VJ_EXPECT(pass_report.total_frames_stepped > 20u);

    // 2. Intentional VFX MACH + 21:9 ortho-bounds failure diagnostics
    RichMockTarget fail_mock{};
    fail_mock.break_vfx_mach   = true;
    fail_mock.break_ortho_21_9 = true;
    VjMcpRegressionRunnerCli fail_cli(fail_mock.make_ops(), cfg);

    std::string fail_json;
    const int fail_rc = fail_cli.run_cli(fail_json);
    VJ_EXPECT(fail_rc == 1);
    VJ_EXPECT(fail_json.find("\"all_passed\": false") != std::string::npos);
    VJ_EXPECT(fail_json.find("\"stages_failed\": 2") != std::string::npos);
    VJ_EXPECT(fail_json.find("stage1_vfx_mach") != std::string::npos);
    VJ_EXPECT(fail_json.find("Ortho width out of bounds for 21:9") != std::string::npos);

    const RegressionRunReport fail_report = fail_cli.run();
    VJ_EXPECT(!fail_report.all_passed);
    VJ_EXPECT(fail_report.stages_failed == 2u);
    VJ_EXPECT(fail_report.observed_vfx_slow_mask == regression_anchors::kVfxBitSlow);
    VJ_EXPECT(fail_report.observed_vfx_mach_mask == 0u);
    VJ_EXPECT(fail_report.observed_vfx_zoom_mask == regression_anchors::kVfxBitZoom);

    // 3. Title timeout + stop_on_failure early-halt behavior
    RichMockTarget stall_mock{};
    stall_mock.stall_title_state = true;
    RegressionRunConfig stop_cfg = VjMcpRegressionRunnerCli::make_default_config("synthetic/GVFJ08_stall.iso");
    stop_cfg.max_wait_frames = 5u;
    stop_cfg.stop_on_failure = true;
    VjMcpRegressionRunnerCli stall_cli(stall_mock.make_ops(), stop_cfg);
    const RegressionRunReport stall_report = stall_cli.run();
    VJ_EXPECT(!stall_report.all_passed);
    VJ_EXPECT(stall_report.stages_failed == 1u);
    VJ_EXPECT(stall_report.outcomes.size() == 3u);
    VJ_EXPECT(stall_report.outcomes.back().stage_id == "title_0x05000000");

    // 4. Direct validate_ortho_bounds unit check
    std::string diag;
    OrthoBoundsSample bad_sample{1u, 1.3333f, 0.0f, 640.0f, 480.0f, 0.0f, true};
    const auto specs = VjMcpRegressionRunnerCli::make_default_aspect_specs();
    VJ_EXPECT(specs.size() == 3u);
    VJ_EXPECT(!VjMcpRegressionRunnerCli::validate_ortho_bounds(bad_sample, specs[1], diag));
    VJ_EXPECT(diag.find("Target aspect out of range") != std::string::npos);

    std::cout << "[test_mcp_regression_runner_cli] assertions=" << g_assertions
              << " failures=" << g_failures << "\n";
    return (g_failures == 0) ? 0 : 1;
}

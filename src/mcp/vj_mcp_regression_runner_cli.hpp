#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Heavy MCP Stage 1-7 Automated Regression Runner CLI
// Automates Boot -> ProgScan -> Title (0x05000000) -> Difficulty (0x06000000)
// -> Stage 1 VFX (SLOW/MACH/ZOOM) & 4:3 / 16:9 / 21:9 ortho-bounds assertions
// over any IMcpDebugTarget with structured JSON report output.
// Standalone C++20, zero external JSON deps, zero Win32 header dependency.
// ============================================================================

#include "vj_mcp_script_runner.hpp"
#include "vj_mcp_struct_inspector.hpp"
#include "vj_mcp_unified_router.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace vj::mcp {

namespace regression_anchors {

// Verified GVFJ08 Rev 0 MEM1 addresses (from GVFJ08_RUNTIME_STATE_MAP.md & vj_mcp_struct_inspector.hpp)
inline constexpr uint32_t kMem1HeaderAddr          = struct_insp_anchors::kMem1CachedBase;
inline constexpr uint32_t kGSysPtrAddr             = struct_insp_anchors::kGSysPtrAddr;
inline constexpr uint32_t kGTitleCtxBssAddr        = struct_insp_anchors::kGTitleCtxBssAddr;
inline constexpr uint32_t kGSysOffDifficultyUnlock = struct_insp_anchors::kGSysOffDifficultyUnlocks;
inline constexpr uint32_t kGSysOffVfxActiveBitmask = struct_insp_anchors::kGSysOffVfxActiveBitmask;

inline constexpr uint32_t kTitleMajorMask          = 0xFF000000u;
inline constexpr uint32_t kTitleStateInteractive   = 0x05000000u;
inline constexpr uint32_t kDifficultySelectState   = 0x06000000u;

// Verified GVFJ08 PAD button bitmasks (from GVFJ08_RUNTIME_STATE_MAP.md)
inline constexpr uint16_t kPadBitA                 = 0x0100u;
inline constexpr uint16_t kPadBitStart             = 0x1000u;
inline constexpr uint16_t kPadBitL                 = 0x0040u;
inline constexpr uint16_t kPadBitR                 = 0x0020u;
inline constexpr uint16_t kPadBitZ                 = 0x0010u;

inline constexpr uint32_t kVfxBitSlow              = struct_insp_anchors::kVfxBitSlow;
inline constexpr uint32_t kVfxBitMach              = struct_insp_anchors::kVfxBitMach;
inline constexpr uint32_t kVfxBitZoom              = struct_insp_anchors::kVfxBitZoom;

} // namespace regression_anchors

struct OrthoBoundsSample {
    uint32_t aspect_mode   = 0u;
    float    target_aspect = 0.0f;
    float    ortho_left    = 0.0f;
    float    ortho_right   = 0.0f;
    float    ortho_bottom  = 0.0f;
    float    ortho_top     = 0.0f;
    bool     valid         = false;
};

struct RegressionAspectSpec {
    uint32_t    aspect_mode      = 0u;
    std::string label{};
    float       min_aspect       = 0.0f;
    float       max_aspect       = 0.0f;
    float       min_ortho_width  = 0.0f;
    float       max_ortho_width  = 0.0f;
    float       min_ortho_height = 0.0f;
    float       max_ortho_height = 0.0f;
};

struct RegressionRunConfig {
    std::string                       iso_path{};
    uint32_t                          boot_warmup_frames       = 8u;
    uint32_t                          prog_scan_hold_frames    = 4u;
    uint32_t                          intro_skip_hold_frames   = 4u;
    uint32_t                          menu_confirm_hold_frames = 4u;
    uint32_t                          stage1_warmup_frames     = 12u;
    uint32_t                          vfx_hold_frames          = 4u;
    uint32_t                          max_wait_frames          = 120u;
    bool                              stop_on_failure          = false;
    bool                              require_all_vfx_modes    = true;
    std::vector<RegressionAspectSpec> aspect_specs{};
};

struct RegressionStageOutcome {
    std::string stage_id{};
    std::string description{};
    bool        passed         = false;
    uint32_t    frames_elapsed = 0u;
    uint32_t    observed_u32   = 0u;
    std::string diagnostic{};
};

struct RegressionRunReport {
    bool                                all_passed                  = false;
    std::string                         iso_path{};
    uint32_t                            total_frames_stepped        = 0u;
    std::size_t                         stages_passed               = 0u;
    std::size_t                         stages_failed               = 0u;
    uint32_t                            observed_title_word         = 0u;
    uint32_t                            observed_difficulty_word    = 0u;
    uint32_t                            observed_g_sys_ptr          = 0u;
    uint32_t                            observed_difficulty_unlocks = 0u;
    uint32_t                            observed_vfx_slow_mask      = 0u;
    uint32_t                            observed_vfx_mach_mask      = 0u;
    uint32_t                            observed_vfx_zoom_mask      = 0u;
    std::vector<OrthoBoundsSample>      ortho_samples{};
    std::vector<RegressionStageOutcome> outcomes{};
    std::string                         failure_summary{};
};

struct RegressionTargetOps {
    std::function<bool(const std::string& iso_path, std::string& out_err)>                       boot{};
    std::function<bool(uint32_t frames, std::string& out_err)>                                   step_frames{};
    std::function<bool(uint16_t button_mask, std::string& out_err)>                              inject_pad{};
    std::function<bool(uint32_t vaddr, uint32_t& out_val, std::string& out_err)>                 read_be_u32{};
    std::function<bool(uint32_t aspect_mode, OrthoBoundsSample& out_sample, std::string& out_err)> query_ortho_bounds{};
};

class VjMcpRegressionRunnerCli {
public:
    explicit VjMcpRegressionRunnerCli(IMcpDebugTarget& target, RegressionRunConfig config = {});
    explicit VjMcpRegressionRunnerCli(RegressionTargetOps ops, RegressionRunConfig config = {});

    [[nodiscard]] static std::vector<RegressionAspectSpec> make_default_aspect_specs();
    [[nodiscard]] static RegressionRunConfig make_default_config(std::string iso_path = {});

    [[nodiscard]] static bool validate_ortho_bounds(
        const OrthoBoundsSample&    sample,
        const RegressionAspectSpec& spec,
        std::string&                out_diag
    );

    [[nodiscard]] RegressionRunReport run();
    [[nodiscard]] int run_cli(std::string& out_json_report);

    [[nodiscard]] static std::string format_report_json(const RegressionRunReport& report);

private:
    static RegressionTargetOps make_target_ops(IMcpDebugTarget& target);
    static std::string json_escape(std::string_view raw);
    static std::string format_hex_u32(uint32_t val);
    static std::string format_float(float val);

    bool hold_and_release_pad(
        uint16_t    button_mask,
        uint32_t    hold_frames,
        uint32_t&   io_total_frames,
        std::string& out_err
    );

    bool wait_until_u32_mask(
        uint32_t    vaddr,
        uint32_t    mask,
        uint32_t    expected,
        uint32_t    max_frames,
        uint32_t&   out_observed,
        uint32_t&   out_elapsed,
        uint32_t&   io_total_frames,
        std::string& out_err
    );

    RegressionTargetOps ops_{};
    RegressionRunConfig config_{};
};

} // namespace vj::mcp

#pragma once

// ============================================================================
// Viewtiful Joe WinPort — MCP Automated Stage Script Runner &
// Golden Framebuffer CRC32 Comparator
// Drives any IMcpDebugTarget through deterministic script steps:
// Boot, StepFrames, WaitUntilBeU32Mask, HoldPad, AssertVfxNonZero,
// AssertAspectDiag, and AssertFramebufferCrc32 stability checks.
// Standalone C++20, zero Win32 header dependency.
// ============================================================================

#include "vj_mcp_server.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vj::mcp {

enum class ScriptStepKind : uint8_t {
    Boot                   = 0u,
    StepFrames             = 1u,
    WaitUntilBeU32Mask     = 2u,
    HoldPad                = 3u,
    AssertVfxNonZero       = 4u,
    AssertAspectDiag       = 5u,
    AssertFramebufferCrc32 = 6u
};

struct ScriptStep {
    ScriptStepKind kind = ScriptStepKind::StepFrames;
    std::string    label{};

    // Boot
    std::string iso_path{};

    // StepFrames / HoldPad / WaitUntilBeU32Mask
    uint32_t frame_count        = 1u;
    uint32_t max_insns_per_frame = 200000u;

    // WaitUntilBeU32Mask
    uint32_t wait_vaddr         = 0u;
    uint32_t wait_mask          = 0u;
    uint32_t wait_expected      = 0u;
    uint32_t max_wait_frames    = 120u;

    // HoldPad
    PadInjectState pad{};

    // AssertAspectDiag
    uint32_t expected_aspect_mode = 0u;
    float    min_target_aspect    = 0.0f;
    float    max_target_aspect    = 10.0f;

    // AssertFramebufferCrc32
    bool     check_expected_crc32 = false;
    uint32_t expected_crc32       = 0u;
    uint32_t stable_frames_req    = 2u;
};

struct ScriptStepOutcome {
    std::size_t    step_index     = 0u;
    ScriptStepKind kind           = ScriptStepKind::StepFrames;
    std::string    label{};
    bool           passed         = false;
    uint32_t       frames_elapsed = 0u;
    uint32_t       observed_u32   = 0u;
    std::string    message{};
};

struct ScriptRunReport {
    bool                           all_passed          = false;
    std::size_t                    steps_executed      = 0u;
    std::size_t                    steps_passed        = 0u;
    std::size_t                    steps_failed        = 0u;
    uint32_t                       total_frames_stepped = 0u;
    std::vector<ScriptStepOutcome> outcomes{};
};

class VjMcpScriptRunner {
public:
    explicit VjMcpScriptRunner(IMcpDebugTarget& target) noexcept;

    // IEEE 802.3 CRC32 over raw byte buffer (used for golden frame comparison).
    [[nodiscard]] static uint32_t compute_crc32(std::span<const uint8_t> data) noexcept;

    // Deterministic CRC32 over FramebufferInfo dimensions + FNV-1a pixel hash.
    [[nodiscard]] static uint32_t compute_framebuffer_signature_crc32(const FramebufferInfo& fb) noexcept;

    // Executes a sequence of script steps; stops early on first failure if stop_on_failure == true.
    [[nodiscard]] ScriptRunReport run(const std::vector<ScriptStep>& steps, bool stop_on_failure = true);

    // Step factory helpers for concise test/automation authoring.
    [[nodiscard]] static ScriptStep make_boot(std::string iso_path, std::string label = "boot");
    [[nodiscard]] static ScriptStep make_step_frames(uint32_t count, std::string label = "step_frames");
    [[nodiscard]] static ScriptStep make_wait_u32_mask(uint32_t vaddr,
                                                       uint32_t mask,
                                                       uint32_t expected,
                                                       uint32_t max_frames,
                                                       std::string label = "wait_u32_mask");
    [[nodiscard]] static ScriptStep make_hold_pad(const PadInjectState& pad,
                                                  uint32_t hold_frames,
                                                  std::string label = "hold_pad");
    [[nodiscard]] static ScriptStep make_assert_vfx_nonzero(std::string label = "assert_vfx");
    [[nodiscard]] static ScriptStep make_assert_aspect_diag(uint32_t expected_mode,
                                                            float min_aspect,
                                                            float max_aspect,
                                                            std::string label = "assert_aspect");
    [[nodiscard]] static ScriptStep make_assert_fb_crc32(bool check_expected,
                                                         uint32_t expected_crc32,
                                                         uint32_t stable_frames_req,
                                                         std::string label = "assert_fb_crc32");

private:
    ScriptStepOutcome execute_step(std::size_t idx, const ScriptStep& step);

    IMcpDebugTarget& target_;
};

} // namespace vj::mcp

#include "vj_mcp_script_runner.hpp"

#include <array>
#include <cstdio>

namespace vj::mcp {

VjMcpScriptRunner::VjMcpScriptRunner(IMcpDebugTarget& target) noexcept
    : target_(target) {}

uint32_t VjMcpScriptRunner::compute_crc32(std::span<const uint8_t> data) noexcept {
    uint32_t crc = 0xFFFFFFFFu;
    for (uint8_t byte : data) {
        crc ^= static_cast<uint32_t>(byte);
        for (int bit = 0; bit < 8; ++bit) {
            const uint32_t mask = static_cast<uint32_t>(-(static_cast<int32_t>(crc & 1u)));
            crc = (crc >> 1u) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

uint32_t VjMcpScriptRunner::compute_framebuffer_signature_crc32(const FramebufferInfo& fb) noexcept {
    std::array<uint8_t, 17> payload{};
    payload[0]  = static_cast<uint8_t>((fb.width >> 24u) & 0xFFu);
    payload[1]  = static_cast<uint8_t>((fb.width >> 16u) & 0xFFu);
    payload[2]  = static_cast<uint8_t>((fb.width >> 8u) & 0xFFu);
    payload[3]  = static_cast<uint8_t>(fb.width & 0xFFu);
    payload[4]  = static_cast<uint8_t>((fb.height >> 24u) & 0xFFu);
    payload[5]  = static_cast<uint8_t>((fb.height >> 16u) & 0xFFu);
    payload[6]  = static_cast<uint8_t>((fb.height >> 8u) & 0xFFu);
    payload[7]  = static_cast<uint8_t>(fb.height & 0xFFu);
    for (std::size_t i = 0u; i < 8u; ++i) {
        payload[8u + i] = static_cast<uint8_t>((fb.hash_fnv1a >> ((7u - i) * 8u)) & 0xFFu);
    }
    payload[16] = fb.has_pixels ? 1u : 0u;
    return compute_crc32(payload);
}

ScriptStep VjMcpScriptRunner::make_boot(std::string iso_path, std::string label) {
    ScriptStep s{};
    s.kind     = ScriptStepKind::Boot;
    s.label    = std::move(label);
    s.iso_path = std::move(iso_path);
    return s;
}

ScriptStep VjMcpScriptRunner::make_step_frames(uint32_t count, std::string label) {
    ScriptStep s{};
    s.kind        = ScriptStepKind::StepFrames;
    s.label       = std::move(label);
    s.frame_count = count;
    return s;
}

ScriptStep VjMcpScriptRunner::make_wait_u32_mask(uint32_t vaddr,
                                                 uint32_t mask,
                                                 uint32_t expected,
                                                 uint32_t max_frames,
                                                 std::string label) {
    ScriptStep s{};
    s.kind            = ScriptStepKind::WaitUntilBeU32Mask;
    s.label           = std::move(label);
    s.wait_vaddr      = vaddr;
    s.wait_mask       = mask;
    s.wait_expected   = expected;
    s.max_wait_frames = max_frames;
    return s;
}

ScriptStep VjMcpScriptRunner::make_hold_pad(const PadInjectState& pad,
                                            uint32_t hold_frames,
                                            std::string label) {
    ScriptStep s{};
    s.kind        = ScriptStepKind::HoldPad;
    s.label       = std::move(label);
    s.pad         = pad;
    s.frame_count = hold_frames;
    return s;
}

ScriptStep VjMcpScriptRunner::make_assert_vfx_nonzero(std::string label) {
    ScriptStep s{};
    s.kind  = ScriptStepKind::AssertVfxNonZero;
    s.label = std::move(label);
    return s;
}

ScriptStep VjMcpScriptRunner::make_assert_aspect_diag(uint32_t expected_mode,
                                                      float min_aspect,
                                                      float max_aspect,
                                                      std::string label) {
    ScriptStep s{};
    s.kind                 = ScriptStepKind::AssertAspectDiag;
    s.label                = std::move(label);
    s.expected_aspect_mode = expected_mode;
    s.min_target_aspect    = min_aspect;
    s.max_target_aspect    = max_aspect;
    return s;
}

ScriptStep VjMcpScriptRunner::make_assert_fb_crc32(bool check_expected,
                                                   uint32_t expected_crc32,
                                                   uint32_t stable_frames_req,
                                                   std::string label) {
    ScriptStep s{};
    s.kind                 = ScriptStepKind::AssertFramebufferCrc32;
    s.label                = std::move(label);
    s.check_expected_crc32 = check_expected;
    s.expected_crc32       = expected_crc32;
    s.stable_frames_req    = (stable_frames_req == 0u) ? 1u : stable_frames_req;
    return s;
}

ScriptStepOutcome VjMcpScriptRunner::execute_step(std::size_t idx, const ScriptStep& step) {
    ScriptStepOutcome out{};
    out.step_index = idx;
    out.kind       = step.kind;
    out.label      = step.label;

    switch (step.kind) {
    case ScriptStepKind::Boot: {
        std::string msg;
        out.passed  = target_.mcp_boot(step.iso_path, msg);
        out.message = msg.empty() ? (out.passed ? "boot ok" : "boot failed") : msg;
        return out;
    }

    case ScriptStepKind::StepFrames: {
        std::string summary;
        const uint32_t stepped = target_.mcp_step_frames(step.frame_count, step.max_insns_per_frame, summary);
        out.frames_elapsed = stepped;
        out.passed         = (stepped == step.frame_count);
        out.message        = summary.empty() ? "stepped frames" : summary;
        return out;
    }

    case ScriptStepKind::WaitUntilBeU32Mask: {
        std::string err;
        uint32_t val = 0u;
        for (uint32_t f = 0u; f <= step.max_wait_frames; ++f) {
            if (!target_.mcp_read_be_u32(step.wait_vaddr, val, err)) {
                out.passed  = false;
                out.message = err.empty() ? "read_be_u32 failed" : err;
                return out;
            }
            out.observed_u32 = val;
            if ((val & step.wait_mask) == step.wait_expected) {
                out.passed  = true;
                out.message = "mask matched";
                return out;
            }
            if (f < step.max_wait_frames) {
                std::string summary;
                out.frames_elapsed += target_.mcp_step_frames(1u, step.max_insns_per_frame, summary);
            }
        }
        out.passed  = false;
        out.message = "WaitUntilBeU32Mask timed out";
        return out;
    }

    case ScriptStepKind::HoldPad: {
        std::string msg;
        if (!target_.mcp_inject_pad(step.pad, msg)) {
            out.passed  = false;
            out.message = msg.empty() ? "inject_pad failed" : msg;
            return out;
        }
        std::string summary;
        out.frames_elapsed = target_.mcp_step_frames(step.frame_count, step.max_insns_per_frame, summary);
        // Release pad cleanly after hold window
        PadInjectState released{};
        released.port = step.pad.port;
        (void)target_.mcp_inject_pad(released, msg);
        out.passed  = (out.frames_elapsed == step.frame_count);
        out.message = out.passed ? "pad hold completed" : "pad hold short step";
        return out;
    }

    case ScriptStepKind::AssertVfxNonZero: {
        const RuntimeDiagInfo rt = target_.mcp_runtime_diag();
        out.observed_u32 = rt.vfx_mode_flags;
        const bool any_vfx = (rt.vfx_mode_flags != 0u) ||
                             rt.vfx_slow_active ||
                             rt.vfx_mach_speed_active ||
                             rt.vfx_zoom_active;
        out.passed  = any_vfx;
        out.message = any_vfx ? "VFX active" : "VFX flags are zero";
        return out;
    }

    case ScriptStepKind::AssertAspectDiag: {
        const GxDiagInfo gx = target_.mcp_gx_diag();
        out.observed_u32 = gx.aspect_mode;
        const bool mode_ok  = (gx.aspect_mode == step.expected_aspect_mode);
        const bool ratio_ok = (gx.target_aspect >= step.min_target_aspect &&
                               gx.target_aspect <= step.max_target_aspect);
        out.passed  = mode_ok && ratio_ok;
        out.message = out.passed ? "aspect diag matched" : "aspect diag mismatch";
        return out;
    }

    case ScriptStepKind::AssertFramebufferCrc32: {
        const FramebufferInfo fb0 = target_.mcp_framebuffer_info();
        if (!fb0.has_pixels) {
            out.passed  = false;
            out.message = "framebuffer has no pixels";
            return out;
        }
        const uint32_t crc0 = compute_framebuffer_signature_crc32(fb0);
        out.observed_u32    = crc0;

        if (step.check_expected_crc32 && crc0 != step.expected_crc32) {
            out.passed  = false;
            out.message = "framebuffer golden CRC32 mismatch";
            return out;
        }

        // Verify stability across subsequent frames if stable_frames_req > 1
        for (uint32_t s = 1u; s < step.stable_frames_req; ++s) {
            std::string summary;
            out.frames_elapsed += target_.mcp_step_frames(1u, step.max_insns_per_frame, summary);
            const FramebufferInfo fbn = target_.mcp_framebuffer_info();
            const uint32_t crcn = compute_framebuffer_signature_crc32(fbn);
            if (!fbn.has_pixels || crcn != crc0) {
                out.observed_u32 = crcn;
                out.passed       = false;
                out.message      = "framebuffer CRC32 unstable across consecutive frames";
                return out;
            }
        }
        out.passed  = true;
        out.message = "framebuffer CRC32 matched and stable";
        return out;
    }
    }

    out.passed  = false;
    out.message = "unknown script step kind";
    return out;
}

ScriptRunReport VjMcpScriptRunner::run(const std::vector<ScriptStep>& steps, bool stop_on_failure) {
    ScriptRunReport rep{};
    rep.outcomes.reserve(steps.size());

    for (std::size_t i = 0u; i < steps.size(); ++i) {
        ScriptStepOutcome o = execute_step(i, steps[i]);
        rep.total_frames_stepped += o.frames_elapsed;
        ++rep.steps_executed;
        if (o.passed) {
            ++rep.steps_passed;
        } else {
            ++rep.steps_failed;
        }
        const bool failed = !o.passed;
        rep.outcomes.push_back(std::move(o));
        if (failed && stop_on_failure) {
            break;
        }
    }

    rep.all_passed = (rep.steps_failed == 0u && rep.steps_executed == steps.size());
    return rep;
}

} // namespace vj::mcp

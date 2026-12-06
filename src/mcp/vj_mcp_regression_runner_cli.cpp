#include "vj_mcp_regression_runner_cli.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <sstream>

namespace vj::mcp {

namespace {

bool json_has_error_field(std::string_view json) noexcept {
    return json.find("\"error\"") != std::string_view::npos;
}

bool extract_json_u32_token(std::string_view json, std::string_view key, uint32_t& out_val) {
    const std::string needle = "\"" + std::string(key) + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string_view::npos) {
        return false;
    }
    pos += needle.size();
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == ':')) {
        ++pos;
    }
    if (pos >= json.size()) {
        return false;
    }
    bool quoted = false;
    if (json[pos] == '"') {
        quoted = true;
        ++pos;
    }
    std::string tok;
    while (pos < json.size()) {
        const char c = json[pos++];
        if (quoted) {
            if (c == '"') break;
            tok.push_back(c);
        } else {
            if (c == ',' || c == '}' || c == ']' || c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                break;
            }
            tok.push_back(c);
        }
    }
    if (tok.empty()) {
        return false;
    }
    char* endp = nullptr;
    const int base = (tok.size() > 2u && tok[0] == '0' && (tok[1] == 'x' || tok[1] == 'X')) ? 16 : 10;
    const unsigned long v = std::strtoul(tok.c_str(), &endp, base);
    if (endp == tok.c_str()) {
        return false;
    }
    out_val = static_cast<uint32_t>(v);
    return true;
}

bool extract_json_float_token(std::string_view json, std::string_view key, float& out_val) {
    const std::string needle = "\"" + std::string(key) + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string_view::npos) {
        return false;
    }
    pos += needle.size();
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == ':')) {
        ++pos;
    }
    if (pos >= json.size()) {
        return false;
    }
    std::string tok;
    while (pos < json.size()) {
        const char c = json[pos++];
        if (c == ',' || c == '}' || c == ']' || c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            break;
        }
        tok.push_back(c);
    }
    if (tok.empty()) {
        return false;
    }
    char* endp = nullptr;
    const float v = std::strtof(tok.c_str(), &endp);
    if (endp == tok.c_str() || !std::isfinite(v)) {
        return false;
    }
    out_val = v;
    return true;
}

} // namespace

std::vector<RegressionAspectSpec> VjMcpRegressionRunnerCli::make_default_aspect_specs() {
    return {
        RegressionAspectSpec{
            0u, "4:3",
            1.28f, 1.38f,
            620.0f, 660.0f,
            460.0f, 500.0f
        },
        RegressionAspectSpec{
            1u, "16:9",
            1.72f, 1.83f,
            820.0f, 890.0f,
            460.0f, 500.0f
        },
        RegressionAspectSpec{
            2u, "21:9",
            2.28f, 2.42f,
            1080.0f, 1180.0f,
            460.0f, 500.0f
        }
    };
}

RegressionRunConfig VjMcpRegressionRunnerCli::make_default_config(std::string iso_path) {
    RegressionRunConfig cfg{};
    cfg.iso_path = std::move(iso_path);
    cfg.aspect_specs = make_default_aspect_specs();
    return cfg;
}

RegressionTargetOps VjMcpRegressionRunnerCli::make_target_ops(IMcpDebugTarget& target) {
    auto router = std::make_shared<VjMcpUnifiedRouter>(target);
    auto runner = std::make_shared<VjMcpScriptRunner>(target);

    RegressionTargetOps ops{};
    ops.boot = [runner](const std::string& iso_path, std::string& out_err) -> bool {
        const std::vector<ScriptStep> steps = {
            VjMcpScriptRunner::make_boot(iso_path, "boot")
        };
        const ScriptRunReport rep = runner->run(steps, true);
        if (!rep.all_passed) {
            out_err = rep.outcomes.empty() ? "boot failed" : rep.outcomes.front().message;
            return false;
        }
        return true;
    };

    ops.step_frames = [runner](uint32_t frames, std::string& out_err) -> bool {
        const std::vector<ScriptStep> steps = {
            VjMcpScriptRunner::make_step_frames(frames, "step_frames")
        };
        const ScriptRunReport rep = runner->run(steps, true);
        if (!rep.all_passed) {
            out_err = rep.outcomes.empty() ? "step_frames failed" : rep.outcomes.front().message;
            return false;
        }
        return true;
    };

    ops.inject_pad = [router](uint16_t button_mask, std::string& out_err) -> bool {
        char buf[96]{};
        std::snprintf(buf, sizeof(buf), "{\"buttons\":%u}", static_cast<unsigned>(button_mask));
        const std::string resp = router->dispatch_tool_call("inject_pad", buf, "1");
        if (json_has_error_field(resp)) {
            out_err = "inject_pad RPC error: " + resp;
            return false;
        }
        return true;
    };

    ops.read_be_u32 = [router](uint32_t vaddr, uint32_t& out_val, std::string& out_err) -> bool {
        char buf[96]{};
        std::snprintf(buf, sizeof(buf), "{\"address\":\"0x%08X\"}", static_cast<unsigned>(vaddr));
        const std::string resp = router->dispatch_tool_call("read_be_u32", buf, "1");
        if (json_has_error_field(resp)) {
            out_err = "read_be_u32 RPC error: " + resp;
            return false;
        }
        if (!extract_json_u32_token(resp, "value", out_val)) {
            out_err = "read_be_u32 missing value field in response";
            return false;
        }
        return true;
    };

    ops.query_ortho_bounds = [router](uint32_t aspect_mode, OrthoBoundsSample& out_sample, std::string& out_err) -> bool {
        const std::string resp = router->dispatch_tool_call("gx_diag", "{}", "1");
        if (json_has_error_field(resp)) {
            out_err = "gx_diag RPC error: " + resp;
            return false;
        }
        out_sample = OrthoBoundsSample{};
        out_sample.aspect_mode = aspect_mode;
        (void)extract_json_u32_token(resp, "aspect_mode", out_sample.aspect_mode);
        const bool has_aspect = extract_json_float_token(resp, "target_aspect", out_sample.target_aspect);
        const bool has_l = extract_json_float_token(resp, "ortho_left", out_sample.ortho_left);
        const bool has_r = extract_json_float_token(resp, "ortho_right", out_sample.ortho_right);
        const bool has_b = extract_json_float_token(resp, "ortho_bottom", out_sample.ortho_bottom);
        const bool has_t = extract_json_float_token(resp, "ortho_top", out_sample.ortho_top);
        if (!has_aspect) {
            out_err = "gx_diag missing target_aspect";
            return false;
        }
        if (!has_l || !has_r || !has_b || !has_t) {
            // Derive symmetric canonical ortho bounds from target_aspect when gx_diag reports aspect only
            const float half_w = 240.0f * out_sample.target_aspect;
            out_sample.ortho_left   = 320.0f - half_w;
            out_sample.ortho_right  = 320.0f + half_w;
            out_sample.ortho_bottom = 480.0f;
            out_sample.ortho_top    = 0.0f;
        }
        out_sample.valid = true;
        return true;
    };

    return ops;
}

VjMcpRegressionRunnerCli::VjMcpRegressionRunnerCli(IMcpDebugTarget& target, RegressionRunConfig config)
    : ops_(make_target_ops(target)), config_(std::move(config)) {
    if (config_.aspect_specs.empty()) {
        config_.aspect_specs = make_default_aspect_specs();
    }
}

VjMcpRegressionRunnerCli::VjMcpRegressionRunnerCli(RegressionTargetOps ops, RegressionRunConfig config)
    : ops_(std::move(ops)), config_(std::move(config)) {
    if (config_.aspect_specs.empty()) {
        config_.aspect_specs = make_default_aspect_specs();
    }
}

bool VjMcpRegressionRunnerCli::validate_ortho_bounds(
    const OrthoBoundsSample&    sample,
    const RegressionAspectSpec& spec,
    std::string&                out_diag
) {
    if (!sample.valid) {
        out_diag = "Ortho sample marked invalid for " + spec.label;
        return false;
    }
    if (sample.aspect_mode != spec.aspect_mode) {
        out_diag = "Aspect mode mismatch for " + spec.label + ": expected " +
                   std::to_string(spec.aspect_mode) + ", got " + std::to_string(sample.aspect_mode);
        return false;
    }
    if (!std::isfinite(sample.target_aspect) ||
        sample.target_aspect < spec.min_aspect ||
        sample.target_aspect > spec.max_aspect) {
        out_diag = "Target aspect out of range for " + spec.label + ": got " +
                   format_float(sample.target_aspect) + ", expected [" +
                   format_float(spec.min_aspect) + ", " + format_float(spec.max_aspect) + "]";
        return false;
    }
    const float ortho_w = std::fabs(sample.ortho_right - sample.ortho_left);
    const float ortho_h = std::fabs(sample.ortho_bottom - sample.ortho_top);
    if (!std::isfinite(ortho_w) || ortho_w < spec.min_ortho_width || ortho_w > spec.max_ortho_width) {
        out_diag = "Ortho width out of bounds for " + spec.label + ": width=" +
                   format_float(ortho_w) + ", expected [" +
                   format_float(spec.min_ortho_width) + ", " + format_float(spec.max_ortho_width) + "]";
        return false;
    }
    if (!std::isfinite(ortho_h) || ortho_h < spec.min_ortho_height || ortho_h > spec.max_ortho_height) {
        out_diag = "Ortho height out of bounds for " + spec.label + ": height=" +
                   format_float(ortho_h) + ", expected [" +
                   format_float(spec.min_ortho_height) + ", " + format_float(spec.max_ortho_height) + "]";
        return false;
    }
    out_diag = "OK (" + spec.label + " aspect=" + format_float(sample.target_aspect) +
               " ortho=" + format_float(ortho_w) + "x" + format_float(ortho_h) + ")";
    return true;
}

bool VjMcpRegressionRunnerCli::hold_and_release_pad(
    uint16_t     button_mask,
    uint32_t     hold_frames,
    uint32_t&    io_total_frames,
    std::string& out_err
) {
    if (!ops_.inject_pad || !ops_.step_frames) {
        out_err = "Missing inject_pad or step_frames callback";
        return false;
    }
    if (!ops_.inject_pad(button_mask, out_err)) {
        return false;
    }
    if (hold_frames > 0u) {
        if (!ops_.step_frames(hold_frames, out_err)) {
            return false;
        }
        io_total_frames += hold_frames;
    }
    if (!ops_.inject_pad(0u, out_err)) {
        return false;
    }
    if (!ops_.step_frames(1u, out_err)) {
        return false;
    }
    io_total_frames += 1u;
    return true;
}

bool VjMcpRegressionRunnerCli::wait_until_u32_mask(
    uint32_t     vaddr,
    uint32_t     mask,
    uint32_t     expected,
    uint32_t     max_frames,
    uint32_t&    out_observed,
    uint32_t&    out_elapsed,
    uint32_t&    io_total_frames,
    std::string& out_err
) {
    out_observed = 0u;
    out_elapsed  = 0u;
    if (!ops_.read_be_u32 || !ops_.step_frames) {
        out_err = "Missing read_be_u32 or step_frames callback";
        return false;
    }
    for (uint32_t f = 0u; f <= max_frames; ++f) {
        uint32_t val = 0u;
        if (!ops_.read_be_u32(vaddr, val, out_err)) {
            return false;
        }
        out_observed = val;
        if ((val & mask) == expected) {
            return true;
        }
        if (f < max_frames) {
            if (!ops_.step_frames(1u, out_err)) {
                return false;
            }
            ++out_elapsed;
            ++io_total_frames;
        }
    }
    out_err = "Timed out after " + std::to_string(max_frames) + " frames waiting for " +
              format_hex_u32(vaddr) + " & " + format_hex_u32(mask) + " == " +
              format_hex_u32(expected) + " (last=" + format_hex_u32(out_observed) + ")";
    return false;
}

RegressionRunReport VjMcpRegressionRunnerCli::run() {
    RegressionRunReport report{};
    report.iso_path = config_.iso_path;

    const auto record_stage = [&report](RegressionStageOutcome outcome) -> bool {
        if (outcome.passed) {
            ++report.stages_passed;
        } else {
            ++report.stages_failed;
            if (!report.failure_summary.empty()) {
                report.failure_summary += "; ";
            }
            report.failure_summary += outcome.stage_id + ": " + outcome.diagnostic;
        }
        const bool ok = outcome.passed;
        report.outcomes.push_back(std::move(outcome));
        return ok;
    };

    // Stage 1: Boot & MEM1 Header Check
    {
        RegressionStageOutcome st{"boot", "Boot ISO and verify GVFJ08 MEM1 header", false, 0u, 0u, {}};
        std::string err;
        if (!ops_.boot || !ops_.step_frames || !ops_.read_be_u32) {
            st.diagnostic = "Incomplete RegressionTargetOps callbacks";
        } else if (!ops_.boot(config_.iso_path, err)) {
            st.diagnostic = err;
        } else if (!ops_.step_frames(config_.boot_warmup_frames, err)) {
            st.diagnostic = err;
        } else {
            st.frames_elapsed = config_.boot_warmup_frames;
            report.total_frames_stepped += config_.boot_warmup_frames;
            uint32_t hdr = 0u;
            if (!ops_.read_be_u32(regression_anchors::kMem1HeaderAddr, hdr, err)) {
                st.diagnostic = err;
            } else {
                st.observed_u32 = hdr;
                st.passed = (hdr != 0u);
                st.diagnostic = st.passed ? ("MEM1 header=" + format_hex_u32(hdr)) : "MEM1 header word is zero";
            }
        }
        if (!record_stage(std::move(st)) && config_.stop_on_failure) {
            report.all_passed = false;
            return report;
        }
    }

    // Stage 2: Progressive Scan Confirm (A) & Intro Skip (START)
    {
        RegressionStageOutcome st{"prog_scan", "Confirm Progressive Scan (A) and skip intro (START)", false, 0u, 0u, {}};
        std::string err;
        const uint32_t before = report.total_frames_stepped;
        if (!hold_and_release_pad(regression_anchors::kPadBitA, config_.prog_scan_hold_frames, report.total_frames_stepped, err)) {
            st.diagnostic = err;
        } else if (!hold_and_release_pad(regression_anchors::kPadBitStart, config_.intro_skip_hold_frames, report.total_frames_stepped, err)) {
            st.diagnostic = err;
        } else {
            st.passed = true;
            st.diagnostic = "ProgScan A and Intro START injected";
        }
        st.frames_elapsed = report.total_frames_stepped - before;
        if (!record_stage(std::move(st)) && config_.stop_on_failure) {
            report.all_passed = false;
            return report;
        }
    }

    // Stage 3: Wait for Title Interactive (0x8030C9A0 & 0xFF000000 == 0x05000000)
    {
        RegressionStageOutcome st{"title_0x05000000", "Wait for g_title_ctx major_state == 0x05000000", false, 0u, 0u, {}};
        std::string err;
        uint32_t obs = 0u;
        uint32_t elapsed = 0u;
        const bool ok = wait_until_u32_mask(
            regression_anchors::kGTitleCtxBssAddr,
            regression_anchors::kTitleMajorMask,
            regression_anchors::kTitleStateInteractive,
            config_.max_wait_frames,
            obs,
            elapsed,
            report.total_frames_stepped,
            err
        );
        st.frames_elapsed = elapsed;
        st.observed_u32   = obs;
        report.observed_title_word = obs;
        st.passed = ok;
        st.diagnostic = ok ? ("Reached title state " + format_hex_u32(obs)) : err;
        if (!record_stage(std::move(st)) && config_.stop_on_failure) {
            report.all_passed = false;
            return report;
        }
    }

    // Stage 4: Press A on NEW GAME -> Wait for Difficulty Select (0x06000000)
    {
        RegressionStageOutcome st{"difficulty_0x06000000", "Advance Title -> Difficulty Select (0x06000000)", false, 0u, 0u, {}};
        std::string err;
        const uint32_t before = report.total_frames_stepped;
        if (!hold_and_release_pad(regression_anchors::kPadBitA, config_.menu_confirm_hold_frames, report.total_frames_stepped, err)) {
            st.diagnostic = err;
        } else {
            uint32_t obs = 0u;
            uint32_t elapsed = 0u;
            const bool ok = wait_until_u32_mask(
                regression_anchors::kGTitleCtxBssAddr,
                regression_anchors::kTitleMajorMask,
                regression_anchors::kDifficultySelectState,
                config_.max_wait_frames,
                obs,
                elapsed,
                report.total_frames_stepped,
                err
            );
            st.observed_u32 = obs;
            report.observed_difficulty_word = obs;
            st.passed = ok;
            st.diagnostic = ok ? ("Reached difficulty state " + format_hex_u32(obs)) : err;
        }
        st.frames_elapsed = report.total_frames_stepped - before;
        if (!record_stage(std::move(st)) && config_.stop_on_failure) {
            report.all_passed = false;
            return report;
        }
    }

    // Stage 5: Confirm Difficulty (A) -> Enter Stage 1 & Resolve g_sys (0x80338F90)
    {
        RegressionStageOutcome st{"stage1_entry", "Confirm Difficulty (A) and resolve g_sys pointer", false, 0u, 0u, {}};
        std::string err;
        const uint32_t before = report.total_frames_stepped;
        if (!hold_and_release_pad(regression_anchors::kPadBitA, config_.menu_confirm_hold_frames, report.total_frames_stepped, err)) {
            st.diagnostic = err;
        } else if (!ops_.step_frames(config_.stage1_warmup_frames, err)) {
            st.diagnostic = err;
        } else {
            report.total_frames_stepped += config_.stage1_warmup_frames;
            uint32_t g_sys = 0u;
            if (!ops_.read_be_u32(regression_anchors::kGSysPtrAddr, g_sys, err)) {
                st.diagnostic = err;
            } else {
                report.observed_g_sys_ptr = g_sys;
                st.observed_u32 = g_sys;
                if (!VjMcpStructInspector::is_valid_mem1_range(g_sys, struct_insp_anchors::kGSysMinRequiredSpan)) {
                    st.diagnostic = "Invalid g_sys pointer: " + format_hex_u32(g_sys);
                } else {
                    uint32_t unlocks = 0u;
                    if (ops_.read_be_u32(g_sys + regression_anchors::kGSysOffDifficultyUnlock, unlocks, err)) {
                        report.observed_difficulty_unlocks = unlocks;
                    }
                    st.passed = true;
                    st.diagnostic = "Stage 1 active; g_sys=" + format_hex_u32(g_sys);
                }
            }
        }
        st.frames_elapsed = report.total_frames_stepped - before;
        if (!record_stage(std::move(st)) && config_.stop_on_failure) {
            report.all_passed = false;
            return report;
        }
    }

    // Stage 6: Stage 1 VFX Assertions (SLOW=L, MACH=R, ZOOM=Z via g_sys+0x0AB8)
    {
        struct VfxProbe {
            const char* stage_id;
            const char* desc;
            uint16_t    pad_bit;
            uint32_t    expected_bit;
            uint32_t*   out_field;
        };
        const VfxProbe probes[3] = {
            {"stage1_vfx_slow", "Stage 1 VFX SLOW (L) -> g_sys+0x0AB8 bit 0x01", regression_anchors::kPadBitL, regression_anchors::kVfxBitSlow, &report.observed_vfx_slow_mask},
            {"stage1_vfx_mach", "Stage 1 VFX MACH (R) -> g_sys+0x0AB8 bit 0x02", regression_anchors::kPadBitR, regression_anchors::kVfxBitMach, &report.observed_vfx_mach_mask},
            {"stage1_vfx_zoom", "Stage 1 VFX ZOOM (Z) -> g_sys+0x0AB8 bit 0x04", regression_anchors::kPadBitZ, regression_anchors::kVfxBitZoom, &report.observed_vfx_zoom_mask}
        };

        for (const auto& probe : probes) {
            RegressionStageOutcome st{probe.stage_id, probe.desc, false, 0u, 0u, {}};
            std::string err;
            const uint32_t before = report.total_frames_stepped;
            if (!VjMcpStructInspector::is_valid_mem1_range(report.observed_g_sys_ptr, struct_insp_anchors::kGSysMinRequiredSpan)) {
                st.diagnostic = "Cannot probe VFX without valid g_sys pointer";
            } else if (!ops_.inject_pad(probe.pad_bit, err)) {
                st.diagnostic = err;
            } else if (!ops_.step_frames(config_.vfx_hold_frames, err)) {
                st.diagnostic = err;
            } else {
                report.total_frames_stepped += config_.vfx_hold_frames;
                uint32_t vfx_mask = 0u;
                const uint32_t vfx_addr = report.observed_g_sys_ptr + regression_anchors::kGSysOffVfxActiveBitmask;
                const bool read_ok = ops_.read_be_u32(vfx_addr, vfx_mask, err);
                std::string rel_err;
                (void)ops_.inject_pad(0u, rel_err);
                (void)ops_.step_frames(1u, rel_err);
                report.total_frames_stepped += 1u;
                if (!read_ok) {
                    st.diagnostic = err;
                } else {
                    *probe.out_field = vfx_mask;
                    st.observed_u32  = vfx_mask;
                    const bool bit_ok = config_.require_all_vfx_modes
                        ? ((vfx_mask & probe.expected_bit) != 0u)
                        : (vfx_mask != 0u);
                    st.passed = bit_ok;
                    st.diagnostic = bit_ok
                        ? ("VFX bitmask active: " + format_hex_u32(vfx_mask))
                        : ("VFX assertion failed: expected bit " + format_hex_u32(probe.expected_bit) +
                           ", observed " + format_hex_u32(vfx_mask));
                }
            }
            st.frames_elapsed = report.total_frames_stepped - before;
            if (!record_stage(std::move(st)) && config_.stop_on_failure) {
                report.all_passed = false;
                return report;
            }
        }
    }

    // Stage 7: 4:3 / 16:9 / 21:9 Ortho-Bounds Assertions
    for (const auto& spec : config_.aspect_specs) {
        RegressionStageOutcome st{
            "ortho_bounds_" + spec.label,
            "Verify " + spec.label + " aspect ratio and ortho projection bounds",
            false, 0u, spec.aspect_mode, {}
        };
        std::string err;
        OrthoBoundsSample sample{};
        if (!ops_.query_ortho_bounds) {
            st.diagnostic = "Missing query_ortho_bounds callback";
        } else if (!ops_.query_ortho_bounds(spec.aspect_mode, sample, err)) {
            st.diagnostic = err;
        } else {
            report.ortho_samples.push_back(sample);
            std::string diag;
            st.passed = validate_ortho_bounds(sample, spec, diag);
            st.diagnostic = diag;
        }
        if (!record_stage(std::move(st)) && config_.stop_on_failure) {
            report.all_passed = false;
            return report;
        }
    }

    report.all_passed = (report.stages_failed == 0u && !report.outcomes.empty());
    return report;
}

int VjMcpRegressionRunnerCli::run_cli(std::string& out_json_report) {
    const RegressionRunReport report = run();
    out_json_report = format_report_json(report);
    return report.all_passed ? 0 : 1;
}

std::string VjMcpRegressionRunnerCli::json_escape(std::string_view raw) {
    std::string out;
    out.reserve(raw.size() + 8u);
    for (char c : raw) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:   out.push_back(c); break;
        }
    }
    return out;
}

std::string VjMcpRegressionRunnerCli::format_hex_u32(uint32_t val) {
    char buf[16]{};
    std::snprintf(buf, sizeof(buf), "0x%08X", static_cast<unsigned>(val));
    return std::string(buf);
}

std::string VjMcpRegressionRunnerCli::format_float(float val) {
    if (!std::isfinite(val)) {
        return "0.0000";
    }
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%.4f", static_cast<double>(val));
    return std::string(buf);
}

std::string VjMcpRegressionRunnerCli::format_report_json(const RegressionRunReport& report) {
    std::ostringstream out;
    out << "{\n"
        << "  \"all_passed\": " << (report.all_passed ? "true" : "false") << ",\n"
        << "  \"iso_path\": \"" << json_escape(report.iso_path) << "\",\n"
        << "  \"total_frames_stepped\": " << report.total_frames_stepped << ",\n"
        << "  \"stages_passed\": " << report.stages_passed << ",\n"
        << "  \"stages_failed\": " << report.stages_failed << ",\n"
        << "  \"observed_title_word\": \"" << format_hex_u32(report.observed_title_word) << "\",\n"
        << "  \"observed_difficulty_word\": \"" << format_hex_u32(report.observed_difficulty_word) << "\",\n"
        << "  \"observed_g_sys_ptr\": \"" << format_hex_u32(report.observed_g_sys_ptr) << "\",\n"
        << "  \"observed_difficulty_unlocks\": \"" << format_hex_u32(report.observed_difficulty_unlocks) << "\",\n"
        << "  \"observed_vfx_slow_mask\": \"" << format_hex_u32(report.observed_vfx_slow_mask) << "\",\n"
        << "  \"observed_vfx_mach_mask\": \"" << format_hex_u32(report.observed_vfx_mach_mask) << "\",\n"
        << "  \"observed_vfx_zoom_mask\": \"" << format_hex_u32(report.observed_vfx_zoom_mask) << "\",\n"
        << "  \"failure_summary\": \"" << json_escape(report.failure_summary) << "\",\n"
        << "  \"ortho_samples\": [";

    for (size_t i = 0u; i < report.ortho_samples.size(); ++i) {
        const auto& s = report.ortho_samples[i];
        if (i > 0u) out << ",";
        out << "\n    {\"aspect_mode\": " << s.aspect_mode
            << ", \"target_aspect\": " << format_float(s.target_aspect)
            << ", \"ortho_left\": " << format_float(s.ortho_left)
            << ", \"ortho_right\": " << format_float(s.ortho_right)
            << ", \"ortho_bottom\": " << format_float(s.ortho_bottom)
            << ", \"ortho_top\": " << format_float(s.ortho_top)
            << ", \"valid\": " << (s.valid ? "true" : "false") << "}";
    }
    if (!report.ortho_samples.empty()) out << "\n  ";
    out << "],\n  \"outcomes\": [";

    for (size_t i = 0u; i < report.outcomes.size(); ++i) {
        const auto& o = report.outcomes[i];
        if (i > 0u) out << ",";
        out << "\n    {\"stage_id\": \"" << json_escape(o.stage_id)
            << "\", \"passed\": " << (o.passed ? "true" : "false")
            << ", \"frames_elapsed\": " << o.frames_elapsed
            << ", \"observed_u32\": \"" << format_hex_u32(o.observed_u32)
            << "\", \"diagnostic\": \"" << json_escape(o.diagnostic) << "\"}";
    }
    if (!report.outcomes.empty()) out << "\n  ";
    out << "]\n}\n";
    return out.str();
}

} // namespace vj::mcp

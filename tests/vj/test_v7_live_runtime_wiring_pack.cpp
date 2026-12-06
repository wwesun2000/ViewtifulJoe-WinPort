#include "../../src/runtime/vj_v7_live_runtime_wiring_pack.hpp"

#include <array>
#include <cassert>
#include <iostream>
#include <string>
#include <vector>

int main() {
    using namespace vj;

    // 1. Default CLI parse preserves Read-Only Shadow Mode
    const auto cli_default = VjV7LiveRuntimeWiringPack::parse_cli_args({});
    assert(cli_default.valid);
    assert(!cli_default.playability_guard_enabled);
    const auto cfg_default = VjV7LiveRuntimeWiringPack::build_config_from_cli(cli_default);
    assert(cfg_default.shadow_mode);

    VjV7LiveRuntimeWiringPack shadow_pack(cfg_default);
    assert(shadow_pack.is_shadow_mode());

    std::array<int16_t, 8> pcm_shadow = {32000, -32000, 30000, -30000, 28000, -28000, 20000, -20000};
    const auto pcm_copy = pcm_shadow;
    VjV7DesktopRawInputSample kb_raw{};
    kb_raw.key_down = true;
    kb_raw.key_slow_l = true;

    const auto rep_shadow = shadow_pack.step_frame(
        1ull, kb_raw, pcm_shadow.data(), pcm_shadow.size() / 2u, false,
        0x800E1D58u, 16u, 8u, 0u, VjV3RenderBackend::Vulkan13);
    assert(rep_shadow.shadow_mode_active);
    assert(!rep_shadow.audio_result.buffer_mutated);
    assert(pcm_shadow == pcm_copy);
    assert(rep_shadow.watchdog_healthy);
    assert(!rep_shadow.strict_fault_triggered);

    // 2. Explicit --playability-guard + --input-profile + --watchdog-strict
    const auto cli_live = VjV7LiveRuntimeWiringPack::parse_cli_args({
        "--playability-guard", "--input-profile", "modern", "--watchdog-strict", "--extra-flag"
    });
    assert(cli_live.valid);
    assert(cli_live.playability_guard_enabled);
    assert(cli_live.watchdog_strict_enabled);
    assert(cli_live.input_preset == VjV6InputPresetKind::ModernActionGamepad);
    assert(cli_live.unrecognized_args.size() == 1u);

    VjV7LiveRuntimeWiringPack live_pack(VjV7LiveRuntimeWiringPack::build_config_from_cli(cli_live));
    assert(!live_pack.is_shadow_mode());
    assert(live_pack.active_profile().is_gamepad);

    std::array<int16_t, 8> pcm_live = {32760, -32760, 32760, -32760, 32760, -32760, 32760, -32760};
    VjV7DesktopRawInputSample pad_raw{};
    pad_raw.axis_x = 4000;
    pad_raw.axis_y = -30000;
    pad_raw.trigger_l = 220u;
    live_pack.register_fiber(1u, 0x800E20A8u);
    live_pack.record_dvd_enqueue(10u, 4096u);
    live_pack.record_dvd_complete(10u);

    const auto rep_live = live_pack.step_frame(
        2ull, pad_raw, pcm_live.data(), pcm_live.size() / 2u, false,
        0x8019ED38u, 20u, 12u, 0u, VjV3RenderBackend::Direct3D11);
    assert(!rep_live.shadow_mode_active);
    assert(rep_live.input_result.applied_dodge_filter);
    assert(rep_live.input_result.effective_stick_x == 0);
    assert(rep_live.input_result.slow_l_digital);
    assert(rep_live.audio_result.buffer_mutated);
    assert(rep_live.pending_dvd_reads == 0u);
    assert(rep_live.watchdog_healthy);

    // 3. Strict watchdog anomaly detection + unified JSON diagnostic export
    const auto rep_fault = live_pack.step_frame(
        3ull, pad_raw, pcm_live.data(), pcm_live.size() / 2u, false,
        0x800E1D59u, 256u, 12u, 3u, VjV3RenderBackend::Vulkan13);
    assert(!rep_fault.watchdog_healthy);
    assert(rep_fault.strict_fault_triggered);
    assert(rep_fault.last_branch_anomaly == VjV6WatchdogAnomaly::MisalignedBranchPc);
    assert(rep_fault.last_spin_anomaly == VjV6WatchdogAnomaly::OsReceiveMsgSpinCeiling);
    assert(rep_fault.last_ax_anomaly == VjV6WatchdogAnomaly::AxVoiceUnderrunSpike);

    const std::string diag = live_pack.export_mcp_diag_json();
    assert(diag.find("\"schema\":\"vj_v7_live_runtime_wiring_v1\"") != std::string::npos);
    assert(diag.find("\"strict_fault_latched\":true") != std::string::npos);
    assert(diag.find("\"bridge\":{") != std::string::npos);
    assert(diag.find("\"watchdog\":{") != std::string::npos);

    // 4. Invalid CLI profile rejected cleanly
    const auto cli_bad = VjV7LiveRuntimeWiringPack::parse_cli_args({"--input-profile", "nonexistent"});
    assert(!cli_bad.valid);
    assert(!cli_bad.error_message.empty());

    std::cout << "[PASS] test_v7_live_runtime_wiring_pack\n";
    return 0;
}

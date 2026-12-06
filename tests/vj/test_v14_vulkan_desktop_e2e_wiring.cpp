#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

#include "runtime/vj_v14_vulkan_runtime_integrator.hpp"

namespace {

int g_failures = 0;

void check(bool cond, const char* msg) {
    if (!cond) {
        std::fprintf(stderr, "[FAIL] %s\n", msg);
        ++g_failures;
    }
}

std::filesystem::path make_temp_dir(const char* name) {
    const auto temp = std::filesystem::temp_directory_path();
    std::random_device random;
    for (unsigned attempt = 0; attempt < 10; ++attempt) {
        const auto dir = temp / (std::string(name) + "_" + std::to_string(random()));
        if (std::filesystem::create_directory(dir)) {
            return dir;
        }
    }
    throw std::runtime_error("Could not allocate a unique test directory");
}

}  // namespace

int main() {
    const std::filesystem::path work_dir = make_temp_dir("vj_v14_desktop_e2e_test");
    const std::filesystem::path slot_dir = work_dir / "slots";
    const std::filesystem::path settings_path = work_dir / "launcher_settings.json";
    std::filesystem::create_directories(slot_dir);

    // 1. Initialize session with clean-room injected profile (no hardcoded title IDs in library)
    vj::VjV14SessionConfig cfg{};
    cfg.game_profile.game_id = "TEST01";
    cfg.game_profile.anchor_pc = 0x00004000u;
    cfg.game_profile.mem1_size = 1024u;
    cfg.supported_game_ids = {"TEST01", "TEST02"};
    cfg.savestate_directory = slot_dir.string();
    cfg.settings_file_path = settings_path.string();
    cfg.ring_slot_count = 6u;
    cfg.quick_save_cooldown_frames = 30ull;
    cfg.enforce_vulkan_primary = true;

    vj::VjV14VulkanRuntimeIntegrator integrator(cfg);
    check(integrator.initialize_session(), "initialize_session returns true");
    check(integrator.is_initialized(), "integrator is initialized");
    check(integrator.settings().backend == ngc::NgcRenderBackend::Vulkan13,
          "DEC-051 default backend is Vulkan 1.3");
    check(integrator.settings().iso_path.empty(),
          "Rule 1 clean launcher default iso_path is empty");
    check(integrator.settings().selected_game_id == "TEST01",
          "runtime profile game_id selected");

    // 2. Step frame with F5 quick-save + F12 static HUD toggle + AX soft-limiter audio + 59.94Hz pacer
    ngc::NgcSavestateSnapshot save_snap{};
    save_snap.game_id = "TEST01";
    save_snap.frame_counter = 120ull;
    save_snap.pc = 0x00004010u;
    save_snap.state_flags = 0x00000005u;
    save_snap.gpr[3] = 0xCAFEBABEu;
    save_snap.mem1_raw.assign(64u, static_cast<uint8_t>(0x5Au));

    const float audio_block[8] = {0.15f, -0.35f, 0.72f, -0.91f, 0.995f, -0.42f, 0.25f, -0.10f};

    vj::VjV14SessionFrameInput f1{};
    f1.host_input.hotkeys.frame_index = 120ull;
    f1.host_input.hotkeys.key_f5_down = true;
    f1.host_input.hotkeys.key_f12_down = true;
    f1.host_input.hotkeys.selected_slot = 5u;
    f1.host_input.active_vfx_pass.is_ortho = true;
    f1.host_input.active_vfx_pass.blended = true;
    f1.host_input.active_vfx_pass.vfx_bitmask = vj::kVjV13BitVfxSlow;
    f1.host_input.current_fps = 59.94f;
    f1.host_input.frame_work_us = 4200.0;
    f1.host_input.last_sleep_requested_us = 12000.0;
    f1.host_input.last_sleep_actual_us = 12350.0;
    f1.live_snapshot = &save_snap;
    f1.audio_samples = audio_block;
    f1.audio_sample_count = 8u;
    f1.soft_limiter_engaged = true;

    const vj::VjV14RuntimeSessionSnapshot s1 = integrator.step_session_frame(f1);
    check(s1.active_backend == vj::VjV13RenderBackend::Vulkan13, "snapshot backend is Vulkan13");
    check(s1.savestate_op.quick_save_attempted, "F5 quick-save attempted");
    check(s1.savestate_op.quick_save_succeeded, "F5 quick-save succeeded");
    check(s1.savestate_op.saved_slot == 5u, "F5 saved to configured slot 5");
    check(s1.savestate_op.saved_fnv1a64 != 0ull, "F5 recorded non-zero FNV-1a checksum");
    check(s1.diag_strip_visible, "F12 toggled static diag strip visible");
    check(!s1.static_diag_strip.empty(), "F12 static diag strip formatted");
    check(s1.audio_diag.nonzero_samples == 8ull, "AX audio nonzero samples tracked");
    check(s1.audio_diag.clipped_samples == 0ull, "AX audio zero clipped samples");
    check(s1.audio_diag.soft_limiter_verified, "AX soft-limiter verified true");
    check(s1.next_wait_us > 0.0 && s1.next_wait_us < vj::kVjV13NtscFieldPeriodUs,
          "59.94Hz pacer computed compensated wait_us");
    check(s1.vfx_expansion.mode == vj::VjV13VWatchMode::Slow, "Slow VFX mode classified");

    // 3. Release keys, then test F5 cooldown block within 30 frames
    vj::VjV14SessionFrameInput f_rel{};
    f_rel.host_input.hotkeys.frame_index = 125ull;
    (void)integrator.step_session_frame(f_rel);

    vj::VjV14SessionFrameInput f_cd{};
    f_cd.host_input.hotkeys.frame_index = 130ull;
    f_cd.host_input.hotkeys.key_f5_down = true;
    f_cd.host_input.hotkeys.selected_slot = 1u;
    f_cd.live_snapshot = &save_snap;
    const vj::VjV14RuntimeSessionSnapshot s_cd = integrator.step_session_frame(f_cd);
    check(s_cd.savestate_op.quick_save_cooldown_blocked, "F5 blocked during 30-frame cooldown");
    check(!s_cd.savestate_op.quick_save_attempted, "cooldown-blocked F5 did not write slot");

    // 4. Test F9 quick-load with checksum verification & live MEM1 restore + F10 aspect cycling (16:9 -> 21:9)
    std::vector<uint8_t> live_mem1(64u, static_cast<uint8_t>(0x11u));
    vj::VjV14SessionFrameInput f_load{};
    f_load.host_input.hotkeys.frame_index = 160ull;
    f_load.host_input.hotkeys.key_f9_down = true;
    f_load.host_input.hotkeys.key_f10_down = true;
    f_load.host_input.hotkeys.selected_slot = 5u;
    f_load.target_live_mem1 = &live_mem1;
    f_load.apply_live_restore = true;

    const vj::VjV14RuntimeSessionSnapshot s_load = integrator.step_session_frame(f_load);
    check(s_load.savestate_op.quick_load_attempted, "F9 quick-load attempted");
    check(s_load.savestate_op.quick_load_succeeded, "F9 quick-load checksum verified");
    check(s_load.savestate_op.live_mem1_mutated, "F9 restored live MEM1 buffer");
    check(s_load.savestate_op.loaded_fnv1a64 == s1.savestate_op.saved_fnv1a64,
          "loaded FNV-1a checksum matches saved checksum");
    check(live_mem1 == save_snap.mem1_raw,
          "live MEM1 payload restored verbatim");
    check(s_load.active_aspect == vj::VjV13AspectPreset::Ultrawide21x9,
          "F10 cycled aspect 16:9 -> 21:9");
    check(s_load.launcher_settings.aspect == ngc::NgcAspectMode::Aspect21x9,
          "F10 synced 21:9 into static launcher settings");

    // 5. Persist static settings and reload in a fresh integrator instance
    check(integrator.persist_settings(), "persist_settings wrote JSON to disk");

    vj::VjV14VulkanRuntimeIntegrator reloaded(cfg);
    check(reloaded.initialize_session(), "reloaded session initialized cleanly");
    check(reloaded.last_snapshot().settings_loaded_from_disk, "settings loaded from disk");
    check(reloaded.settings().aspect == ngc::NgcAspectMode::Aspect21x9,
          "persisted 21:9 aspect restored on reload");
    check(reloaded.settings().backend == ngc::NgcRenderBackend::Vulkan13,
          "reloaded backend remains Vulkan 1.3 under DEC-051");

    const auto first_reloaded = reloaded.step_session_frame({});
    check(first_reloaded.active_aspect == vj::VjV13AspectPreset::Ultrawide21x9 &&
          first_reloaded.vfx_expansion.target_aspect == 21.0f / 9.0f,
          "first reloaded frame uses the persisted 21:9 aspect and VFX bounds");

    // 6. Corrupt the slot and verify the live MEM1 buffer is preserved.
    const std::string slot_path = integrator.savestate_base().slot_file_path(5u);
    {
        std::fstream fs(slot_path, std::ios::in | std::ios::out | std::ios::binary);
        check(fs.is_open(), "opened slot for corruption test");
        fs.seekp(-1, std::ios::end);
        const char flipped = static_cast<char>(0xFF);
        fs.write(&flipped, 1);
    }
    std::vector<uint8_t> guarded_mem1(64u, static_cast<uint8_t>(0x22u));
    vj::VjV14SessionFrameInput f_corrupt{};
    f_corrupt.host_input.hotkeys.frame_index = 200ull;
    f_corrupt.host_input.hotkeys.key_f9_down = true;
    f_corrupt.host_input.hotkeys.selected_slot = 5u;
    f_corrupt.host_input.hotkeys.key_f10_down = true;
    f_corrupt.target_live_mem1 = &guarded_mem1;
    f_corrupt.apply_live_restore = true;
    const vj::VjV14RuntimeSessionSnapshot s_corrupt = reloaded.step_session_frame(f_corrupt);
    check(!s_corrupt.savestate_op.quick_load_succeeded, "corrupted slot rejected");
    check(s_corrupt.savestate_op.load_error == ngc::NgcSavestateError::ChecksumMismatch,
          "corrupted slot reported ChecksumMismatch");
    check(!s_corrupt.savestate_op.live_mem1_mutated, "corrupted slot did not mutate live MEM1");
    check(guarded_mem1[0] == static_cast<uint8_t>(0x22u), "guarded MEM1 untouched");
    check(s_corrupt.active_aspect == vj::VjV13AspectPreset::Standard4x3,
          "F10 cycles from the persisted 21:9 aspect to 4:3");

    {
        std::ofstream invalid(settings_path);
        invalid << "{";
    }
    check(!reloaded.initialize_session(), "malformed settings are reported");
    check(reloaded.is_initialized() && !reloaded.last_snapshot().settings_loaded_from_disk &&
          reloaded.last_snapshot().active_aspect == vj::VjV13AspectPreset::Widescreen16x9 &&
          reloaded.last_snapshot().pacer_diag.paced_frames == 0u,
          "reinitialization starts a fresh session with clean settings");

    std::error_code ec;
    std::filesystem::remove_all(work_dir, ec);

    if (g_failures == 0) {
        std::printf("[PASS] test_v14_vulkan_desktop_e2e_wiring: all checks passed.\n");
        return 0;
    }
    std::fprintf(stderr, "[FAIL] test_v14_vulkan_desktop_e2e_wiring: %d failure(s).\n", g_failures);
    return 1;
}

#include "vj_live_runtime_coordinator.hpp"

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {

int g_assertions_passed = 0;
int g_assertions_failed = 0;

void check(bool condition, const char* expr, int line) {
    if (condition) {
        ++g_assertions_passed;
    } else {
        ++g_assertions_failed;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check(static_cast<bool>(expr), #expr, __LINE__)

bool write_text_file_closed(const std::filesystem::path& path, std::string_view content) {
    std::error_code ec{};
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
        if (ec) {
            return false;
        }
    }
    {
        std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            return false;
        }
        ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
        ofs.flush();
        if (!ofs.good()) {
            return false;
        }
    }
    return true;
}

std::filesystem::path make_temp_test_root() {
    std::error_code ec{};
    const std::filesystem::path base = std::filesystem::temp_directory_path(ec);
    const std::filesystem::path root = (ec ? std::filesystem::path(".") : base) /
        "vj_live_runtime_coordinator_test_sandbox";
    std::filesystem::remove_all(root, ec);
    std::filesystem::create_directories(root, ec);
    return root;
}

} // namespace

int main() {
    using namespace vj::runtime;

    const std::filesystem::path temp_root = make_temp_test_root();
    const std::filesystem::path mods_root = temp_root / "mods";
    const std::filesystem::path saves_root = temp_root / "saves";
    const std::filesystem::path logs_root = temp_root / "logs";

    // Build synthetic community mods (strictly clean-room synthetic payloads).
    const std::string mod_alpha_json = R"({
        "id": "synthetic_alpha",
        "name": "Synthetic Alpha Pack",
        "version": "1.0.0",
        "author": "TestSuite",
        "supported_game_ids": ["GVFJ08"],
        "priority": 10,
        "enabled": true,
        "assets_subdir": "assets",
        "explicit_overrides": [
            {
                "virtual_fst_path": "ui/hud_palette.bin",
                "relative_file_path": "explicit/hud_palette_alpha.bin",
                "decompress_lzs": true
            }
        ]
    })";

    const std::string mod_beta_json = R"({
        "id": "synthetic_beta",
        "name": "Synthetic Beta High Priority",
        "version": "1.2.0",
        "author": "TestSuite",
        "supported_game_ids": ["GVFJ08"],
        "priority": 50,
        "enabled": true,
        "assets_subdir": "assets"
    })";

    const std::string mod_wrong_region_json = R"({
        "id": "synthetic_wrong_region",
        "name": "Wrong Region Pack",
        "version": "1.0.0",
        "author": "TestSuite",
        "supported_game_ids": ["GVFE08"],
        "priority": 99,
        "enabled": true,
        "assets_subdir": "assets"
    })";

    VJ_CHECK(write_text_file_closed(mods_root / "mod_alpha" / "mod.json", mod_alpha_json));
    VJ_CHECK(write_text_file_closed(mods_root / "mod_alpha" / "assets" / "stage" / "scene_a.dat", "ALPHA_SCENE"));
    VJ_CHECK(write_text_file_closed(mods_root / "mod_alpha" / "explicit" / "hud_palette_alpha.bin", "ALPHA_HUD"));

    VJ_CHECK(write_text_file_closed(mods_root / "mod_beta" / "mod.json", mod_beta_json));
    VJ_CHECK(write_text_file_closed(mods_root / "mod_beta" / "assets" / "stage" / "scene_a.dat", "BETA_SCENE"));

    VJ_CHECK(write_text_file_closed(mods_root / "mod_wrong_region" / "mod.json", mod_wrong_region_json));
    VJ_CHECK(write_text_file_closed(mods_root / "mod_wrong_region" / "assets" / "stage" / "scene_a.dat", "WRONG_REGION"));

    // 1. Initialization
    VjLiveRuntimeCoordinator coordinator{};
    VJ_CHECK(!coordinator.is_initialized());

    LiveCoordinatorConfig cfg{};
    cfg.active_game_id              = "GVFJ08";
    cfg.mods_root                   = mods_root;
    cfg.save_config.saves_root      = saves_root;
    cfg.save_config.game_id         = "GVFJ08";
    cfg.ppc_config.game_id          = "GVFJ08";
    cfg.ppc_config.crash_output_dir = logs_root.string();
    cfg.ppc_config.auto_write_crash_file = false;
    cfg.tas_auto_lap_interval_frames = 2u;
    cfg.mount_save_card_on_init     = true;
    cfg.scan_and_apply_mods_on_init = true;
    cfg.start_audio_on_init         = false;

    const LiveCoordinatorInitReport init_rep = coordinator.initialize(cfg);
    VJ_CHECK(init_rep.ok);
    VJ_CHECK(coordinator.is_initialized());
    VJ_CHECK(init_rep.save_card_mounted);
    VJ_CHECK(coordinator.save_card().is_mounted());
    VJ_CHECK(init_rep.mod_scan_report.mods_accepted == 2u);
    VJ_CHECK(init_rep.mod_scan_report.mods_skipped_region == 1u);
    VJ_CHECK(coordinator.mod_loader().loaded_manifests().size() == 2u);

    // 2. Mod FST override resolution (priority ordering, explicit override, and path traversal guard)
    const FstOverrideResolution stage_ov = coordinator.resolve_fst_override("/stage/scene_a.dat");
    VJ_CHECK(stage_ov.overridden);
    VJ_CHECK(stage_ov.mod_id == "synthetic_beta");
    VJ_CHECK(stage_ov.mod_priority == 50);
    VJ_CHECK(!stage_ov.from_explicit_override);
    VJ_CHECK(stage_ov.normalized_vpath == "stage/scene_a.dat");

    const FstOverrideResolution hud_ov = coordinator.resolve_fst_override("UI\\HUD_PALETTE.BIN");
    VJ_CHECK(hud_ov.overridden);
    VJ_CHECK(hud_ov.mod_id == "synthetic_alpha");
    VJ_CHECK(hud_ov.from_explicit_override);
    VJ_CHECK(hud_ov.decompress_lzs);

    const FstOverrideResolution miss_ov = coordinator.resolve_fst_override("stage/nonexistent.dat");
    VJ_CHECK(!miss_ov.overridden);

    const FstOverrideResolution trav_ov = coordinator.resolve_fst_override("../secret/escape.dat");
    VJ_CHECK(!trav_ov.overridden);

    const FstOverrideResolution drive_ov = coordinator.resolve_fst_override("C:\\Temp\\escape.dat"); // ngc-audit: allow-drive-path
    VJ_CHECK(!drive_ov.overridden);

    // 3. Frame begin/end + VFX audio pitch modulation + telemetry accumulation
    const LiveFrameBeginReport b0 = coordinator.on_frame_begin(0ull, 0u);
    VJ_CHECK(b0.applied_vfx_mode == VfxTimeScaleMode::Normal);
    VJ_CHECK(std::fabs(b0.audio_pitch_scale - 1.0f) < 0.01f);

    LiveFrameMetrics m0{};
    m0.frame_index       = 0ull;
    m0.frame_duration_ms = 16.6667;
    m0.ppc_insns         = 120000ull;
    m0.gx_draw_calls     = 42u;
    m0.gx_triangles      = 3200u;
    const LiveFrameEndReport e0 = coordinator.on_frame_end(m0);
    VJ_CHECK(e0.hle_stepped);
    VJ_CHECK(e0.audio_pumped);
    VJ_CHECK(e0.total_frames_completed == 1ull);

    const LiveFrameBeginReport b1 = coordinator.on_frame_begin(1ull, cfg.vfx_slow_mask);
    VJ_CHECK(b1.applied_vfx_mode == VfxTimeScaleMode::Slow);
    VJ_CHECK(std::fabs(b1.audio_pitch_scale - 0.5f) < 0.01f);

    LiveFrameMetrics m1 = m0;
    m1.frame_index       = 1ull;
    m1.frame_duration_ms = 16.5;
    m1.ppc_insns         = 135000ull;
    const LiveFrameEndReport e1 = coordinator.on_frame_end(m1);
    VJ_CHECK(e1.total_frames_completed == 2ull);

    const LiveFrameBeginReport b2 = coordinator.on_frame_begin(2ull, cfg.vfx_mach_speed_mask);
    VJ_CHECK(b2.applied_vfx_mode == VfxTimeScaleMode::MachSpeed);
    VJ_CHECK(std::fabs(b2.audio_pitch_scale - 1.25f) < 0.01f);

    LiveFrameMetrics m2 = m0;
    m2.frame_index       = 2ull;
    m2.frame_duration_ms = 16.2;
    m2.ppc_insns         = 150000ull;
    const LiveFrameEndReport e2 = coordinator.on_frame_end(m2);
    VJ_CHECK(e2.total_frames_completed == 3ull);
    VJ_CHECK(coordinator.ppc_exec().stats().frames_pushed == 3ull);
    VJ_CHECK(coordinator.hle_bridge().snapshot().frames_stepped == 3ull);
    VJ_CHECK(coordinator.audio_pipeline().stats().total_pumps == 3ull);

    // 4. TAS recording & replay pad override multiplexing
    const TasMovieMetadata meta{};
    coordinator.tas_capture().begin_recording(meta);

    const XInputSample live_xinput{};
    const KeyboardSample live_keyboard{};
    const TasStepOutput rec0 = coordinator.step_tas_or_live_pad(live_xinput, live_keyboard, 16.6667, 50000ull);
    const TasStepOutput rec1 = coordinator.step_tas_or_live_pad(live_xinput, live_keyboard, 16.6667, 50000ull);
    VJ_CHECK(rec0.recorded_frame);
    VJ_CHECK(rec1.recorded_frame);
    VJ_CHECK(!rec0.from_tas_replay);

    const TasMovie recorded_movie = coordinator.tas_capture().stop_recording();
    const bool replay_started = coordinator.tas_capture().start_replay(recorded_movie, true);
    VJ_CHECK(replay_started);
    VJ_CHECK(coordinator.tas_capture().mode() == TasMuxMode::ReplayOverride);

    const TasStepOutput rep0 = coordinator.step_tas_or_live_pad(live_xinput, live_keyboard, 16.6667, 50000ull);
    const TasStepOutput rep1 = coordinator.step_tas_or_live_pad(live_xinput, live_keyboard, 16.6667, 50000ull);
    const TasStepOutput rep_eof = coordinator.step_tas_or_live_pad(live_xinput, live_keyboard, 16.6667, 50000ull);
    VJ_CHECK(rep0.from_tas_replay);
    VJ_CHECK(rep1.from_tas_replay);
    VJ_CHECK(!rep_eof.from_tas_replay);
    VJ_CHECK(coordinator.tas_override_steps() == 2ull);
    VJ_CHECK(coordinator.pad_steps_executed() == 5ull);

    // 5. Crash halt synthesis (halted-to-zero using synthetic empty reader)
    const GuestPpcCrashState guest_state{};
    const ReadBe32Fn empty_reader{};
    const PpcHaltSynthesisResult halt_res = coordinator.handle_guest_halt(
        guest_state,
        empty_reader,
        "synthetic_zero_pc_halt_test",
        {},
        {},
        true
    );
    VJ_CHECK(halt_res.synthesized);
    VJ_CHECK(halt_res.halted_to_zero);
    VJ_CHECK(!halt_res.sanitized_report.empty());
    VJ_CHECK(coordinator.is_halted());
    VJ_CHECK(coordinator.guest_halt_count() == 1ull);
    VJ_CHECK(coordinator.ppc_exec().stats().crash_dumps_synthesized >= 1ull);

    // 6. Unified diagnostics JSON export
    const std::string diag_json = coordinator.export_diagnostics_json();
    VJ_CHECK(!diag_json.empty());
    VJ_CHECK(diag_json.front() == '{' && diag_json.back() == '}');
    VJ_CHECK(diag_json.find("\"active_game_id\":\"GVFJ08\"") != std::string::npos);
    VJ_CHECK(diag_json.find("\"frames_completed\":3") != std::string::npos);
    VJ_CHECK(diag_json.find("\"halted\":true") != std::string::npos);
    VJ_CHECK(diag_json.find("\"synthetic_zero_pc_halt_test\"") != std::string::npos);
    VJ_CHECK(diag_json.find("\"ppc_exec\":{") != std::string::npos);
    VJ_CHECK(diag_json.find("\"save_card\":{") != std::string::npos);
    VJ_CHECK(diag_json.find("\"tas_capture\":{") != std::string::npos);
    VJ_CHECK(diag_json.find("\"mod_loader\":{") != std::string::npos);
    VJ_CHECK(diag_json.find("\"audio\":{") != std::string::npos);
    VJ_CHECK(diag_json.find("\"hle\":{") != std::string::npos);

    // Clean unmount before deleting temporary sandbox directory.
    VJ_CHECK(coordinator.save_card().unmount());
    std::error_code cleanup_ec{};
    std::filesystem::remove_all(temp_root, cleanup_ec);

    std::cout << "test_live_runtime_coordinator: passed=" << g_assertions_passed
              << " failed=" << g_assertions_failed << "\n";
    return (g_assertions_failed == 0) ? 0 : 1;
}

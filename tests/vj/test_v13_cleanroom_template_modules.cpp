#include "vj_v13_cleanroom_launcher_settings.hpp"
#include "vj_v13_cleanroom_savestate_base.hpp"

#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

void expect_true(bool cond, const char* msg) {
    if (!cond) {
        std::fprintf(stderr, "FAIL: %s\n", msg);
        ++g_failures;
    }
}

void test_savestate_cleanroom_roundtrip_and_integrity() {
    const std::filesystem::path tmp_dir =
        std::filesystem::temp_directory_path() / "ngc_cleanroom_savestate_test";
    std::filesystem::create_directories(tmp_dir);

    ngc::NgcGameProfile profile{};
    profile.game_id = "NGC001";
    profile.anchor_pc = 0x00001000u;
    profile.mem1_size = 4096u;

    ngc::NgcCleanroomSavestateBase mgr(profile, tmp_dir.string(), 3u);

    ngc::NgcSavestateSnapshot snap{};
    snap.game_id = "NGC001";
    snap.frame_counter = 1234ull;
    snap.pc = 0x00001040u;
    snap.state_flags = 0x05u;
    snap.gpr[3] = 42u;
    snap.mem1_raw = {0x11u, 0x22u, 0x33u, 0x44u};

    uint32_t slot0 = 99u;
    expect_true(mgr.save_next_ring_slot(snap, &slot0) == ngc::NgcSavestateError::Ok, "Ring slot 0 save succeeds");
    expect_true(slot0 == 0u, "First ring slot must be 0");
    expect_true(mgr.active_ring_slot() == 1u, "Ring pointer advanced to 1");

    // Shadow dry-run load must NOT mutate live RAM
    std::vector<uint8_t> live_ram = {0xAAu, 0xBBu};
    const ngc::NgcSavestateLoadResult dry = mgr.load_slot(0u, &live_ram, false);
    expect_true(dry.error == ngc::NgcSavestateError::Ok, "Shadow dry-run load succeeds");
    expect_true(dry.shadow_dry_run && !dry.live_mem1_mutated, "Shadow dry-run must not mutate live RAM");
    expect_true(live_ram.size() == 2u && live_ram[0] == 0xAAu, "Live RAM untouched on shadow load");

    // Apply restore mutates live RAM
    const ngc::NgcSavestateLoadResult applied = mgr.load_slot(0u, &live_ram, true);
    expect_true(applied.error == ngc::NgcSavestateError::Ok, "Applied load succeeds");
    expect_true(applied.live_mem1_mutated && live_ram == snap.mem1_raw, "Live RAM restored on apply_restore=true");

    // Tamper detection via FNV-1a checksum
    std::vector<uint8_t> raw_bytes;
    expect_true(mgr.serialize_snapshot(snap, raw_bytes) == ngc::NgcSavestateError::Ok, "Serialize succeeds");
    raw_bytes.back() ^= 0xFFu;
    const ngc::NgcSavestateLoadResult tampered = mgr.deserialize_snapshot(raw_bytes);
    expect_true(tampered.error == ngc::NgcSavestateError::ChecksumMismatch, "Tampered payload must fail FNV-1a check");

    // Mismatched game ID rejected
    ngc::NgcSavestateSnapshot wrong_id = snap;
    wrong_id.game_id = "NGC002";
    expect_true(mgr.save_slot(1u, wrong_id) == ngc::NgcSavestateError::GameIdMismatch, "Wrong game_id rejected");

    uint32_t untouched_slot = 99u;
    expect_true(mgr.save_next_ring_slot(wrong_id, &untouched_slot) == ngc::NgcSavestateError::GameIdMismatch,
                "Failed ring write reports the original error");
    expect_true(mgr.active_ring_slot() == 1u && untouched_slot == 99u, "Failed write preserves ring state");
    expect_true(mgr.load_slot(0u, nullptr, true).error == ngc::NgcSavestateError::MissingRestoreTarget,
                "Restore needs a live target");
    ++snap.frame_counter;
    expect_true(mgr.save_slot(0u, snap) == ngc::NgcSavestateError::Ok &&
                mgr.load_slot(0u).snapshot.frame_counter == snap.frame_counter,
                "Saving to an occupied slot replaces it");

    std::filesystem::remove(mgr.slot_file_path(0u));
    std::filesystem::remove(tmp_dir);
}

void test_launcher_settings_cleanroom_defaults_and_persistence() {
    ngc::NgcCleanroomLauncherSettings model({"NGC001", "NGC002"});
    const ngc::NgcLauncherSettingsData def = ngc::NgcCleanroomLauncherSettings::make_clean_defaults();

    expect_true(def.backend == ngc::NgcRenderBackend::Vulkan13, "Default backend must be Vulkan13");
    expect_true(def.iso_path.empty(), "Rule 1: default iso_path must be strictly empty");
    expect_true(model.validate(def).valid, "Clean defaults must validate");
    expect_true(model.is_supported_game_id("NGC001"), "Runtime-injected NGC001 supported");
    expect_true(!model.is_supported_game_id("NGC999"), "Unknown game ID rejected");

    ngc::NgcLauncherSettingsData custom = def;
    custom.aspect = ngc::NgcAspectMode::Aspect21x9;
    custom.selected_game_id = "NGC002";
    expect_true(model.validate(custom).valid, "Valid injected game ID passes");

    const std::filesystem::path cfg_path =
        std::filesystem::temp_directory_path() / "ngc_cleanroom_launcher_test.json";
    expect_true(ngc::NgcCleanroomLauncherSettings::save_to_file(cfg_path.string(), custom), "Save JSON succeeds");

    ngc::NgcLauncherSettingsData loaded{};
    expect_true(ngc::NgcCleanroomLauncherSettings::load_from_file(cfg_path.string(), loaded), "Load JSON succeeds");
    expect_true(loaded.backend == ngc::NgcRenderBackend::Vulkan13, "Loaded backend is Vulkan13");
    expect_true(loaded.aspect == ngc::NgcAspectMode::Aspect21x9, "Loaded aspect is 21:9");
    expect_true(loaded.selected_game_id == "NGC002", "Loaded game ID matches");
    expect_true(loaded.iso_path.empty(), "Loaded iso_path remains empty");

    custom.fxaa_enabled = false;
    expect_true(ngc::NgcCleanroomLauncherSettings::save_to_file(cfg_path.string(), custom) &&
                ngc::NgcCleanroomLauncherSettings::load_from_file(cfg_path.string(), loaded) && !loaded.fxaa_enabled,
                "Saving to an existing settings file replaces it");

    // Invalid game ID fails validation
    loaded.selected_game_id = "UNLISTED";
    expect_true(!model.validate(loaded).valid, "Unlisted game ID fails validation");

    expect_true(!ngc::NgcCleanroomLauncherSettings::from_json(
                    R"({"resolution_scale":2garbage})", loaded),
                "Malformed numeric tokens are rejected");
    expect_true(!ngc::NgcCleanroomLauncherSettings::from_json(
                    R"({"locale":true,"iso_path":"en-US"})", loaded),
                "Wrong field type cannot consume the next key");
    expect_true(ngc::NgcCleanroomLauncherSettings::from_json(
                    R"({"iso_path":"\u4E2D\uD83D\uDE80\b"})", loaded) &&
                loaded.iso_path == "\xE4\xB8\xAD\xF0\x9F\x9A\x80\b",
                "Unicode escapes and control characters decode correctly");
    const auto encoded_settings = ngc::NgcCleanroomLauncherSettings::to_json(loaded);
    expect_true(ngc::NgcCleanroomLauncherSettings::from_json(encoded_settings, custom) &&
                custom.iso_path == loaded.iso_path, "Control bytes survive settings round trip");

    std::filesystem::remove(cfg_path);
}

}  // namespace

int main() {
    test_savestate_cleanroom_roundtrip_and_integrity();
    test_launcher_settings_cleanroom_defaults_and_persistence();
    if (g_failures != 0) {
        std::fprintf(stderr, "Total failures: %d\n", g_failures);
        return 1;
    }
    std::printf("test_v13_cleanroom_template_modules: ALL PASSED\n");
    return 0;
}

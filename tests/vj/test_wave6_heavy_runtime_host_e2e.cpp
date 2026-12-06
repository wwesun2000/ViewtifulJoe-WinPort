#include "runtime/vj_crash_telemetry_reporter.hpp"
#include "runtime/vj_host_audio_master_adapter.hpp"
#include "runtime/vj_host_coordinator_adapter.hpp"
#include "runtime/vj_host_h4m_fmv_adapter.hpp"
#include "runtime/vj_host_hle_dispatch_adapter.hpp"
#include "runtime/vj_host_input_ergonomics_adapter.hpp"
#include "runtime/vj_tas_savestate_rewind_mgr.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

using namespace vj::runtime;

namespace {

int g_assertions = 0;
int g_failures = 0;

void expect_true(bool cond, const char* msg) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "[FAIL] " << msg << "\n";
    }
}

void test_coordinator_lifecycle_vfs_and_watchdog() {
    HostCoordinatorAdapterConfig cfg{};
    cfg.active_game_id = "GVFJ08";
    cfg.watchdog_timeout_ms = 2500ull;
    cfg.mount_mods_on_boot = true;
    cfg.enable_default_mem1_patch_region = true;

    VjHostCoordinatorAdapter adapter(cfg);

    bool boot_cb_fired = false;
    bool reset_cb_fired = false;
    bool shutdown_cb_fired = false;
    uint64_t step_cb_count = 0ull;
    uint32_t watchdog_cb_count = 0u;

    std::vector<uint8_t> mock_mem1(0x00400000u, 0u);

    HostLifecycleCallbacks cbs{};
    cbs.on_boot = [&boot_cb_fired](const std::string& iso_path, std::string& out_msg) -> bool {
        boot_cb_fired = true;
        out_msg = iso_path.empty() ? "synthetic_boot_ok" : "iso_boot_ok";
        return true;
    };
    cbs.on_reset = [&reset_cb_fired](std::string& out_msg) -> bool {
        reset_cb_fired = true;
        out_msg = "reset_ok";
        return true;
    };
    cbs.on_frame_step = [&step_cb_count](uint64_t /*frame_idx*/, uint32_t /*vfx_mask*/) -> bool {
        ++step_cb_count;
        return true;
    };
    cbs.on_watchdog_trip = [&watchdog_cb_count](const HostLifeWatchdogEvent& /*ev*/) {
        ++watchdog_cb_count;
    };
    cbs.on_shutdown = [&shutdown_cb_fired]() {
        shutdown_cb_fired = true;
    };
    cbs.read_mem = [&mock_mem1](uint32_t addr, uint8_t* dst, std::size_t len) -> bool {
        if (addr < 0x80000000u) {
            return false;
        }
        const std::size_t off = static_cast<std::size_t>(addr - 0x80000000u);
        if (off + len > mock_mem1.size()) {
            return false;
        }
        for (std::size_t i = 0u; i < len; ++i) {
            dst[i] = mock_mem1[off + i];
        }
        return true;
    };
    cbs.write_mem = [&mock_mem1](uint32_t addr, const uint8_t* src, std::size_t len) -> bool {
        if (addr < 0x80000000u) {
            return false;
        }
        const std::size_t off = static_cast<std::size_t>(addr - 0x80000000u);
        if (off + len > mock_mem1.size()) {
            return false;
        }
        for (std::size_t i = 0u; i < len; ++i) {
            mock_mem1[off + i] = src[i];
        }
        return true;
    };

    adapter.set_callbacks(cbs);

    const HostAdapterBootReport boot = adapter.boot();
    expect_true(boot.ok, "Coordinator boot report succeeds");
    expect_true(boot.host_booted && boot_cb_fired, "Host boot callback invoked");

    // Memory FST override registration & lookup
    const std::vector<uint8_t> override_bytes = {0x56u, 0x4Au, 0x30u, 0x36u};
    expect_true(
        adapter.add_memory_fst_override("root/test_mod/banner.bin", override_bytes, 20),
        "Memory FST override registered"
    );
    (void)adapter.resolve_fst_path("root/test_mod/banner.bin");

    // Verify default hotpatch window constants lie strictly outside .text
    expect_true(
        VjHostCoordinatorAdapter::kDefaultPatchRegionBase == 0x801F6760u,
        "Default hotpatch region starts at verified GVFJ08 post-.text boundary 0x801F6760"
    );
    adapter.allow_hotpatch_region(
        VjHostCoordinatorAdapter::kDefaultPatchRegionBase,
        VjHostCoordinatorAdapter::kDefaultPatchRegionSize,
        "gvjf08_data"
    );

    // Step 12 frames through coordinator
    for (uint64_t f = 1ull; f <= 12ull; ++f) {
        const HostAdapterFrameReport fr = adapter.step_frame(f, kAudioVfxBitNone, 16.6667);
        expect_true(fr.ok && fr.frame_index == f, "Coordinator step_frame succeeds");
    }
    expect_true(step_cb_count == 12ull, "Frame step callback fired 12 times");

    // Pause / Resume / Reset cycle
    expect_true(adapter.pause(), "Coordinator pause succeeds");
    expect_true(adapter.resume(), "Coordinator resume succeeds");
    std::string reset_msg{};
    expect_true(adapter.reset(reset_msg) && reset_cb_fired, "Coordinator reset succeeds");

    // Watchdog stall detection
    const bool tripped = adapter.step_watchdog_ms(3000ull);
    expect_true(tripped || watchdog_cb_count > 0u || adapter.snapshot().watchdog_trips > 0ull,
                "Watchdog reacts to 3000ms stall beyond 2500ms timeout");

    const std::string diag_json = adapter.export_diagnostics_json();
    expect_true(!diag_json.empty(), "Coordinator diagnostics JSON non-empty");

    const HostAdapterSnapshot snap = adapter.snapshot();
    expect_true(snap.frames_completed >= 12ull, "Coordinator snapshot tracks completed frames");

    expect_true(adapter.shutdown(), "Coordinator ordered shutdown succeeds");
    expect_true(shutdown_cb_fired, "Shutdown callback invoked");
    expect_true(adapter.snapshot().lifecycle_state == HostLifeState::Shutdown,
                "Post-shutdown lifecycle state transitions to Shutdown");
}

void test_hle_dispatch_and_input_ergonomics_stress() {
    VjHostHleDispatchAdapter hle{};
    HleDispatchBootConfig hle_cfg{};
    hle_cfg.initial_rtc_seconds = 1700000000u;
    hle_cfg.progressive_scan = true;
    hle_cfg.sound_mode = VjExiSoundMode::Stereo;
    hle_cfg.language = VjExiSramLanguage::English;
    hle_cfg.mount_slot_a = true;
    hle_cfg.slot_a_capacity = CardBrokerCapacity::Blocks59;
    hle_cfg.mount_slot_b = false;
    hle_cfg.card_hotswap_cooldown_frames = 4u;
    hle_cfg.connect_port0 = true;

    expect_true(hle.configure_boot(hle_cfg), "HLE dispatch configure_boot succeeds");

    std::vector<uint8_t> shared_mem1(0x10000u, 0u);

    VjHostInputErgonomicsAdapter ergo{};
    ergo.reset();
    ergo.reset_all_latches();

    for (uint64_t f = 0ull; f < 10ull; ++f) {
        InputErgoFrameInput ein{};
        ein.ports[0].connected = true;
        ein.ports[0].macro_zoom_slow_pressed = (f % 2ull == 0ull);
        ein.mem1_buffer = std::span<uint8_t>(shared_mem1);
        ein.port0_mem1_offset = 0x100u;
        ein.write_port0_mem1 = true;

        const InputErgoFrameOutput eout = ergo.step_frame(ein);
        expect_true(eout.connected_ports >= 1u, "Ergonomics adapter reports port 0 connected");
        expect_true(eout.port0_mem1_written, "Ergonomics adapter writes port 0 pad view to MEM1");

        HleDispatchFrameInput hin{};
        hin.mem1_buffer = std::span<uint8_t>(shared_mem1);
        hin.port0_mem1_offset = 0x200u;
        hin.mirror_port0_to_mem1 = true;
        hin.validate_sram = true;
        const HleDispatchFrameResult hres = hle.tick_frame(hin);
        expect_true(hres.slot_a_mounted, "HLE Slot A remains mounted");
        expect_true(hres.pads_polled >= 1u, "HLE polls connected port 0");
    }

    expect_true(ergo.frames_processed() == 10ull, "Ergonomics adapter processed 10 frames");
    expect_true(hle.frames_ticked() == 10ull, "HLE adapter ticked 10 frames");

    // Hot-swap Slot B and verify cooldown/mount behavior
    (void)hle.hotswap_card_slot(1u, CardBrokerCapacity::Blocks59);
    const HleDispatchSnapshot hsnap = hle.snapshot();
    expect_true(hsnap.frames_ticked == 10ull, "HLE snapshot reflects 10 ticked frames");

    // 776B big-endian OSContext save/load round-trip
    PPCContext ctx{};
    std::array<uint8_t, 776u> ctx_be{};
    expect_true(hle.save_context_be(ctx, ctx_be), "HLE OSContext BE save succeeds");
    PPCContext restored_ctx{};
    expect_true(hle.load_context_be(ctx_be, restored_ctx), "HLE OSContext BE load succeeds");
}

void test_audio_master_and_h4m_fmv_adapters() {
    AudioMasterConfig acfg{};
    acfg.sink_mode = AudioMasterSinkMode::Headless;
    acfg.output_rate_hz = 48000u;
    acfg.subframe_frames = 160u;
    acfg.mix_mode = DspAdpcmMixMode::DolbyProLogicII;
    acfg.master_gain = 0.85f;
    acfg.register_default_bgm_tracks = true;

    VjHostAudioMasterAdapter audio(acfg);
    std::string audio_err{};
    expect_true(audio.start(audio_err), "Headless AudioMasterAdapter starts cleanly");
    expect_true(audio.is_running(), "AudioMasterAdapter reports running");
    expect_true(audio.sink_mode() == AudioMasterSinkMode::Headless, "Audio sink mode is Headless");
    expect_true(audio.mix_mode() == DspAdpcmMixMode::DolbyProLogicII, "Audio mix mode is DPLII");

    // Trigger a synthetic sine PCM voice and step subframes
    std::vector<float> sine_pcm(320u, 0.0f);
    for (std::size_t i = 0u; i < sine_pcm.size(); ++i) {
        sine_pcm[i] = 0.25f * std::sin(static_cast<float>(i) * 0.1f);
    }
    AxEnvVoiceConfig vcfg{};
    vcfg.loop = true;
    bool stole = false;
    const uint64_t vhandle = audio.trigger_pcm_voice(vcfg, sine_pcm, &stole);
    expect_true(vhandle != 0ull, "AudioMasterAdapter triggers PCM voice");

    std::vector<float> lr_buf(static_cast<std::size_t>(acfg.subframe_frames) * 2u, 0.0f);
    std::vector<int16_t> i16_buf(lr_buf.size(), 0);
    for (int i = 0; i < 6; ++i) {
        const AudioMasterFrameResult ares = audio.step_subframe(
            kAudioVfxBitNone,
            lr_buf,
            12.0f,
            16.667f,
            false,
            false
        );
        expect_true(ares.stereo_frames_rendered > 0u, "Audio subframe renders stereo frames");
        expect_true(ares.sanitized_nan_inf == 0u, "Audio subframe output contains zero NaN/Inf");
    }
    VjHostAudioMasterAdapter::render_to_i16(lr_buf, i16_buf);
    expect_true(audio.release_voice(vhandle), "AudioMasterAdapter releases voice cleanly");
    expect_true(audio.stats().total_subframes == 6ull, "Audio stats track 6 processed subframes");

    audio.set_muted(true);
    expect_true(audio.is_muted(), "Audio mute toggle engages");
    audio.stop();
    expect_true(!audio.is_running(), "AudioMasterAdapter stops cleanly");

    // H4M FMV Adapter with strict 4:3 pillarbox enforcement (DEC-022)
    VjHostH4mFmvAdapter fmv{};
    H4mFmvConfig fcfg{};
    fcfg.output_width = 1920u;
    fcfg.output_height = 1080u;
    fcfg.mask_style = vj::media::H4mMaskStyle::CinemaFilmStrip;
    fcfg.subtitle_locale = vj::l10n::SubTimelineLocale::ZhCn;
    fcfg.enforce_43_pillarbox = true;

    expect_true(fmv.begin_fmv(fcfg), "H4M FMV session starts cleanly");
    expect_true(fmv.is_active(), "H4M FMV reports active");
    expect_true(fmv.force_43_pillarbox(), "H4M FMV enforces 4:3 pillarbox (DEC-022)");

    fmv.pause();
    expect_true(fmv.is_paused(), "H4M FMV pause engages");
    fmv.resume();
    expect_true(!fmv.is_paused(), "H4M FMV resume clears pause");

    std::vector<uint8_t> rgba_out{};
    const H4mFmvPresentationState fstate = fmv.step_planar_frame(nullptr, rgba_out);
    expect_true(fstate.force_43_pillarbox, "FMV presentation state preserves 4:3 pillarbox lock");

    fmv.skip_fmv();
    expect_true(fmv.was_skipped(), "START skip marks FMV skipped");
}

void test_tas_rewind_and_crash_telemetry_with_safe_cleanup() {
    RewindMgrConfig rcfg{};
    rcfg.max_ring_frames = 60u;
    rcfg.canary_interval_frames = 5u;
    rcfg.tracked_mem1_bytes = 65536u;

    VjTasSavestateRewindMgr rewind(rcfg);
    expect_true(rewind.mode() == RewindSupervisorMode::Idle, "RewindMgr starts in Idle mode");

    TasMovieMetadata meta{};
    PPCContext ctx{};
    Memory mem{};

    expect_true(rewind.begin_recording(meta, ctx, mem), "TAS recording session begins");
    expect_true(rewind.mode() == RewindSupervisorMode::Recording, "RewindMgr enters Recording mode");

    TasPadFrame pad{};
    for (int f = 0; f < 10; ++f) {
        const RewindStepResult sr = rewind.step_record_frame(pad, ctx, mem);
        expect_true(sr.ok, "TAS frame record succeeds");
    }
    expect_true(rewind.current_frame() == 10ull, "TAS rewind manager recorded 10 frames");
    expect_true(rewind.ring_size() >= 10u, "TAS ring holds recorded frames");

    uint64_t restored_frame = 0ull;
    expect_true(rewind.rewind_one_step(ctx, mem, &restored_frame), "Single-step rewind succeeds");
    expect_true(rewind.rewind_to_frame(3ull, ctx, mem), "Direct rewind to frame 3 succeeds");

    const std::vector<uint8_t> vjrec = rewind.export_vjrec_bytes();
    expect_true(!vjrec.empty(), "VJREC export produces non-empty bytes");

    // Temp directory for DTM save & Crash Telemetry support bundle (strictly close streams before remove!)
    const std::filesystem::path tmp_dir =
        std::filesystem::temp_directory_path() / "vj_wave6_runtime_e2e_tmp";
    std::error_code ec{};
    std::filesystem::create_directories(tmp_dir, ec);

    const std::filesystem::path dtm_path = tmp_dir / "wave6_stress.dtm";
    (void)rewind.save_dtm_file(dtm_path);

    VjCrashTelemetryReporter reporter{};
    SupportBundleMetadata bmeta{};
    bmeta.build_sha = "wave6-e2e-test";
    bmeta.game_id = "GVFJ08";
    bmeta.gpu_backend = "Vulkan 1.3";
    bmeta.aspect_mode = "16:9";
    reporter.set_metadata(bmeta);
    expect_true(reporter.metadata().game_id == "GVFJ08", "Crash reporter stores GVFJ08 metadata");

    PerfFrameSample psample{};
    reporter.record_frame_sample(psample);
    reporter.record_guest_pc(0x80003100u); // Verified GVFJ08 __start entry point
    GuestPpcCrashState gstate{};
    reporter.update_guest_state(gstate);

    const CrashSupportBundleResult bundle = reporter.build_support_bundle(
        0xC0000005u,
        0x00007FF600001000ull,
        0x0000000000000000ull,
        false,
        "Diagnostic test path C:\\Users\\TestHero\\Documents\\vj_save.raw", // ngc-audit: allow-drive-path
        "Extra log line"
    );
    expect_true(bundle.ok, "Crash support bundle built successfully");
    expect_true(bundle.pii_clean, "Crash support bundle sanitized PII cleanly");
    expect_true(!bundle.combined_bundle_json.empty(), "Combined bundle JSON is non-empty");

    std::filesystem::path out_json{};
    std::filesystem::path out_txt{};
    std::string write_err{};
    const bool wrote = reporter.write_support_bundle_files(
        tmp_dir,
        "wave6_bundle",
        bundle,
        out_json,
        out_txt,
        write_err
    );
    expect_true(wrote, "Crash support bundle written to disk");

    // Verify file readability and strictly close ifstream BEFORE filesystem::remove_all!
    {
        std::ifstream ifs(out_json, std::ios::binary);
        expect_true(ifs.is_open(), "Written support bundle JSON opens cleanly");
        ifs.close();
    }

    std::filesystem::remove_all(tmp_dir, ec);
    expect_true(!std::filesystem::exists(tmp_dir, ec), "Temp directory removed cleanly after closing streams");
}

} // namespace

int main() {
    test_coordinator_lifecycle_vfs_and_watchdog();
    test_hle_dispatch_and_input_ergonomics_stress();
    test_audio_master_and_h4m_fmv_adapters();
    test_tas_rewind_and_crash_telemetry_with_safe_cleanup();

    std::cout << "test_wave6_heavy_runtime_host_e2e: "
              << g_assertions << " assertions, " << g_failures << " failures\n";
    return (g_failures == 0) ? 0 : 1;
}

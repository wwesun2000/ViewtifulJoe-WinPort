@echo off
setlocal enabledelayedexpansion
cd /d "%~dp0\.."

if not defined VJ_ENABLE_LOCAL_AOT set "VJ_ENABLE_LOCAL_AOT=OFF"
if not defined VJ_AOT_LIB set "VJ_AOT_LIB=%CD%\build\generated_aot\vj_aot_generated.lib"
set "AOT_FLAGS="
set "AOT_LINK="
if /I "%VJ_ENABLE_LOCAL_AOT%"=="ON" if exist "%VJ_AOT_LIB%" (
    set "AOT_FLAGS=/MD /DVJ_HAS_LOCAL_AOT=1"
    set AOT_LINK="%VJ_AOT_LIB%"
)

where cmake >nul 2>nul
if not errorlevel 1 (
    echo [1/2] Configuring CMake ^(Visual Studio 17 2022 x64^)...
    cmake -S . -B build\full -G "Visual Studio 17 2022" -A x64 -DVJ_ENABLE_LOCAL_AOT=%VJ_ENABLE_LOCAL_AOT% "-DVJ_AOT_LIB=%VJ_AOT_LIB%" "-DCMAKE_RUNTIME_OUTPUT_DIRECTORY=%CD%/build/full"
    if not errorlevel 1 (
        echo [2/2] Building all Viewtiful Joe WinPort targets...
        cmake --build build\full --config Release --parallel
        if not errorlevel 1 (
            echo [OK] CMake build complete.
            exit /b 0
        )
    )
    echo [WARN] CMake build failed or incomplete; falling back to direct MSVC cl.exe...
) else (
    echo [INFO] cmake not found on PATH; using direct MSVC cl.exe + link.exe x64 build...
)

set "VCVARS="
for %%E in (BuildTools Community Professional Enterprise) do (
    if exist "C:\Program Files (x86)\Microsoft Visual Studio\2022\%%E\VC\Auxiliary\Build\vcvars64.bat" (
        set "VCVARS=C:\Program Files (x86)\Microsoft Visual Studio\2022\%%E\VC\Auxiliary\Build\vcvars64.bat"
        goto :found_vs
    )
    if exist "C:\Program Files\Microsoft Visual Studio\2022\%%E\VC\Auxiliary\Build\vcvars64.bat" (
        set "VCVARS=C:\Program Files\Microsoft Visual Studio\2022\%%E\VC\Auxiliary\Build\vcvars64.bat"
        goto :found_vs
    )
)

:found_vs
if "%VCVARS%"=="" (
    echo [ERROR] Visual Studio 2022 vcvars64.bat not found.
    exit /b 1
)
call "%VCVARS%" >nul
if errorlevel 1 exit /b 1

if not exist build\full\obj mkdir build\full\obj
if not exist build\full\Release mkdir build\full\Release

cl /nologo %AOT_FLAGS% /std:c++20 /O2 /EHsc /bigobj /utf-8 /W4 /MP ^
    /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /DVJ_HAS_GFX=1 /DVJ_HAS_L10N=1 /DVJ_HAS_RUNTIME=1 /DVJ_HAS_MCP=1 ^
    /Iinclude /Isrc /Isrc/decompiled /Isrc/gfx /Isrc/l10n /Isrc/mcp /Isrc/runtime /Isrc/launcher /Itests/vj ^
    /c ^
    src\decompiled\vj_decomp_abi_types.cpp ^
    src\decompiled\vj_decomp_ai_director_pacing.cpp ^
    src\decompiled\vj_decomp_anim_state_blender.cpp ^
    src\decompiled\vj_decomp_boss_ai_act1.cpp ^
    src\decompiled\vj_decomp_boss_ai_act2.cpp ^
    src\decompiled\vj_decomp_boss_frame_data_table.cpp ^
    src\decompiled\vj_decomp_camera_cinematics_mgr.cpp ^
    src\decompiled\vj_decomp_camera_director.cpp ^
    src\decompiled\vj_decomp_campaign_runner.cpp ^
    src\decompiled\vj_decomp_checkpoint_save_codec.cpp ^
    src\decompiled\vj_decomp_collision_solver.cpp ^
    src\decompiled\vj_decomp_combat_engine_full.cpp ^
    src\decompiled\vj_decomp_cutscene_director.cpp ^
    src\decompiled\vj_decomp_destructible_props_fsm.cpp ^
    src\decompiled\vj_decomp_dispatch_registry.cpp ^
    src\decompiled\vj_decomp_effect_particles.cpp ^
    src\decompiled\vj_decomp_enemy_dodge_ai.cpp ^
    src\decompiled\vj_decomp_entity_pool.cpp ^
    src\decompiled\vj_decomp_fst_stage_loader.cpp ^
    src\decompiled\vj_decomp_gameplay_coordinator.cpp ^
    src\decompiled\vj_decomp_gx_matrix_hooks.cpp ^
    src\decompiled\vj_decomp_hero_alastor_devil_fx.cpp ^
    src\decompiled\vj_decomp_hero_captain_blue_fx.cpp ^
    src\decompiled\vj_decomp_hero_silvia_replay_fx.cpp ^
    src\decompiled\vj_decomp_hero_variants.cpp ^
    src\decompiled\vj_decomp_hud_meter_model.cpp ^
    src\decompiled\vj_decomp_input_buffer_grace.cpp ^
    src\decompiled\vj_decomp_math_mtx.cpp ^
    src\decompiled\vj_decomp_player_combat_moves.cpp ^
    src\decompiled\vj_decomp_sdk_math_bridge.cpp ^
    src\decompiled\vj_decomp_shop_progression.cpp ^
    src\decompiled\vj_decomp_six_machine_shmup.cpp ^
    src\decompiled\vj_decomp_slot_bonus_gamble.cpp ^
    src\decompiled\vj_decomp_sound_trigger_router.cpp ^
    src\decompiled\vj_decomp_speedrun_split_tracker.cpp ^
    src\decompiled\vj_decomp_stage1_theater.cpp ^
    src\decompiled\vj_decomp_stage2_castle.cpp ^
    src\decompiled\vj_decomp_stage3_undersea.cpp ^
    src\decompiled\vj_decomp_stage4_escape.cpp ^
    src\decompiled\vj_decomp_stage5_thunder.cpp ^
    src\decompiled\vj_decomp_stage6_gauntlet.cpp ^
    src\decompiled\vj_decomp_stage7_finale.cpp ^
    src\decompiled\vj_decomp_stage_fsm.cpp ^
    src\decompiled\vj_decomp_stage_gimmicks.cpp ^
    src\decompiled\vj_decomp_sweet_mode_rules.cpp ^
    src\decompiled\vj_decomp_title_fsm.cpp ^
    src\decompiled\vj_decomp_unlocks_and_extras.cpp ^
    src\decompiled\vj_decomp_vfx_combat_sim.cpp ^
    src\decompiled\vj_decomp_vfx_economy.cpp ^
    src\decompiled\vj_decomp_vwatch_ability_tree.cpp ^
  src\gfx\vj_v3_film_grain_widescreen.cpp ^
  src\l10n\vj_v3_live_combat_l10n_bridge.cpp ^
  src\runtime\vj_v3_playability_input_audio_guard.cpp ^
  tests\vj\test_v3_film_grain_widescreen.cpp ^
  tests\vj\test_v3_live_combat_l10n_bridge.cpp ^
  tests\vj\test_v3_playability_input_audio_guard.cpp ^
  src\gfx\vj_v6_active_vfx_compositor.cpp ^
  src\gfx\vj_v6_toon_ramp_parity_verifier.cpp ^
  src\gfx\vj_v6_widescreen_camera_guard.cpp ^
  src\launcher\vj_v6_desktop_input_profiles.cpp ^
  src\runtime\vj_v6_fiber_dvd_watchdog.cpp ^
  src\runtime\vj_v6_live_host_bridge.cpp ^
  tests\vj\test_v6_active_vfx_compositor.cpp ^
  tests\vj\test_v6_desktop_input_profiles.cpp ^
  tests\vj\test_v6_fiber_dvd_watchdog.cpp ^
  tests\vj\test_v6_live_host_bridge.cpp ^
  tests\vj\test_v6_toon_ramp_parity_verifier.cpp ^
  tests\vj\test_v6_widescreen_camera_guard.cpp ^
  src\decompiled\vj_recomp_v7_ax_dvd_stream.cpp ^
  src\decompiled\vj_recomp_v7_gx_mtx_lighting.cpp ^
  src\decompiled\vj_recomp_v7_stage_vfx_cam.cpp ^
  src\gfx\vj_v7_dual_backend_render_pack.cpp ^
  src\l10n\vj_v7_live_subtitle_engine.cpp ^
  src\runtime\vj_v7_frame_pacer_sync.cpp ^
  src\runtime\vj_v7_live_runtime_wiring_pack.cpp ^
  src\runtime\vj_v7_quick_savestate_mgr.cpp ^
  tests\vj\test_recomp_v7_ax_dvd_stream.cpp ^
  tests\vj\test_recomp_v7_gx_mtx_lighting.cpp ^
  tests\vj\test_recomp_v7_stage_vfx_cam.cpp ^
  tests\vj\test_v7_dual_backend_render_pack.cpp ^
  tests\vj\test_v7_frame_pacer_sync.cpp ^
  tests\vj\test_v7_live_runtime_wiring_pack.cpp ^
  tests\vj\test_v7_live_subtitle_engine.cpp ^
  tests\vj\test_v7_quick_savestate_mgr.cpp ^
  src\decompiled\vj_recomp_v8_boss_enemy_ai.cpp ^
  src\decompiled\vj_recomp_v8_pad_card_exi.cpp ^
  src\decompiled\vj_recomp_v8_player_vwatch_fsm.cpp ^
  src\gfx\vj_v8_shader_uniform_bridge.cpp ^
  src\l10n\vj_v8_comic_bubble_atlas.cpp ^
  src\launcher\vj_v8_launcher_settings_model.cpp ^
  src\runtime\vj_v8_audio_ring_resiliency.cpp ^
  src\runtime\vj_v8_region_iso_adapter.cpp ^
  tests\vj\test_recomp_v8_boss_enemy_ai.cpp ^
  tests\vj\test_recomp_v8_pad_card_exi.cpp ^
  tests\vj\test_recomp_v8_player_vwatch_fsm.cpp ^
  tests\vj\test_v8_audio_ring_resiliency.cpp ^
  tests\vj\test_v8_comic_bubble_atlas.cpp ^
  tests\vj\test_v8_launcher_settings_model.cpp ^
  tests\vj\test_v8_region_iso_adapter.cpp ^
  tests\vj\test_v8_shader_uniform_bridge.cpp ^
  src\decompiled\vj_recomp_v9_master_dispatch.cpp ^
  src\gfx\vj_v9_final_render_facade.cpp ^
  src\launcher\vj_v9_pause_quick_menu.cpp ^
  src\runtime\vj_v9_desktop_playability_controller.cpp ^
  src\runtime\vj_v9_soak_telemetry_recorder.cpp ^
  tests\vj\test_recomp_v9_master_dispatch.cpp ^
  tests\vj\test_v9_desktop_playability_controller.cpp ^
  tests\vj\test_v9_final_render_facade.cpp ^
  tests\vj\test_v9_pause_quick_menu.cpp ^
  tests\vj\test_v9_soak_telemetry_recorder.cpp ^
  src\runtime\vj_v10_host_cli_binder.cpp ^
  tests\vj\test_v10_host_cli_binder.cpp ^
  src\decompiled\vj_recomp_v11_hot_gx_vtx_batch.cpp ^
  src\decompiled\vj_recomp_v11_hot_hvqm4_yuv.cpp ^
  src\decompiled\vj_recomp_v11_hot_mem_lzs.cpp ^
  src\decompiled\vj_recomp_v11_hot_mtx_vec_quat.cpp ^
  src\gfx\vj_v11_vulkan_sync_guard.cpp ^
  src\l10n\vj_v11_inplace_mes_tex_replacer.cpp ^
  src\runtime\vj_v11_h4m_av_pacer.cpp ^
  src\runtime\vj_v11_hotspot_profiler.cpp ^
  tests\vj\test_recomp_v11_hot_gx_vtx_batch.cpp ^
  tests\vj\test_recomp_v11_hot_hvqm4_yuv.cpp ^
  tests\vj\test_recomp_v11_hot_mem_lzs.cpp ^
  tests\vj\test_recomp_v11_hot_mtx_vec_quat.cpp ^
  tests\vj\test_v11_h4m_av_pacer.cpp ^
  tests\vj\test_v11_hotspot_profiler.cpp ^
  tests\vj\test_v11_inplace_mes_tex_replacer.cpp ^
  tests\vj\test_v11_vulkan_sync_guard.cpp ^
  src\gfx\vj_v12_vwatch_vfx_guard.cpp ^
  src\runtime\vj_v12_desktop_hud_hotkeys.cpp ^
  tests\vj\test_v12_vwatch_vfx_guard.cpp ^
  tests\vj\test_v12_desktop_hud_hotkeys.cpp ^
  src\runtime\vj_v13_vulkan_host_wiring.cpp ^
  src\runtime\vj_v13_cleanroom_savestate_base.cpp ^
  src\launcher\vj_v13_cleanroom_launcher_settings.cpp ^
  tests\vj\test_v13_vulkan_host_wiring.cpp ^
  tests\vj\test_v13_cleanroom_template_modules.cpp ^
  src\runtime\vj_v14_vulkan_runtime_integrator.cpp ^
  tests\vj\test_v14_vulkan_desktop_e2e_wiring.cpp ^
  src\runtime\vj_v15_aot_dispatch_runtime.cpp ^
  src\runtime\vj_v15_pc_hotspot_profiler.cpp ^
  src\runtime\vj_v15_sdk_native_math_mem.cpp ^
  tests\vj\test_v15_aot_dispatch_runtime.cpp ^
  tests\vj\test_v15_pc_hotspot_profiler.cpp ^
  tests\vj\test_v15_sdk_native_math_mem.cpp ^
    /Fo:build\full\obj\
if errorlevel 1 exit /b 1

cl /nologo %AOT_FLAGS% /std:c++20 /O2 /EHsc /bigobj /utf-8 /W4 /MP ^
    /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /DVJ_HAS_GFX=1 /DVJ_HAS_L10N=1 /DVJ_HAS_RUNTIME=1 /DVJ_HAS_MCP=1 ^
    /Iinclude /Isrc /Isrc/decompiled /Isrc/gfx /Isrc/l10n /Isrc/mcp /Isrc/runtime /Isrc/launcher /Itests/vj ^
    /c ^
    src\decompiled\vj_lift_game_boot_title_fsm.cpp ^
    src\decompiled\vj_lift_game_camera_widescreen.cpp ^
    src\decompiled\vj_lift_game_main_loop_fibers.cpp ^
    src\decompiled\vj_lift_game_pad_rumble_hooks.cpp ^
    src\decompiled\vj_lift_game_vfx_shader_hooks.cpp ^
    src\decompiled\vj_lift_master_catalog.cpp ^
    src\decompiled\vj_lift_sdk_ax_audio.cpp ^
    src\decompiled\vj_lift_sdk_ax_prof_synth_deep.cpp ^
    src\decompiled\vj_lift_sdk_card_advanced.cpp ^
    src\decompiled\vj_lift_sdk_card_subsystem.cpp ^
    src\decompiled\vj_lift_sdk_dsp_mix_reverb.cpp ^
    src\decompiled\vj_lift_sdk_dvd_extended.cpp ^
    src\decompiled\vj_lift_sdk_dvd_vfs.cpp ^
    src\decompiled\vj_lift_sdk_exi_si_pad.cpp ^
    src\decompiled\vj_lift_sdk_gx_core.cpp ^
    src\decompiled\vj_lift_sdk_gx_perf_pixel_stubs.cpp ^
    src\decompiled\vj_lift_sdk_gx_pipeline.cpp ^
    src\decompiled\vj_lift_sdk_hvqm4_proview.cpp ^
    src\decompiled\vj_lift_sdk_ieee_math_libc.cpp ^
    src\decompiled\vj_lift_sdk_mtx_vec_quat.cpp ^
    src\decompiled\vj_lift_sdk_os_boot_font_rtc.cpp ^
    src\decompiled\vj_lift_sdk_os_memory_cache.cpp ^
    src\decompiled\vj_lift_sdk_os_threads.cpp ^
    src\decompiled\vj_lift_sdk_ppc_arch_debugger.cpp ^
    src\decompiled\vj_lift_sdk_syn_seq_axart.cpp ^
    src\decompiled\vj_lift_sdk_vi_video_out.cpp ^
    src\decompiled\vj_recomp_cam_gx_pad_sys.cpp ^
    src\decompiled\vj_recomp_combat_vfx_bosses.cpp ^
    src\decompiled\vj_recomp_core_sys_fibers.cpp ^
    src\gfx\vj_cel_aa_compositor.cpp ^
    src\gfx\vj_cel_outline_pass.cpp ^
    src\gfx\vj_color_lut_grading.cpp ^
    src\gfx\vj_comic_font_atlas.cpp ^
    src\gfx\vj_config.cpp ^
    src\gfx\vj_d3d11_host.cpp ^
    src\gfx\vj_d3d11_state_block_pool.cpp ^
    src\gfx\vj_display_hdr_tonemap.cpp ^
    src\gfx\vj_gfx_postprocess_pipeline.cpp ^
    src\gfx\vj_gfx_smoke.cpp ^
    src\gfx\vj_gx_efb_fog_state.cpp ^
    src\gfx\vj_gx_indirect_tex_pass.cpp ^
    src\gfx\vj_gx_pixel_fmt_transcoder.cpp ^
    src\gfx\vj_gx_render_coordinator.cpp ^
    src\gfx\vj_gx_tev_hlsl_gen.cpp ^
    src\gfx\vj_gx_vertex_fmt_cache.cpp ^
    src\gfx\vj_hd_assets_bridge.cpp ^
    src\gfx\vj_hd_tex_hasher.cpp ^
    src\gfx\vj_hd_texture_pack.cpp ^
    src\gfx\vj_host_d3d11_pass_library.cpp ^
    src\gfx\vj_host_gfx_frame_adapter.cpp ^
    /Fo:build\full\obj\
if errorlevel 1 exit /b 1

cl /nologo %AOT_FLAGS% /std:c++20 /O2 /EHsc /bigobj /utf-8 /W4 /MP ^
    /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /DVJ_HAS_GFX=1 /DVJ_HAS_L10N=1 /DVJ_HAS_RUNTIME=1 /DVJ_HAS_MCP=1 ^
    /Iinclude /Isrc /Isrc/decompiled /Isrc/gfx /Isrc/l10n /Isrc/mcp /Isrc/runtime /Isrc/launcher /Itests/vj ^
    /c ^
    src\gfx\vj_host_tev_shader_compiler.cpp ^
    src\gfx\vj_host_vulkan_pass_library.cpp ^
    src\gfx\vj_motion_blur_afterimage.cpp ^
    src\gfx\vj_present_latency_monitor.cpp ^
    src\gfx\vj_prod_dual_backend_orchestrator.cpp ^
    src\gfx\vj_prod_gx_fifo_hardware_pipeline.cpp ^
    src\gfx\vj_prod_widescreen_fx_compositor.cpp ^
    src\gfx\vj_screenshot_png_bmp_writer.cpp ^
    src\gfx\vj_shadow_projection_pass.cpp ^
    src\gfx\vj_swapchain_pacing.cpp ^
    src\gfx\vj_tev_shader_cache.cpp ^
    src\gfx\vj_upscale_sharpness_filter.cpp ^
    src\gfx\vj_vfx_film_overlay.cpp ^
    src\gfx\vj_vfx_screentone_pass.cpp ^
    src\gfx\vj_vulkan_host.cpp ^
    src\gfx\vj_vulkan_pipeline_cache_io.cpp ^
    src\gfx\vj_w7_live_gfx_parity_driver.cpp ^
    src\gfx\vj_widescreen_scissor_guard.cpp ^
    src\l10n\vj_comic_bubble_fitter.cpp ^
    src\l10n\vj_comic_callout_localizer.cpp ^
    src\l10n\vj_comic_typography_engine.cpp ^
    src\l10n\vj_credits_roll_localizer.cpp ^
    src\l10n\vj_dialogue_choice_menu_layout.cpp ^
    src\l10n\vj_dialogue_parser.cpp ^
    src\l10n\vj_gc_text_hook_sanitizer.cpp ^
    src\l10n\vj_host_l10n_render_adapter.cpp ^
    src\l10n\vj_l10n.cpp ^
    src\l10n\vj_l10n_atlas_batch_renderer.cpp ^
    src\l10n\vj_l10n_memory_text_scanner.cpp ^
    src\l10n\vj_l10n_pipeline.cpp ^
    src\l10n\vj_l10n_plural_gender_fmt.cpp ^
    src\l10n\vj_live_overlay_coordinator.cpp ^
    src\l10n\vj_locale_hot_reloader.cpp ^
    src\l10n\vj_overlay_tracker.cpp ^
    src\l10n\vj_prod_l10n_live_hud_router.cpp ^
    src\l10n\vj_ruby_furigana_stripper.cpp ^
    src\l10n\vj_subtitle_timeline_sync.cpp ^
    src\l10n\vj_w7_comic_gpu_text_compositor.cpp ^
    src\launcher\vj_cheat_and_unlock_panel.cpp ^
    src\launcher\vj_controller_remap_model.cpp ^
    src\launcher\vj_host_launcher_master_model.cpp ^
    src\launcher\vj_launcher_accessibility_panel.cpp ^
    src\launcher\vj_launcher_dpi_layout_solver.cpp ^
    src\launcher\vj_launcher_first_run_wizard.cpp ^
    src\launcher\vj_launcher_gfx_diag_panel.cpp ^
    src\launcher\vj_launcher_keyboard_hints.cpp ^
    src\launcher\vj_launcher_mod_preview_model.cpp ^
    src\launcher\vj_launcher_profile_manager.cpp ^
    src\launcher\vj_launcher_region_validator.cpp ^
    src\launcher\vj_launcher_save_slot_panel.cpp ^
    /Fo:build\full\obj\
if errorlevel 1 exit /b 1

cl /nologo %AOT_FLAGS% /std:c++20 /O2 /EHsc /bigobj /utf-8 /W4 /MP ^
    /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /DVJ_HAS_GFX=1 /DVJ_HAS_L10N=1 /DVJ_HAS_RUNTIME=1 /DVJ_HAS_MCP=1 ^
    /Iinclude /Isrc /Isrc/decompiled /Isrc/gfx /Isrc/l10n /Isrc/mcp /Isrc/runtime /Isrc/launcher /Itests/vj ^
    /c ^
    src\launcher\vj_launcher_static_gdi_painters.cpp ^
    src\launcher\vj_launcher_subpanels_bridge.cpp ^
    src\launcher\vj_launcher_window.cpp ^
    src\launcher\vj_prod_launcher_settings_bridge.cpp ^
    src\launcher\vj_w7_win32_launcher_shell.cpp ^
    src\mcp\vj_host_mcp_master_adapter.cpp ^
    src\mcp\vj_mcp_extended_dispatcher.cpp ^
    src\mcp\vj_mcp_gx_inspector.cpp ^
    src\mcp\vj_mcp_memory_watch.cpp ^
    src\mcp\vj_mcp_regression_runner_cli.cpp ^
    src\mcp\vj_mcp_script_runner.cpp ^
    src\mcp\vj_mcp_server.cpp ^
    src\mcp\vj_mcp_struct_inspector.cpp ^
    src\mcp\vj_mcp_unified_router.cpp ^
    src\mcp\vj_prod_mcp_live_session_supervisor.cpp ^
    src\runtime\ngc_config_path.cpp ^
    src\runtime\ngc_logger.cpp ^
    src\runtime\vj_aram_dma_engine.cpp ^
    src\runtime\vj_archive_probe.cpp ^
    src\runtime\vj_audio_ax.cpp ^
    src\runtime\vj_audio_latency_tuner.cpp ^
    src\runtime\vj_audio_pipeline.cpp ^
    src\runtime\vj_audio_resampler.cpp ^
    src\runtime\vj_audio_vfx_sync.cpp ^
    src\runtime\vj_ax_aux_reverb_dsp.cpp ^
    src\runtime\vj_ax_voice_envelope_lpf.cpp ^
    src\runtime\vj_bkr_sbb_stream_sequencer.cpp ^
    src\runtime\vj_card_memcard.cpp ^
    src\runtime\vj_card_multislot_broker.cpp ^
    src\runtime\vj_config_schema_migrator.cpp ^
    src\runtime\vj_crash_dump_handler.cpp ^
    src\runtime\vj_crash_minidump_sanitizer.cpp ^
    src\runtime\vj_crash_telemetry_reporter.cpp ^
    src\runtime\vj_dolphin_gx_state.cpp ^
    src\runtime\vj_dolphin_hle.cpp ^
    src\runtime\vj_dolphin_vi_exi_si.cpp ^
    src\runtime\vj_dsp_adpcm_decoder.cpp ^
    src\runtime\vj_dsp_voice_mixer.cpp ^
    src\runtime\vj_dvd_fst_vfs.cpp ^
    src\runtime\vj_dvd_stream_scheduler.cpp ^
    src\runtime\vj_eff_dat_resource_indexer.cpp ^
    src\runtime\vj_exi_rtc_sram_bus.cpp ^
    src\runtime\vj_gc_banner_bnr_parser.cpp ^
    src\runtime\vj_gc_texture.cpp ^
    src\runtime\vj_gx_cp_vertex_loader.cpp ^
    src\runtime\vj_gx_display_list_decoder.cpp ^
    src\runtime\vj_gx_fifo.cpp ^
    src\runtime\vj_gx_pe_zcomp_blender.cpp ^
    src\runtime\vj_gx_xf_lighting_mtx.cpp ^
    src\runtime\vj_h4m_audio_adpcm_stream.cpp ^
    src\runtime\vj_h4m_av_sync_clock.cpp ^
    /Fo:build\full\obj\
if errorlevel 1 exit /b 1

cl /nologo %AOT_FLAGS% /std:c++20 /O2 /EHsc /bigobj /utf-8 /W4 /MP ^
    /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /DVJ_HAS_GFX=1 /DVJ_HAS_L10N=1 /DVJ_HAS_RUNTIME=1 /DVJ_HAS_MCP=1 ^
    /Iinclude /Isrc /Isrc/decompiled /Isrc/gfx /Isrc/l10n /Isrc/mcp /Isrc/runtime /Isrc/launcher /Itests/vj ^
    /c ^
    src\runtime\vj_h4m_player.cpp ^
    src\runtime\vj_h4m_yuv_planar_decoder.cpp ^
    src\runtime\vj_hle_subsystem_bridge.cpp ^
    src\runtime\vj_host_audio_master_adapter.cpp ^
    src\runtime\vj_host_coordinator_adapter.cpp ^
    src\runtime\vj_host_h4m_fmv_adapter.cpp ^
    src\runtime\vj_host_hle_dispatch_adapter.cpp ^
    src\runtime\vj_host_input_ergonomics_adapter.cpp ^
    src\runtime\vj_host_lifecycle_supervisor.cpp ^
    src\runtime\vj_input_macro_combo_binder.cpp ^
    src\runtime\vj_input_mapper.cpp ^
    src\runtime\vj_iso_fst_mod_vfs.cpp ^
    src\runtime\vj_iso_gcm_disc_verifier.cpp ^
    src\runtime\vj_iso_reader.cpp ^
    src\runtime\vj_live_runtime_coordinator.cpp ^
    src\runtime\vj_lzs_rle_codecs.cpp ^
    src\runtime\vj_main.cpp ^
    src\runtime\vj_mcp_batch_stdio_harness.cpp ^
    src\runtime\vj_mcp_breakpoint_engine.cpp ^
    src\runtime\vj_mcp_frame_profiler_trace.cpp ^
    src\runtime\vj_mcp_gx_draw_capturer.cpp ^
    src\runtime\vj_mcp_l10n_live_debugger.cpp ^
    src\runtime\vj_mem_arena_mmu_guard.cpp ^
    src\runtime\vj_mod_loader.cpp ^
    src\runtime\vj_mod_rel_hotpatch_engine.cpp ^
    src\runtime\vj_os_cache_coherency.cpp ^
    src\runtime\vj_os_exception_context.cpp ^
    src\runtime\vj_os_stopwatch_rtc.cpp ^
    src\runtime\vj_os_thread_scheduler.cpp ^
    src\runtime\vj_perf_telemetry.cpp ^
    src\runtime\vj_ppc_alu_branch_interp.cpp ^
    src\runtime\vj_ppc_block_cache.cpp ^
    src\runtime\vj_ppc_disasm.cpp ^
    src\runtime\vj_ppc_exec_bridge.cpp ^
    src\runtime\vj_ppc_fp_fpu_ieee.cpp ^
    src\runtime\vj_ppc_ir_ssa_builder.cpp ^
    src\runtime\vj_ppc_ps_semantics.cpp ^
    src\runtime\vj_ppc_runtime.cpp ^
    src\runtime\vj_ppc_x64_emit_planner.cpp ^
    src\runtime\vj_prod_audio_vfx_wasapi_bridge.cpp ^
    src\runtime\vj_prod_h4m_cutscene_theater.cpp ^
    src\runtime\vj_prod_input_macro_pad_bridge.cpp ^
    src\runtime\vj_prod_master_integration_hub.cpp ^
    src\runtime\vj_prod_ppc_hle_dispatcher.cpp ^
    src\runtime\vj_prod_ppc_jit_block_pipeline.cpp ^
    src\runtime\vj_prod_runtime_boot_pipeline.cpp ^
    src\runtime\vj_prod_save_card_recovery_host.cpp ^
    src\runtime\vj_prod_telemetry_crash_guard.cpp ^
    src\runtime\vj_prod_vfs_mod_hotpatch_host.cpp ^
    src\runtime\vj_rel_module_loader.cpp ^
    /Fo:build\full\obj\
if errorlevel 1 exit /b 1

cl /nologo %AOT_FLAGS% /std:c++20 /O2 /EHsc /bigobj /utf-8 /W4 /MP ^
    /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /DVJ_HAS_GFX=1 /DVJ_HAS_L10N=1 /DVJ_HAS_RUNTIME=1 /DVJ_HAS_MCP=1 ^
    /Iinclude /Isrc /Isrc/decompiled /Isrc/gfx /Isrc/l10n /Isrc/mcp /Isrc/runtime /Isrc/launcher /Itests/vj ^
    /c ^
    src\runtime\vj_runtime_host.cpp ^
    src\runtime\vj_save_and_card_bridge.cpp ^
    src\runtime\vj_save_manager.cpp ^
    src\runtime\vj_savestate_delta_compress.cpp ^
    src\runtime\vj_savestate_verifier.cpp ^
    src\runtime\vj_si_pad_controller.cpp ^
    src\runtime\vj_synctrl_midi_synth.cpp ^
    src\runtime\vj_tas_and_capture_bridge.cpp ^
    src\runtime\vj_tas_movie_dtm_codec.cpp ^
    src\runtime\vj_tas_replay.cpp ^
    src\runtime\vj_tas_savestate_rewind_mgr.cpp ^
    src\runtime\vj_tpl_mip_atlas_unpacker.cpp ^
    src\runtime\vj_w7_runtime_live_wiring_hub.cpp ^
    src\runtime\vj_wasapi_output.cpp ^
    tests\test_template_smoke.cpp ^
    tests\vj\test_aram_dma_engine.cpp ^
    tests\vj\test_audio_ax_dsp.cpp ^
    tests\vj\test_audio_latency_tuner.cpp ^
    tests\vj\test_audio_pipeline.cpp ^
    tests\vj\test_audio_resampler.cpp ^
    tests\vj\test_audio_vfx_sync.cpp ^
    tests\vj\test_ax_aux_reverb_dsp.cpp ^
    tests\vj\test_ax_voice_envelope_lpf.cpp ^
    tests\vj\test_bkr_sbb_stream_sequencer.cpp ^
    tests\vj\test_camera_vs_fmv_mask.cpp ^
    tests\vj\test_card_memcard_persistence.cpp ^
    tests\vj\test_card_multislot_broker.cpp ^
    tests\vj\test_cel_aa_compositor.cpp ^
    tests\vj\test_cel_outline_pass.cpp ^
    tests\vj\test_cheat_and_unlock_panel.cpp ^
    tests\vj\test_color_lut_grading.cpp ^
    tests\vj\test_comic_bubble_fitter.cpp ^
    tests\vj\test_comic_callout_localizer.cpp ^
    tests\vj\test_comic_font_atlas.cpp ^
    tests\vj\test_comic_typography_engine.cpp ^
    tests\vj\test_config_schema_migrator.cpp ^
    tests\vj\test_containers_and_media.cpp ^
    tests\vj\test_controller_remap_model.cpp ^
    tests\vj\test_crash_dump_handler.cpp ^
    tests\vj\test_crash_minidump_sanitizer.cpp ^
    tests\vj\test_crash_telemetry_reporter.cpp ^
    tests\vj\test_credits_roll_localizer.cpp ^
    tests\vj\test_d3d11_state_block_pool.cpp ^
    tests\vj\test_d3d11_vfx_states.cpp ^
    tests\vj\test_decomp_abi_types.cpp ^
    tests\vj\test_decomp_ai_director_pacing.cpp ^
    tests\vj\test_decomp_anim_state_blender.cpp ^
    tests\vj\test_decomp_boss_ai_act1.cpp ^
    tests\vj\test_decomp_boss_ai_act2.cpp ^
    tests\vj\test_decomp_boss_frame_data_table.cpp ^
    /Fo:build\full\obj\
if errorlevel 1 exit /b 1

cl /nologo %AOT_FLAGS% /std:c++20 /O2 /EHsc /bigobj /utf-8 /W4 /MP ^
    /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /DVJ_HAS_GFX=1 /DVJ_HAS_L10N=1 /DVJ_HAS_RUNTIME=1 /DVJ_HAS_MCP=1 ^
    /Iinclude /Isrc /Isrc/decompiled /Isrc/gfx /Isrc/l10n /Isrc/mcp /Isrc/runtime /Isrc/launcher /Itests/vj ^
    /c ^
    tests\vj\test_decomp_camera_cinematics_mgr.cpp ^
    tests\vj\test_decomp_camera_director.cpp ^
    tests\vj\test_decomp_campaign_runner.cpp ^
    tests\vj\test_decomp_checkpoint_save_codec.cpp ^
    tests\vj\test_decomp_collision_solver.cpp ^
    tests\vj\test_decomp_combat_engine_full.cpp ^
    tests\vj\test_decomp_cutscene_director.cpp ^
    tests\vj\test_decomp_destructible_props_fsm.cpp ^
    tests\vj\test_decomp_dispatch_registry.cpp ^
    tests\vj\test_decomp_effect_particles.cpp ^
    tests\vj\test_decomp_enemy_dodge_ai.cpp ^
    tests\vj\test_decomp_entity_pool.cpp ^
    tests\vj\test_decomp_fst_stage_loader.cpp ^
    tests\vj\test_decomp_gameplay_coordinator.cpp ^
    tests\vj\test_decomp_gx_matrix_hooks.cpp ^
    tests\vj\test_decomp_hero_alastor_devil_fx.cpp ^
    tests\vj\test_decomp_hero_captain_blue_fx.cpp ^
    tests\vj\test_decomp_hero_silvia_replay_fx.cpp ^
    tests\vj\test_decomp_hero_variants.cpp ^
    tests\vj\test_decomp_hud_meter_model.cpp ^
    tests\vj\test_decomp_input_buffer_grace.cpp ^
    tests\vj\test_decomp_math_mtx.cpp ^
    tests\vj\test_decomp_player_combat_moves.cpp ^
    tests\vj\test_decomp_sdk_math_bridge.cpp ^
    tests\vj\test_decomp_shop_progression.cpp ^
    tests\vj\test_decomp_six_machine_shmup.cpp ^
    tests\vj\test_decomp_slot_bonus_gamble.cpp ^
    tests\vj\test_decomp_sound_trigger_router.cpp ^
    tests\vj\test_decomp_speedrun_split_tracker.cpp ^
    tests\vj\test_decomp_stage1_theater.cpp ^
    tests\vj\test_decomp_stage2_castle.cpp ^
    tests\vj\test_decomp_stage3_undersea.cpp ^
    tests\vj\test_decomp_stage4_escape.cpp ^
    tests\vj\test_decomp_stage5_thunder.cpp ^
    tests\vj\test_decomp_stage6_gauntlet.cpp ^
    tests\vj\test_decomp_stage7_finale.cpp ^
    tests\vj\test_decomp_stage_fsm.cpp ^
    tests\vj\test_decomp_stage_gimmicks.cpp ^
    tests\vj\test_decomp_sweet_mode_rules.cpp ^
    tests\vj\test_decomp_title_fsm.cpp ^
    tests\vj\test_decomp_unlocks_and_extras.cpp ^
    tests\vj\test_decomp_vfx_combat_sim.cpp ^
    tests\vj\test_decomp_vfx_economy.cpp ^
    tests\vj\test_decomp_vwatch_ability_tree.cpp ^
    tests\vj\test_dialogue_choice_menu_layout.cpp ^
    tests\vj\test_dialogue_pagination.cpp ^
    tests\vj\test_display_hdr_tonemap.cpp ^
    tests\vj\test_dolphin_gx_state.cpp ^
    tests\vj\test_dolphin_vi_exi_si.cpp ^
    tests\vj\test_dsp_adpcm_decoder.cpp ^
    /Fo:build\full\obj\
if errorlevel 1 exit /b 1

cl /nologo %AOT_FLAGS% /std:c++20 /O2 /EHsc /bigobj /utf-8 /W4 /MP ^
    /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /DVJ_HAS_GFX=1 /DVJ_HAS_L10N=1 /DVJ_HAS_RUNTIME=1 /DVJ_HAS_MCP=1 ^
    /Iinclude /Isrc /Isrc/decompiled /Isrc/gfx /Isrc/l10n /Isrc/mcp /Isrc/runtime /Isrc/launcher /Itests/vj ^
    /c ^
    tests\vj\test_dsp_voice_mixer.cpp ^
    tests\vj\test_dvd_fst_vfs.cpp ^
    tests\vj\test_dvd_stream_scheduler.cpp ^
    tests\vj\test_eff_dat_resource_indexer.cpp ^
    tests\vj\test_exi_rtc_sram_bus.cpp ^
    tests\vj\test_gc_banner_bnr_parser.cpp ^
    tests\vj\test_gc_text_hook_sanitizer.cpp ^
    tests\vj\test_gc_texture_decoders.cpp ^
    tests\vj\test_gfx_parity.cpp ^
    tests\vj\test_gfx_postprocess_pipeline.cpp ^
    tests\vj\test_gx_cp_vertex_loader.cpp ^
    tests\vj\test_gx_display_list_decoder.cpp ^
    tests\vj\test_gx_efb_fog_state.cpp ^
    tests\vj\test_gx_indirect_tex_pass.cpp ^
    tests\vj\test_gx_pe_zcomp_blender.cpp ^
    tests\vj\test_gx_pixel_fmt_transcoder.cpp ^
    tests\vj\test_gx_render_coordinator.cpp ^
    tests\vj\test_gx_tev_hlsl_gen.cpp ^
    tests\vj\test_gx_vertex_fmt_cache.cpp ^
    tests\vj\test_gx_widescreen_integration.cpp ^
    tests\vj\test_gx_xf_lighting_mtx.cpp ^
    tests\vj\test_h4m_audio_adpcm_stream.cpp ^
    tests\vj\test_h4m_av_sync_clock.cpp ^
    tests\vj\test_h4m_player_and_mask.cpp ^
    tests\vj\test_h4m_yuv_planar_decoder.cpp ^
    tests\vj\test_hd_assets_bridge.cpp ^
    tests\vj\test_hd_tex_hasher.cpp ^
    tests\vj\test_hd_texture_pack.cpp ^
    tests\vj\test_hle_abi_edge_matrix.cpp ^
    tests\vj\test_hle_card_and_threads.cpp ^
    tests\vj\test_hle_heap_and_fiber_stress.cpp ^
    tests\vj\test_hle_input_and_h4m_bridge.cpp ^
    tests\vj\test_hle_subsystem_bridge.cpp ^
    tests\vj\test_host_audio_master_adapter.cpp ^
    tests\vj\test_host_coordinator_adapter.cpp ^
    tests\vj\test_host_d3d11_pass_library.cpp ^
    tests\vj\test_host_gfx_frame_adapter.cpp ^
    tests\vj\test_host_h4m_fmv_adapter.cpp ^
    tests\vj\test_host_hle_dispatch_adapter.cpp ^
    tests\vj\test_host_input_ergonomics_adapter.cpp ^
    tests\vj\test_host_l10n_render_adapter.cpp ^
    tests\vj\test_host_launcher_master_model.cpp ^
    tests\vj\test_host_lifecycle_supervisor.cpp ^
    tests\vj\test_host_mcp_master_adapter.cpp ^
    tests\vj\test_host_tev_shader_compiler.cpp ^
    tests\vj\test_host_vulkan_pass_library.cpp ^
    tests\vj\test_input_macro_combo_binder.cpp ^
    tests\vj\test_input_mapper.cpp ^
    tests\vj\test_iso_fst_mod_vfs.cpp ^
    tests\vj\test_iso_gcm_disc_verifier.cpp ^
    /Fo:build\full\obj\
if errorlevel 1 exit /b 1

cl /nologo %AOT_FLAGS% /std:c++20 /O2 /EHsc /bigobj /utf-8 /W4 /MP ^
    /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /DVJ_HAS_GFX=1 /DVJ_HAS_L10N=1 /DVJ_HAS_RUNTIME=1 /DVJ_HAS_MCP=1 ^
    /Iinclude /Isrc /Isrc/decompiled /Isrc/gfx /Isrc/l10n /Isrc/mcp /Isrc/runtime /Isrc/launcher /Itests/vj ^
    /c ^
    tests\vj\test_l10n_atlas_batch_renderer.cpp ^
    tests\vj\test_l10n_kinsoku.cpp ^
    tests\vj\test_l10n_memory_text_scanner.cpp ^
    tests\vj\test_l10n_overlay_and_locales.cpp ^
    tests\vj\test_l10n_pipeline.cpp ^
    tests\vj\test_l10n_plural_gender_fmt.cpp ^
    tests\vj\test_launcher_accessibility_panel.cpp ^
    tests\vj\test_launcher_config.cpp ^
    tests\vj\test_launcher_dpi_layout_solver.cpp ^
    tests\vj\test_launcher_first_run_wizard.cpp ^
    tests\vj\test_launcher_gfx_diag_panel.cpp ^
    tests\vj\test_launcher_keyboard_hints.cpp ^
    tests\vj\test_launcher_mod_preview_model.cpp ^
    tests\vj\test_launcher_profile_manager.cpp ^
    tests\vj\test_launcher_region_validator.cpp ^
    tests\vj\test_launcher_save_slot_panel.cpp ^
    tests\vj\test_launcher_static_gdi_painters.cpp ^
    tests\vj\test_launcher_subpanels_bridge.cpp ^
    tests\vj\test_lift_game_boot_title_fsm.cpp ^
    tests\vj\test_lift_game_camera_widescreen.cpp ^
    tests\vj\test_lift_game_main_loop_fibers.cpp ^
    tests\vj\test_lift_game_pad_rumble_hooks.cpp ^
    tests\vj\test_lift_game_vfx_shader_hooks.cpp ^
    tests\vj\test_lift_master_catalog.cpp ^
    tests\vj\test_lift_sdk_ax_audio.cpp ^
    tests\vj\test_lift_sdk_ax_prof_synth_deep.cpp ^
    tests\vj\test_lift_sdk_card_advanced.cpp ^
    tests\vj\test_lift_sdk_card_subsystem.cpp ^
    tests\vj\test_lift_sdk_dsp_mix_reverb.cpp ^
    tests\vj\test_lift_sdk_dvd_extended.cpp ^
    tests\vj\test_lift_sdk_dvd_vfs.cpp ^
    tests\vj\test_lift_sdk_exi_si_pad.cpp ^
    tests\vj\test_lift_sdk_gx_core.cpp ^
    tests\vj\test_lift_sdk_gx_perf_pixel_stubs.cpp ^
    tests\vj\test_lift_sdk_gx_pipeline.cpp ^
    tests\vj\test_lift_sdk_hvqm4_proview.cpp ^
    tests\vj\test_lift_sdk_ieee_math_libc.cpp ^
    tests\vj\test_lift_sdk_mtx_vec_quat.cpp ^
    tests\vj\test_lift_sdk_os_boot_font_rtc.cpp ^
    tests\vj\test_lift_sdk_os_memory_cache.cpp ^
    tests\vj\test_lift_sdk_os_threads.cpp ^
    tests\vj\test_lift_sdk_ppc_arch_debugger.cpp ^
    tests\vj\test_lift_sdk_syn_seq_axart.cpp ^
    tests\vj\test_lift_sdk_vi_video_out.cpp ^
    tests\vj\test_live_overlay_coordinator.cpp ^
    tests\vj\test_live_runtime_coordinator.cpp ^
    tests\vj\test_locale_hot_reloader.cpp ^
    tests\vj\test_lzs_rle_codecs.cpp ^
    tests\vj\test_mcp_batch_stdio_harness.cpp ^
    tests\vj\test_mcp_breakpoint_engine.cpp ^
    /Fo:build\full\obj\
if errorlevel 1 exit /b 1

cl /nologo %AOT_FLAGS% /std:c++20 /O2 /EHsc /bigobj /utf-8 /W4 /MP ^
    /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /DVJ_HAS_GFX=1 /DVJ_HAS_L10N=1 /DVJ_HAS_RUNTIME=1 /DVJ_HAS_MCP=1 ^
    /Iinclude /Isrc /Isrc/decompiled /Isrc/gfx /Isrc/l10n /Isrc/mcp /Isrc/runtime /Isrc/launcher /Itests/vj ^
    /c ^
    tests\vj\test_mcp_extended_dispatcher.cpp ^
    tests\vj\test_mcp_frame_profiler_trace.cpp ^
    tests\vj\test_mcp_gx_draw_capturer.cpp ^
    tests\vj\test_mcp_gx_inspector.cpp ^
    tests\vj\test_mcp_l10n_live_debugger.cpp ^
    tests\vj\test_mcp_memory_watch.cpp ^
    tests\vj\test_mcp_regression_runner_cli.cpp ^
    tests\vj\test_mcp_script_runner.cpp ^
    tests\vj\test_mcp_struct_inspector.cpp ^
    tests\vj\test_mcp_unified_router.cpp ^
    tests\vj\test_mem_arena_mmu_guard.cpp ^
    tests\vj\test_mod_loader.cpp ^
    tests\vj\test_mod_rel_hotpatch_engine.cpp ^
    tests\vj\test_motion_blur_afterimage.cpp ^
    tests\vj\test_os_cache_coherency.cpp ^
    tests\vj\test_os_exception_context.cpp ^
    tests\vj\test_os_stopwatch_rtc.cpp ^
    tests\vj\test_os_thread_scheduler.cpp ^
    tests\vj\test_perf_telemetry.cpp ^
    tests\vj\test_ppc_alu_branch_interp.cpp ^
    tests\vj\test_ppc_block_cache.cpp ^
    tests\vj\test_ppc_disasm.cpp ^
    tests\vj\test_ppc_exec_bridge.cpp ^
    tests\vj\test_ppc_fp_fpu_ieee.cpp ^
    tests\vj\test_ppc_ir_ssa_builder.cpp ^
    tests\vj\test_ppc_paired_singles.cpp ^
    tests\vj\test_ppc_ps_semantics.cpp ^
    tests\vj\test_ppc_x64_emit_planner.cpp ^
    tests\vj\test_present_latency_monitor.cpp ^
    tests\vj\test_prod_audio_vfx_wasapi_bridge.cpp ^
    tests\vj\test_prod_dual_backend_orchestrator.cpp ^
    tests\vj\test_prod_gx_fifo_hardware_pipeline.cpp ^
    tests\vj\test_prod_h4m_cutscene_theater.cpp ^
    tests\vj\test_prod_input_macro_pad_bridge.cpp ^
    tests\vj\test_prod_l10n_live_hud_router.cpp ^
    tests\vj\test_prod_launcher_settings_bridge.cpp ^
    tests\vj\test_prod_master_integration_hub.cpp ^
    tests\vj\test_prod_mcp_live_session_supervisor.cpp ^
    tests\vj\test_prod_ppc_hle_dispatcher.cpp ^
    tests\vj\test_prod_ppc_jit_block_pipeline.cpp ^
    tests\vj\test_prod_runtime_boot_pipeline.cpp ^
    tests\vj\test_prod_save_card_recovery_host.cpp ^
    tests\vj\test_prod_telemetry_crash_guard.cpp ^
    tests\vj\test_prod_vfs_mod_hotpatch_host.cpp ^
    tests\vj\test_prod_widescreen_fx_compositor.cpp ^
    tests\vj\test_recomp_cam_gx_pad_sys.cpp ^
    tests\vj\test_recomp_combat_vfx_bosses.cpp ^
    tests\vj\test_recomp_core_sys_fibers.cpp ^
    tests\vj\test_region_compat.cpp ^
    tests\vj\test_rel_module_loader.cpp ^
    /Fo:build\full\obj\
if errorlevel 1 exit /b 1

cl /nologo %AOT_FLAGS% /std:c++20 /O2 /EHsc /bigobj /utf-8 /W4 /MP ^
    /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /DVJ_HAS_GFX=1 /DVJ_HAS_L10N=1 /DVJ_HAS_RUNTIME=1 /DVJ_HAS_MCP=1 ^
    /Iinclude /Isrc /Isrc/decompiled /Isrc/gfx /Isrc/l10n /Isrc/mcp /Isrc/runtime /Isrc/launcher /Itests/vj ^
    /c ^
    tests\vj\test_ruby_furigana_stripper.cpp ^
    tests\vj\test_runtime_host_coordinator_wiring.cpp ^
    tests\vj\test_runtime_phase3_integration.cpp ^
    tests\vj\test_save_and_card_bridge.cpp ^
    tests\vj\test_save_manager.cpp ^
    tests\vj\test_savestate_delta_compress.cpp ^
    tests\vj\test_savestate_verifier.cpp ^
    tests\vj\test_screenshot_png_bmp_writer.cpp ^
    tests\vj\test_shadow_projection_pass.cpp ^
    tests\vj\test_si_pad_controller.cpp ^
    tests\vj\test_subtitle_timeline_sync.cpp ^
    tests\vj\test_swapchain_pacing.cpp ^
    tests\vj\test_synctrl_midi_synth.cpp ^
    tests\vj\test_tas_and_capture_bridge.cpp ^
    tests\vj\test_tas_movie_dtm_codec.cpp ^
    tests\vj\test_tas_replay.cpp ^
    tests\vj\test_tas_savestate_rewind_mgr.cpp ^
    tests\vj\test_tev_shader_cache.cpp ^
    tests\vj\test_tpl_mip_atlas_unpacker.cpp ^
    tests\vj\test_upscale_sharpness_filter.cpp ^
    tests\vj\test_vfx_film_overlay.cpp ^
    tests\vj\test_vfx_screentone_pass.cpp ^
    tests\vj\test_vj_main.cpp ^
    tests\vj\test_vulkan_pipeline_cache_io.cpp ^
    tests\vj\test_w7_comic_gpu_text_compositor.cpp ^
    tests\vj\test_w7_live_gfx_parity_driver.cpp ^
    tests\vj\test_w7_runtime_live_wiring_hub.cpp ^
    tests\vj\test_w7_win32_launcher_shell.cpp ^
    tests\vj\test_wasapi_output.cpp ^
    tests\vj\test_wave2_full_pipeline_e2e.cpp ^
    tests\vj\test_wave3_full_coordinators_e2e.cpp ^
    tests\vj\test_wave4_step1_runtime_mcp_e2e.cpp ^
    tests\vj\test_wave4_step2_gameplay_gfx_e2e.cpp ^
    tests\vj\test_wave5_heavy_gfx_l10n_e2e.cpp ^
    tests\vj\test_wave5_heavy_sdk_lift_e2e.cpp ^
    tests\vj\test_wave6_heavy_campaign_end_to_end.cpp ^
    tests\vj\test_wave6_heavy_gfx_vfx_parity_e2e.cpp ^
    tests\vj\test_wave6_heavy_runtime_host_e2e.cpp ^
    tests\vj\test_widescreen_scissor_guard.cpp ^
    /Fo:build\full\obj\
if errorlevel 1 exit /b 1

if exist build\full\obj\vj_all.rsp del /q build\full\obj\vj_all.rsp
for %%O in (build\full\obj\ngc_logger.obj build\full\obj\vj_comic_bubble_fitter.obj build\full\obj\vj_comic_callout_localizer.obj build\full\obj\vj_comic_typography_engine.obj build\full\obj\vj_credits_roll_localizer.obj build\full\obj\vj_dialogue_choice_menu_layout.obj build\full\obj\vj_dialogue_parser.obj build\full\obj\vj_gc_text_hook_sanitizer.obj build\full\obj\vj_host_l10n_render_adapter.obj build\full\obj\vj_l10n.obj build\full\obj\vj_l10n_atlas_batch_renderer.obj build\full\obj\vj_l10n_memory_text_scanner.obj build\full\obj\vj_l10n_pipeline.obj build\full\obj\vj_l10n_plural_gender_fmt.obj build\full\obj\vj_live_overlay_coordinator.obj build\full\obj\vj_locale_hot_reloader.obj build\full\obj\vj_overlay_tracker.obj build\full\obj\vj_prod_l10n_live_hud_router.obj build\full\obj\vj_ruby_furigana_stripper.obj build\full\obj\vj_subtitle_timeline_sync.obj build\full\obj\vj_w7_comic_gpu_text_compositor.obj build\full\obj\vj_cheat_and_unlock_panel.obj build\full\obj\vj_controller_remap_model.obj build\full\obj\vj_host_launcher_master_model.obj build\full\obj\vj_launcher_accessibility_panel.obj) do @echo %%O>>build\full\obj\vj_all.rsp
for %%O in (build\full\obj\vj_launcher_dpi_layout_solver.obj build\full\obj\vj_launcher_first_run_wizard.obj build\full\obj\vj_launcher_gfx_diag_panel.obj build\full\obj\vj_launcher_keyboard_hints.obj build\full\obj\vj_launcher_mod_preview_model.obj build\full\obj\vj_launcher_profile_manager.obj build\full\obj\vj_launcher_region_validator.obj build\full\obj\vj_launcher_save_slot_panel.obj build\full\obj\vj_launcher_static_gdi_painters.obj build\full\obj\vj_launcher_subpanels_bridge.obj build\full\obj\vj_launcher_window.obj build\full\obj\vj_prod_launcher_settings_bridge.obj build\full\obj\vj_w7_win32_launcher_shell.obj build\full\obj\vj_host_mcp_master_adapter.obj build\full\obj\vj_mcp_extended_dispatcher.obj build\full\obj\vj_mcp_gx_inspector.obj build\full\obj\vj_mcp_memory_watch.obj build\full\obj\vj_mcp_regression_runner_cli.obj build\full\obj\vj_mcp_script_runner.obj build\full\obj\vj_mcp_server.obj build\full\obj\vj_mcp_struct_inspector.obj build\full\obj\vj_mcp_unified_router.obj build\full\obj\vj_prod_mcp_live_session_supervisor.obj build\full\obj\vj_decomp_abi_types.obj build\full\obj\vj_decomp_ai_director_pacing.obj) do @echo %%O>>build\full\obj\vj_all.rsp
for %%O in (build\full\obj\vj_decomp_anim_state_blender.obj build\full\obj\vj_decomp_boss_ai_act1.obj build\full\obj\vj_decomp_boss_ai_act2.obj build\full\obj\vj_decomp_boss_frame_data_table.obj build\full\obj\vj_decomp_camera_cinematics_mgr.obj build\full\obj\vj_decomp_camera_director.obj build\full\obj\vj_decomp_campaign_runner.obj build\full\obj\vj_decomp_checkpoint_save_codec.obj build\full\obj\vj_decomp_collision_solver.obj build\full\obj\vj_decomp_combat_engine_full.obj build\full\obj\vj_decomp_cutscene_director.obj build\full\obj\vj_decomp_destructible_props_fsm.obj build\full\obj\vj_decomp_dispatch_registry.obj build\full\obj\vj_decomp_effect_particles.obj build\full\obj\vj_decomp_enemy_dodge_ai.obj build\full\obj\vj_decomp_entity_pool.obj build\full\obj\vj_decomp_fst_stage_loader.obj build\full\obj\vj_decomp_gameplay_coordinator.obj build\full\obj\vj_decomp_gx_matrix_hooks.obj build\full\obj\vj_decomp_hero_alastor_devil_fx.obj build\full\obj\vj_decomp_hero_captain_blue_fx.obj build\full\obj\vj_decomp_hero_silvia_replay_fx.obj build\full\obj\vj_decomp_hero_variants.obj build\full\obj\vj_decomp_hud_meter_model.obj build\full\obj\vj_decomp_input_buffer_grace.obj) do @echo %%O>>build\full\obj\vj_all.rsp
for %%O in (build\full\obj\vj_decomp_math_mtx.obj build\full\obj\vj_decomp_player_combat_moves.obj build\full\obj\vj_decomp_sdk_math_bridge.obj build\full\obj\vj_decomp_shop_progression.obj build\full\obj\vj_decomp_six_machine_shmup.obj build\full\obj\vj_decomp_slot_bonus_gamble.obj build\full\obj\vj_decomp_sound_trigger_router.obj build\full\obj\vj_decomp_speedrun_split_tracker.obj build\full\obj\vj_decomp_stage1_theater.obj build\full\obj\vj_decomp_stage2_castle.obj build\full\obj\vj_decomp_stage3_undersea.obj build\full\obj\vj_decomp_stage4_escape.obj build\full\obj\vj_decomp_stage5_thunder.obj build\full\obj\vj_decomp_stage6_gauntlet.obj build\full\obj\vj_decomp_stage7_finale.obj build\full\obj\vj_decomp_stage_fsm.obj build\full\obj\vj_decomp_stage_gimmicks.obj build\full\obj\vj_decomp_sweet_mode_rules.obj build\full\obj\vj_decomp_title_fsm.obj build\full\obj\vj_decomp_unlocks_and_extras.obj build\full\obj\vj_decomp_vfx_combat_sim.obj build\full\obj\vj_decomp_vfx_economy.obj build\full\obj\vj_decomp_vwatch_ability_tree.obj build\full\obj\vj_lift_game_boot_title_fsm.obj build\full\obj\vj_lift_game_camera_widescreen.obj) do @echo %%O>>build\full\obj\vj_all.rsp
for %%O in (build\full\obj\vj_lift_game_main_loop_fibers.obj build\full\obj\vj_lift_game_pad_rumble_hooks.obj build\full\obj\vj_lift_game_vfx_shader_hooks.obj build\full\obj\vj_lift_master_catalog.obj build\full\obj\vj_lift_sdk_ax_audio.obj build\full\obj\vj_lift_sdk_ax_prof_synth_deep.obj build\full\obj\vj_lift_sdk_card_advanced.obj build\full\obj\vj_lift_sdk_card_subsystem.obj build\full\obj\vj_lift_sdk_dsp_mix_reverb.obj build\full\obj\vj_lift_sdk_dvd_extended.obj build\full\obj\vj_lift_sdk_dvd_vfs.obj build\full\obj\vj_lift_sdk_exi_si_pad.obj build\full\obj\vj_lift_sdk_gx_core.obj build\full\obj\vj_lift_sdk_gx_perf_pixel_stubs.obj build\full\obj\vj_lift_sdk_gx_pipeline.obj build\full\obj\vj_lift_sdk_hvqm4_proview.obj build\full\obj\vj_lift_sdk_ieee_math_libc.obj build\full\obj\vj_lift_sdk_mtx_vec_quat.obj build\full\obj\vj_lift_sdk_os_boot_font_rtc.obj build\full\obj\vj_lift_sdk_os_memory_cache.obj build\full\obj\vj_lift_sdk_os_threads.obj build\full\obj\vj_lift_sdk_ppc_arch_debugger.obj build\full\obj\vj_lift_sdk_syn_seq_axart.obj build\full\obj\vj_lift_sdk_vi_video_out.obj build\full\obj\vj_recomp_cam_gx_pad_sys.obj) do @echo %%O>>build\full\obj\vj_all.rsp
for %%O in (build\full\obj\vj_recomp_combat_vfx_bosses.obj build\full\obj\vj_recomp_core_sys_fibers.obj build\full\obj\vj_cel_aa_compositor.obj build\full\obj\vj_cel_outline_pass.obj build\full\obj\vj_color_lut_grading.obj build\full\obj\vj_comic_font_atlas.obj build\full\obj\vj_config.obj build\full\obj\vj_d3d11_host.obj build\full\obj\vj_d3d11_state_block_pool.obj build\full\obj\vj_display_hdr_tonemap.obj build\full\obj\vj_gfx_postprocess_pipeline.obj build\full\obj\vj_gx_efb_fog_state.obj build\full\obj\vj_gx_indirect_tex_pass.obj build\full\obj\vj_gx_pixel_fmt_transcoder.obj build\full\obj\vj_gx_render_coordinator.obj build\full\obj\vj_gx_tev_hlsl_gen.obj build\full\obj\vj_gx_vertex_fmt_cache.obj build\full\obj\vj_hd_assets_bridge.obj build\full\obj\vj_hd_tex_hasher.obj build\full\obj\vj_hd_texture_pack.obj build\full\obj\vj_host_d3d11_pass_library.obj build\full\obj\vj_host_gfx_frame_adapter.obj build\full\obj\vj_host_tev_shader_compiler.obj build\full\obj\vj_host_vulkan_pass_library.obj build\full\obj\vj_motion_blur_afterimage.obj) do @echo %%O>>build\full\obj\vj_all.rsp
for %%O in (build\full\obj\vj_present_latency_monitor.obj build\full\obj\vj_prod_dual_backend_orchestrator.obj build\full\obj\vj_prod_gx_fifo_hardware_pipeline.obj build\full\obj\vj_prod_widescreen_fx_compositor.obj build\full\obj\vj_screenshot_png_bmp_writer.obj build\full\obj\vj_shadow_projection_pass.obj build\full\obj\vj_swapchain_pacing.obj build\full\obj\vj_tev_shader_cache.obj build\full\obj\vj_upscale_sharpness_filter.obj build\full\obj\vj_vfx_film_overlay.obj build\full\obj\vj_vfx_screentone_pass.obj build\full\obj\vj_vulkan_host.obj build\full\obj\vj_vulkan_pipeline_cache_io.obj build\full\obj\vj_w7_live_gfx_parity_driver.obj build\full\obj\vj_widescreen_scissor_guard.obj build\full\obj\vj_aram_dma_engine.obj build\full\obj\vj_archive_probe.obj build\full\obj\vj_audio_ax.obj build\full\obj\vj_audio_latency_tuner.obj build\full\obj\vj_audio_pipeline.obj build\full\obj\vj_audio_resampler.obj build\full\obj\vj_audio_vfx_sync.obj build\full\obj\vj_ax_aux_reverb_dsp.obj build\full\obj\vj_ax_voice_envelope_lpf.obj build\full\obj\vj_bkr_sbb_stream_sequencer.obj) do @echo %%O>>build\full\obj\vj_all.rsp
for %%O in (build\full\obj\vj_card_memcard.obj build\full\obj\vj_card_multislot_broker.obj build\full\obj\vj_config_schema_migrator.obj build\full\obj\vj_crash_dump_handler.obj build\full\obj\vj_crash_minidump_sanitizer.obj build\full\obj\vj_crash_telemetry_reporter.obj build\full\obj\vj_dolphin_gx_state.obj build\full\obj\vj_dolphin_hle.obj build\full\obj\vj_dolphin_vi_exi_si.obj build\full\obj\vj_dsp_adpcm_decoder.obj build\full\obj\vj_dsp_voice_mixer.obj build\full\obj\vj_dvd_fst_vfs.obj build\full\obj\vj_dvd_stream_scheduler.obj build\full\obj\vj_eff_dat_resource_indexer.obj build\full\obj\vj_exi_rtc_sram_bus.obj build\full\obj\vj_gc_banner_bnr_parser.obj build\full\obj\vj_gc_texture.obj build\full\obj\vj_gx_cp_vertex_loader.obj build\full\obj\vj_gx_display_list_decoder.obj build\full\obj\vj_gx_fifo.obj build\full\obj\vj_gx_pe_zcomp_blender.obj build\full\obj\vj_gx_xf_lighting_mtx.obj build\full\obj\vj_h4m_audio_adpcm_stream.obj build\full\obj\vj_h4m_av_sync_clock.obj build\full\obj\vj_h4m_player.obj) do @echo %%O>>build\full\obj\vj_all.rsp
for %%O in (build\full\obj\vj_h4m_yuv_planar_decoder.obj build\full\obj\vj_hle_subsystem_bridge.obj build\full\obj\vj_host_audio_master_adapter.obj build\full\obj\vj_host_coordinator_adapter.obj build\full\obj\vj_host_h4m_fmv_adapter.obj build\full\obj\vj_host_hle_dispatch_adapter.obj build\full\obj\vj_host_input_ergonomics_adapter.obj build\full\obj\vj_host_lifecycle_supervisor.obj build\full\obj\vj_input_macro_combo_binder.obj build\full\obj\vj_input_mapper.obj build\full\obj\vj_iso_fst_mod_vfs.obj build\full\obj\vj_iso_gcm_disc_verifier.obj build\full\obj\vj_iso_reader.obj build\full\obj\vj_live_runtime_coordinator.obj build\full\obj\vj_lzs_rle_codecs.obj build\full\obj\vj_mcp_batch_stdio_harness.obj build\full\obj\vj_mcp_breakpoint_engine.obj build\full\obj\vj_mcp_frame_profiler_trace.obj build\full\obj\vj_mcp_gx_draw_capturer.obj build\full\obj\vj_mcp_l10n_live_debugger.obj build\full\obj\vj_mem_arena_mmu_guard.obj build\full\obj\vj_mod_loader.obj build\full\obj\vj_mod_rel_hotpatch_engine.obj build\full\obj\vj_os_cache_coherency.obj build\full\obj\vj_os_exception_context.obj) do @echo %%O>>build\full\obj\vj_all.rsp
for %%O in (build\full\obj\vj_os_stopwatch_rtc.obj build\full\obj\vj_os_thread_scheduler.obj build\full\obj\vj_perf_telemetry.obj build\full\obj\vj_ppc_alu_branch_interp.obj build\full\obj\vj_ppc_block_cache.obj build\full\obj\vj_ppc_disasm.obj build\full\obj\vj_ppc_exec_bridge.obj build\full\obj\vj_ppc_fp_fpu_ieee.obj build\full\obj\vj_ppc_ir_ssa_builder.obj build\full\obj\vj_ppc_ps_semantics.obj build\full\obj\vj_ppc_runtime.obj build\full\obj\vj_ppc_x64_emit_planner.obj build\full\obj\vj_prod_audio_vfx_wasapi_bridge.obj build\full\obj\vj_prod_h4m_cutscene_theater.obj build\full\obj\vj_prod_input_macro_pad_bridge.obj build\full\obj\vj_prod_master_integration_hub.obj build\full\obj\vj_prod_ppc_hle_dispatcher.obj build\full\obj\vj_prod_ppc_jit_block_pipeline.obj build\full\obj\vj_prod_runtime_boot_pipeline.obj build\full\obj\vj_prod_save_card_recovery_host.obj build\full\obj\vj_prod_telemetry_crash_guard.obj build\full\obj\vj_prod_vfs_mod_hotpatch_host.obj build\full\obj\vj_rel_module_loader.obj build\full\obj\vj_runtime_host.obj build\full\obj\vj_save_and_card_bridge.obj) do @echo %%O>>build\full\obj\vj_all.rsp
for %%O in (build\full\obj\vj_save_manager.obj build\full\obj\vj_savestate_delta_compress.obj build\full\obj\vj_savestate_verifier.obj build\full\obj\vj_si_pad_controller.obj build\full\obj\vj_synctrl_midi_synth.obj build\full\obj\vj_tas_and_capture_bridge.obj build\full\obj\vj_tas_movie_dtm_codec.obj build\full\obj\vj_tas_replay.obj build\full\obj\vj_tas_savestate_rewind_mgr.obj build\full\obj\vj_tpl_mip_atlas_unpacker.obj build\full\obj\vj_w7_runtime_live_wiring_hub.obj build\full\obj\vj_wasapi_output.obj build\full\obj\vj_v3_film_grain_widescreen.obj build\full\obj\vj_v3_live_combat_l10n_bridge.obj build\full\obj\vj_v3_playability_input_audio_guard.obj build\full\obj\vj_v6_active_vfx_compositor.obj build\full\obj\vj_v6_desktop_input_profiles.obj build\full\obj\vj_v6_fiber_dvd_watchdog.obj build\full\obj\vj_v6_live_host_bridge.obj build\full\obj\vj_v6_toon_ramp_parity_verifier.obj build\full\obj\vj_v6_widescreen_camera_guard.obj) do @echo %%O>>build\full\obj\vj_all.rsp
for %%O in (build\full\obj\vj_recomp_v7_ax_dvd_stream.obj build\full\obj\vj_recomp_v7_gx_mtx_lighting.obj build\full\obj\vj_recomp_v7_stage_vfx_cam.obj build\full\obj\vj_v7_dual_backend_render_pack.obj build\full\obj\vj_v7_frame_pacer_sync.obj build\full\obj\vj_v7_live_runtime_wiring_pack.obj build\full\obj\vj_v7_live_subtitle_engine.obj build\full\obj\vj_v7_quick_savestate_mgr.obj) do @echo %%O>>build\full\obj\vj_all.rsp
for %%O in (build\full\obj\vj_recomp_v8_boss_enemy_ai.obj build\full\obj\vj_recomp_v8_pad_card_exi.obj build\full\obj\vj_recomp_v8_player_vwatch_fsm.obj build\full\obj\vj_v8_audio_ring_resiliency.obj build\full\obj\vj_v8_comic_bubble_atlas.obj build\full\obj\vj_v8_launcher_settings_model.obj build\full\obj\vj_v8_region_iso_adapter.obj build\full\obj\vj_v8_shader_uniform_bridge.obj) do @echo %%O>>build\full\obj\vj_all.rsp
for %%O in (build\full\obj\vj_recomp_v9_master_dispatch.obj build\full\obj\vj_v9_desktop_playability_controller.obj build\full\obj\vj_v9_final_render_facade.obj build\full\obj\vj_v9_pause_quick_menu.obj build\full\obj\vj_v9_soak_telemetry_recorder.obj build\full\obj\vj_v10_host_cli_binder.obj) do @echo %%O>>build\full\obj\vj_all.rsp
echo build\full\obj\ngc_config_path.obj>>build\full\obj\vj_all.rsp
for %%O in (build\full\obj\vj_recomp_v11_hot_gx_vtx_batch.obj build\full\obj\vj_recomp_v11_hot_hvqm4_yuv.obj build\full\obj\vj_recomp_v11_hot_mem_lzs.obj build\full\obj\vj_recomp_v11_hot_mtx_vec_quat.obj build\full\obj\vj_v11_vulkan_sync_guard.obj build\full\obj\vj_v11_inplace_mes_tex_replacer.obj build\full\obj\vj_v11_h4m_av_pacer.obj build\full\obj\vj_v11_hotspot_profiler.obj build\full\obj\vj_v12_vwatch_vfx_guard.obj build\full\obj\vj_v12_desktop_hud_hotkeys.obj build\full\obj\vj_v13_vulkan_host_wiring.obj build\full\obj\vj_v13_cleanroom_savestate_base.obj build\full\obj\vj_v13_cleanroom_launcher_settings.obj build\full\obj\vj_v14_vulkan_runtime_integrator.obj) do @echo %%O>>build\full\obj\vj_all.rsp
for %%O in (vj_v15_aot_dispatch_runtime vj_v15_sdk_native_math_mem vj_v15_pc_hotspot_profiler) do @echo build\full\obj\%%O.obj>>build\full\obj\vj_all.rsp
lib /nologo /OUT:build\full\obj\vj_all.lib @build\full\obj\vj_all.rsp || exit /b 1
set "WIN_LIBS=d3d11.lib dxgi.lib d3dcompiler.lib user32.lib gdi32.lib winmm.lib comdlg32.lib shell32.lib %AOT_LINK%"

link /nologo /OUT:build\full\Release\ngc_template_smoke.exe build\full\obj\test_template_smoke.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\vj_gfx_smoke.exe build\full\obj\vj_gfx_smoke.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\vj_port.exe build\full\obj\vj_main.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_aram_dma_engine.exe build\full\obj\test_aram_dma_engine.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_audio_ax_dsp.exe build\full\obj\test_audio_ax_dsp.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_audio_latency_tuner.exe build\full\obj\test_audio_latency_tuner.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_audio_pipeline.exe build\full\obj\test_audio_pipeline.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_audio_resampler.exe build\full\obj\test_audio_resampler.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_audio_vfx_sync.exe build\full\obj\test_audio_vfx_sync.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_ax_aux_reverb_dsp.exe build\full\obj\test_ax_aux_reverb_dsp.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_ax_voice_envelope_lpf.exe build\full\obj\test_ax_voice_envelope_lpf.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_bkr_sbb_stream_sequencer.exe build\full\obj\test_bkr_sbb_stream_sequencer.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_camera_vs_fmv_mask.exe build\full\obj\test_camera_vs_fmv_mask.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_card_memcard_persistence.exe build\full\obj\test_card_memcard_persistence.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_card_multislot_broker.exe build\full\obj\test_card_multislot_broker.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_cel_aa_compositor.exe build\full\obj\test_cel_aa_compositor.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_cel_outline_pass.exe build\full\obj\test_cel_outline_pass.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_cheat_and_unlock_panel.exe build\full\obj\test_cheat_and_unlock_panel.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_color_lut_grading.exe build\full\obj\test_color_lut_grading.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_comic_bubble_fitter.exe build\full\obj\test_comic_bubble_fitter.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_comic_callout_localizer.exe build\full\obj\test_comic_callout_localizer.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_comic_font_atlas.exe build\full\obj\test_comic_font_atlas.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_comic_typography_engine.exe build\full\obj\test_comic_typography_engine.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_config_schema_migrator.exe build\full\obj\test_config_schema_migrator.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_containers_and_media.exe build\full\obj\test_containers_and_media.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_controller_remap_model.exe build\full\obj\test_controller_remap_model.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_crash_dump_handler.exe build\full\obj\test_crash_dump_handler.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_crash_minidump_sanitizer.exe build\full\obj\test_crash_minidump_sanitizer.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_crash_telemetry_reporter.exe build\full\obj\test_crash_telemetry_reporter.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_credits_roll_localizer.exe build\full\obj\test_credits_roll_localizer.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_d3d11_state_block_pool.exe build\full\obj\test_d3d11_state_block_pool.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_d3d11_vfx_states.exe build\full\obj\test_d3d11_vfx_states.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_abi_types.exe build\full\obj\test_decomp_abi_types.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_ai_director_pacing.exe build\full\obj\test_decomp_ai_director_pacing.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_anim_state_blender.exe build\full\obj\test_decomp_anim_state_blender.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_boss_ai_act1.exe build\full\obj\test_decomp_boss_ai_act1.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_boss_ai_act2.exe build\full\obj\test_decomp_boss_ai_act2.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_boss_frame_data_table.exe build\full\obj\test_decomp_boss_frame_data_table.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_camera_cinematics_mgr.exe build\full\obj\test_decomp_camera_cinematics_mgr.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_camera_director.exe build\full\obj\test_decomp_camera_director.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_campaign_runner.exe build\full\obj\test_decomp_campaign_runner.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_checkpoint_save_codec.exe build\full\obj\test_decomp_checkpoint_save_codec.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_collision_solver.exe build\full\obj\test_decomp_collision_solver.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_combat_engine_full.exe build\full\obj\test_decomp_combat_engine_full.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_cutscene_director.exe build\full\obj\test_decomp_cutscene_director.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_destructible_props_fsm.exe build\full\obj\test_decomp_destructible_props_fsm.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_dispatch_registry.exe build\full\obj\test_decomp_dispatch_registry.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_effect_particles.exe build\full\obj\test_decomp_effect_particles.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_enemy_dodge_ai.exe build\full\obj\test_decomp_enemy_dodge_ai.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_entity_pool.exe build\full\obj\test_decomp_entity_pool.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_fst_stage_loader.exe build\full\obj\test_decomp_fst_stage_loader.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_gameplay_coordinator.exe build\full\obj\test_decomp_gameplay_coordinator.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_gx_matrix_hooks.exe build\full\obj\test_decomp_gx_matrix_hooks.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_hero_alastor_devil_fx.exe build\full\obj\test_decomp_hero_alastor_devil_fx.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_hero_captain_blue_fx.exe build\full\obj\test_decomp_hero_captain_blue_fx.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_hero_silvia_replay_fx.exe build\full\obj\test_decomp_hero_silvia_replay_fx.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_hero_variants.exe build\full\obj\test_decomp_hero_variants.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_hud_meter_model.exe build\full\obj\test_decomp_hud_meter_model.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_input_buffer_grace.exe build\full\obj\test_decomp_input_buffer_grace.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_math_mtx.exe build\full\obj\test_decomp_math_mtx.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_player_combat_moves.exe build\full\obj\test_decomp_player_combat_moves.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_sdk_math_bridge.exe build\full\obj\test_decomp_sdk_math_bridge.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_shop_progression.exe build\full\obj\test_decomp_shop_progression.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_six_machine_shmup.exe build\full\obj\test_decomp_six_machine_shmup.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_slot_bonus_gamble.exe build\full\obj\test_decomp_slot_bonus_gamble.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_sound_trigger_router.exe build\full\obj\test_decomp_sound_trigger_router.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_speedrun_split_tracker.exe build\full\obj\test_decomp_speedrun_split_tracker.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_stage1_theater.exe build\full\obj\test_decomp_stage1_theater.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_stage2_castle.exe build\full\obj\test_decomp_stage2_castle.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_stage3_undersea.exe build\full\obj\test_decomp_stage3_undersea.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_stage4_escape.exe build\full\obj\test_decomp_stage4_escape.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_stage5_thunder.exe build\full\obj\test_decomp_stage5_thunder.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_stage6_gauntlet.exe build\full\obj\test_decomp_stage6_gauntlet.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_stage7_finale.exe build\full\obj\test_decomp_stage7_finale.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_stage_fsm.exe build\full\obj\test_decomp_stage_fsm.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_stage_gimmicks.exe build\full\obj\test_decomp_stage_gimmicks.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_sweet_mode_rules.exe build\full\obj\test_decomp_sweet_mode_rules.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_title_fsm.exe build\full\obj\test_decomp_title_fsm.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_unlocks_and_extras.exe build\full\obj\test_decomp_unlocks_and_extras.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_vfx_combat_sim.exe build\full\obj\test_decomp_vfx_combat_sim.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_vfx_economy.exe build\full\obj\test_decomp_vfx_economy.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_decomp_vwatch_ability_tree.exe build\full\obj\test_decomp_vwatch_ability_tree.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_dialogue_choice_menu_layout.exe build\full\obj\test_dialogue_choice_menu_layout.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_dialogue_pagination.exe build\full\obj\test_dialogue_pagination.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_display_hdr_tonemap.exe build\full\obj\test_display_hdr_tonemap.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_dolphin_gx_state.exe build\full\obj\test_dolphin_gx_state.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_dolphin_vi_exi_si.exe build\full\obj\test_dolphin_vi_exi_si.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_dsp_adpcm_decoder.exe build\full\obj\test_dsp_adpcm_decoder.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_dsp_voice_mixer.exe build\full\obj\test_dsp_voice_mixer.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_dvd_fst_vfs.exe build\full\obj\test_dvd_fst_vfs.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_dvd_stream_scheduler.exe build\full\obj\test_dvd_stream_scheduler.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_eff_dat_resource_indexer.exe build\full\obj\test_eff_dat_resource_indexer.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_exi_rtc_sram_bus.exe build\full\obj\test_exi_rtc_sram_bus.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_gc_banner_bnr_parser.exe build\full\obj\test_gc_banner_bnr_parser.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_gc_text_hook_sanitizer.exe build\full\obj\test_gc_text_hook_sanitizer.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_gc_texture_decoders.exe build\full\obj\test_gc_texture_decoders.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\vj_test_gfx_parity.exe build\full\obj\test_gfx_parity.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_gfx_postprocess_pipeline.exe build\full\obj\test_gfx_postprocess_pipeline.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_gx_cp_vertex_loader.exe build\full\obj\test_gx_cp_vertex_loader.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_gx_display_list_decoder.exe build\full\obj\test_gx_display_list_decoder.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_gx_efb_fog_state.exe build\full\obj\test_gx_efb_fog_state.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_gx_indirect_tex_pass.exe build\full\obj\test_gx_indirect_tex_pass.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_gx_pe_zcomp_blender.exe build\full\obj\test_gx_pe_zcomp_blender.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_gx_pixel_fmt_transcoder.exe build\full\obj\test_gx_pixel_fmt_transcoder.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_gx_render_coordinator.exe build\full\obj\test_gx_render_coordinator.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_gx_tev_hlsl_gen.exe build\full\obj\test_gx_tev_hlsl_gen.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_gx_vertex_fmt_cache.exe build\full\obj\test_gx_vertex_fmt_cache.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_gx_widescreen_integration.exe build\full\obj\test_gx_widescreen_integration.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_gx_xf_lighting_mtx.exe build\full\obj\test_gx_xf_lighting_mtx.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_h4m_audio_adpcm_stream.exe build\full\obj\test_h4m_audio_adpcm_stream.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_h4m_av_sync_clock.exe build\full\obj\test_h4m_av_sync_clock.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_h4m_player_and_mask.exe build\full\obj\test_h4m_player_and_mask.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_h4m_yuv_planar_decoder.exe build\full\obj\test_h4m_yuv_planar_decoder.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_hd_assets_bridge.exe build\full\obj\test_hd_assets_bridge.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_hd_tex_hasher.exe build\full\obj\test_hd_tex_hasher.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_hd_texture_pack.exe build\full\obj\test_hd_texture_pack.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_hle_abi_edge_matrix.exe build\full\obj\test_hle_abi_edge_matrix.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_hle_card_and_threads.exe build\full\obj\test_hle_card_and_threads.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_hle_heap_and_fiber_stress.exe build\full\obj\test_hle_heap_and_fiber_stress.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_hle_input_and_h4m_bridge.exe build\full\obj\test_hle_input_and_h4m_bridge.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_hle_subsystem_bridge.exe build\full\obj\test_hle_subsystem_bridge.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_host_audio_master_adapter.exe build\full\obj\test_host_audio_master_adapter.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_host_coordinator_adapter.exe build\full\obj\test_host_coordinator_adapter.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_host_d3d11_pass_library.exe build\full\obj\test_host_d3d11_pass_library.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_host_gfx_frame_adapter.exe build\full\obj\test_host_gfx_frame_adapter.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_host_h4m_fmv_adapter.exe build\full\obj\test_host_h4m_fmv_adapter.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_host_hle_dispatch_adapter.exe build\full\obj\test_host_hle_dispatch_adapter.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_host_input_ergonomics_adapter.exe build\full\obj\test_host_input_ergonomics_adapter.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_host_l10n_render_adapter.exe build\full\obj\test_host_l10n_render_adapter.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_host_launcher_master_model.exe build\full\obj\test_host_launcher_master_model.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_host_lifecycle_supervisor.exe build\full\obj\test_host_lifecycle_supervisor.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_host_mcp_master_adapter.exe build\full\obj\test_host_mcp_master_adapter.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_host_tev_shader_compiler.exe build\full\obj\test_host_tev_shader_compiler.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_host_vulkan_pass_library.exe build\full\obj\test_host_vulkan_pass_library.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_input_macro_combo_binder.exe build\full\obj\test_input_macro_combo_binder.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_input_mapper.exe build\full\obj\test_input_mapper.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_iso_fst_mod_vfs.exe build\full\obj\test_iso_fst_mod_vfs.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_iso_gcm_disc_verifier.exe build\full\obj\test_iso_gcm_disc_verifier.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_l10n_atlas_batch_renderer.exe build\full\obj\test_l10n_atlas_batch_renderer.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\vj_test_l10n_kinsoku.exe build\full\obj\test_l10n_kinsoku.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_l10n_memory_text_scanner.exe build\full\obj\test_l10n_memory_text_scanner.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_l10n_overlay_and_locales.exe build\full\obj\test_l10n_overlay_and_locales.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_l10n_pipeline.exe build\full\obj\test_l10n_pipeline.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_l10n_plural_gender_fmt.exe build\full\obj\test_l10n_plural_gender_fmt.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_launcher_accessibility_panel.exe build\full\obj\test_launcher_accessibility_panel.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_launcher_config.exe build\full\obj\test_launcher_config.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_launcher_dpi_layout_solver.exe build\full\obj\test_launcher_dpi_layout_solver.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_launcher_first_run_wizard.exe build\full\obj\test_launcher_first_run_wizard.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_launcher_gfx_diag_panel.exe build\full\obj\test_launcher_gfx_diag_panel.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_launcher_keyboard_hints.exe build\full\obj\test_launcher_keyboard_hints.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_launcher_mod_preview_model.exe build\full\obj\test_launcher_mod_preview_model.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_launcher_profile_manager.exe build\full\obj\test_launcher_profile_manager.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_launcher_region_validator.exe build\full\obj\test_launcher_region_validator.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_launcher_save_slot_panel.exe build\full\obj\test_launcher_save_slot_panel.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_launcher_static_gdi_painters.exe build\full\obj\test_launcher_static_gdi_painters.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_launcher_subpanels_bridge.exe build\full\obj\test_launcher_subpanels_bridge.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_lift_game_boot_title_fsm.exe build\full\obj\test_lift_game_boot_title_fsm.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_lift_game_camera_widescreen.exe build\full\obj\test_lift_game_camera_widescreen.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_lift_game_main_loop_fibers.exe build\full\obj\test_lift_game_main_loop_fibers.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_lift_game_pad_rumble_hooks.exe build\full\obj\test_lift_game_pad_rumble_hooks.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_lift_game_vfx_shader_hooks.exe build\full\obj\test_lift_game_vfx_shader_hooks.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_lift_master_catalog.exe build\full\obj\test_lift_master_catalog.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_lift_sdk_ax_audio.exe build\full\obj\test_lift_sdk_ax_audio.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_lift_sdk_ax_prof_synth_deep.exe build\full\obj\test_lift_sdk_ax_prof_synth_deep.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_lift_sdk_card_advanced.exe build\full\obj\test_lift_sdk_card_advanced.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_lift_sdk_card_subsystem.exe build\full\obj\test_lift_sdk_card_subsystem.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_lift_sdk_dsp_mix_reverb.exe build\full\obj\test_lift_sdk_dsp_mix_reverb.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_lift_sdk_dvd_extended.exe build\full\obj\test_lift_sdk_dvd_extended.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_lift_sdk_dvd_vfs.exe build\full\obj\test_lift_sdk_dvd_vfs.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_lift_sdk_exi_si_pad.exe build\full\obj\test_lift_sdk_exi_si_pad.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_lift_sdk_gx_core.exe build\full\obj\test_lift_sdk_gx_core.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_lift_sdk_gx_perf_pixel_stubs.exe build\full\obj\test_lift_sdk_gx_perf_pixel_stubs.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_lift_sdk_gx_pipeline.exe build\full\obj\test_lift_sdk_gx_pipeline.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_lift_sdk_hvqm4_proview.exe build\full\obj\test_lift_sdk_hvqm4_proview.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_lift_sdk_ieee_math_libc.exe build\full\obj\test_lift_sdk_ieee_math_libc.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_lift_sdk_mtx_vec_quat.exe build\full\obj\test_lift_sdk_mtx_vec_quat.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_lift_sdk_os_boot_font_rtc.exe build\full\obj\test_lift_sdk_os_boot_font_rtc.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_lift_sdk_os_memory_cache.exe build\full\obj\test_lift_sdk_os_memory_cache.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_lift_sdk_os_threads.exe build\full\obj\test_lift_sdk_os_threads.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_lift_sdk_ppc_arch_debugger.exe build\full\obj\test_lift_sdk_ppc_arch_debugger.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_lift_sdk_syn_seq_axart.exe build\full\obj\test_lift_sdk_syn_seq_axart.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_lift_sdk_vi_video_out.exe build\full\obj\test_lift_sdk_vi_video_out.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_live_overlay_coordinator.exe build\full\obj\test_live_overlay_coordinator.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_live_runtime_coordinator.exe build\full\obj\test_live_runtime_coordinator.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_locale_hot_reloader.exe build\full\obj\test_locale_hot_reloader.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_lzs_rle_codecs.exe build\full\obj\test_lzs_rle_codecs.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_mcp_batch_stdio_harness.exe build\full\obj\test_mcp_batch_stdio_harness.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_mcp_breakpoint_engine.exe build\full\obj\test_mcp_breakpoint_engine.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_mcp_extended_dispatcher.exe build\full\obj\test_mcp_extended_dispatcher.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_mcp_frame_profiler_trace.exe build\full\obj\test_mcp_frame_profiler_trace.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_mcp_gx_draw_capturer.exe build\full\obj\test_mcp_gx_draw_capturer.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_mcp_gx_inspector.exe build\full\obj\test_mcp_gx_inspector.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_mcp_l10n_live_debugger.exe build\full\obj\test_mcp_l10n_live_debugger.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_mcp_memory_watch.exe build\full\obj\test_mcp_memory_watch.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_mcp_regression_runner_cli.exe build\full\obj\test_mcp_regression_runner_cli.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_mcp_script_runner.exe build\full\obj\test_mcp_script_runner.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_mcp_struct_inspector.exe build\full\obj\test_mcp_struct_inspector.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_mcp_unified_router.exe build\full\obj\test_mcp_unified_router.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_mem_arena_mmu_guard.exe build\full\obj\test_mem_arena_mmu_guard.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_mod_loader.exe build\full\obj\test_mod_loader.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_mod_rel_hotpatch_engine.exe build\full\obj\test_mod_rel_hotpatch_engine.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_motion_blur_afterimage.exe build\full\obj\test_motion_blur_afterimage.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_os_cache_coherency.exe build\full\obj\test_os_cache_coherency.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_os_exception_context.exe build\full\obj\test_os_exception_context.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_os_stopwatch_rtc.exe build\full\obj\test_os_stopwatch_rtc.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_os_thread_scheduler.exe build\full\obj\test_os_thread_scheduler.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_perf_telemetry.exe build\full\obj\test_perf_telemetry.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_ppc_alu_branch_interp.exe build\full\obj\test_ppc_alu_branch_interp.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_ppc_block_cache.exe build\full\obj\test_ppc_block_cache.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_ppc_disasm.exe build\full\obj\test_ppc_disasm.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_ppc_exec_bridge.exe build\full\obj\test_ppc_exec_bridge.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_ppc_fp_fpu_ieee.exe build\full\obj\test_ppc_fp_fpu_ieee.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_ppc_ir_ssa_builder.exe build\full\obj\test_ppc_ir_ssa_builder.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\vj_test_ppc_paired_singles.exe build\full\obj\test_ppc_paired_singles.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_ppc_ps_semantics.exe build\full\obj\test_ppc_ps_semantics.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_ppc_x64_emit_planner.exe build\full\obj\test_ppc_x64_emit_planner.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_present_latency_monitor.exe build\full\obj\test_present_latency_monitor.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_prod_audio_vfx_wasapi_bridge.exe build\full\obj\test_prod_audio_vfx_wasapi_bridge.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_prod_dual_backend_orchestrator.exe build\full\obj\test_prod_dual_backend_orchestrator.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_prod_gx_fifo_hardware_pipeline.exe build\full\obj\test_prod_gx_fifo_hardware_pipeline.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_prod_h4m_cutscene_theater.exe build\full\obj\test_prod_h4m_cutscene_theater.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_prod_input_macro_pad_bridge.exe build\full\obj\test_prod_input_macro_pad_bridge.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_prod_l10n_live_hud_router.exe build\full\obj\test_prod_l10n_live_hud_router.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_prod_launcher_settings_bridge.exe build\full\obj\test_prod_launcher_settings_bridge.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_prod_master_integration_hub.exe build\full\obj\test_prod_master_integration_hub.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_prod_mcp_live_session_supervisor.exe build\full\obj\test_prod_mcp_live_session_supervisor.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_prod_ppc_hle_dispatcher.exe build\full\obj\test_prod_ppc_hle_dispatcher.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_prod_ppc_jit_block_pipeline.exe build\full\obj\test_prod_ppc_jit_block_pipeline.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_prod_runtime_boot_pipeline.exe build\full\obj\test_prod_runtime_boot_pipeline.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_prod_save_card_recovery_host.exe build\full\obj\test_prod_save_card_recovery_host.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_prod_telemetry_crash_guard.exe build\full\obj\test_prod_telemetry_crash_guard.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_prod_vfs_mod_hotpatch_host.exe build\full\obj\test_prod_vfs_mod_hotpatch_host.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_prod_widescreen_fx_compositor.exe build\full\obj\test_prod_widescreen_fx_compositor.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_recomp_cam_gx_pad_sys.exe build\full\obj\test_recomp_cam_gx_pad_sys.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_recomp_combat_vfx_bosses.exe build\full\obj\test_recomp_combat_vfx_bosses.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_recomp_core_sys_fibers.exe build\full\obj\test_recomp_core_sys_fibers.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_region_compat.exe build\full\obj\test_region_compat.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_rel_module_loader.exe build\full\obj\test_rel_module_loader.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_ruby_furigana_stripper.exe build\full\obj\test_ruby_furigana_stripper.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_runtime_host_coordinator_wiring.exe build\full\obj\test_runtime_host_coordinator_wiring.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_runtime_phase3_integration.exe build\full\obj\test_runtime_phase3_integration.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_save_and_card_bridge.exe build\full\obj\test_save_and_card_bridge.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_save_manager.exe build\full\obj\test_save_manager.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_savestate_delta_compress.exe build\full\obj\test_savestate_delta_compress.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_savestate_verifier.exe build\full\obj\test_savestate_verifier.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_screenshot_png_bmp_writer.exe build\full\obj\test_screenshot_png_bmp_writer.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_shadow_projection_pass.exe build\full\obj\test_shadow_projection_pass.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_si_pad_controller.exe build\full\obj\test_si_pad_controller.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_subtitle_timeline_sync.exe build\full\obj\test_subtitle_timeline_sync.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_swapchain_pacing.exe build\full\obj\test_swapchain_pacing.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_synctrl_midi_synth.exe build\full\obj\test_synctrl_midi_synth.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_tas_and_capture_bridge.exe build\full\obj\test_tas_and_capture_bridge.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_tas_movie_dtm_codec.exe build\full\obj\test_tas_movie_dtm_codec.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_tas_replay.exe build\full\obj\test_tas_replay.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_tas_savestate_rewind_mgr.exe build\full\obj\test_tas_savestate_rewind_mgr.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_tev_shader_cache.exe build\full\obj\test_tev_shader_cache.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_tpl_mip_atlas_unpacker.exe build\full\obj\test_tpl_mip_atlas_unpacker.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_upscale_sharpness_filter.exe build\full\obj\test_upscale_sharpness_filter.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_vfx_film_overlay.exe build\full\obj\test_vfx_film_overlay.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_vfx_screentone_pass.exe build\full\obj\test_vfx_screentone_pass.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\vj_tests.exe build\full\obj\test_vj_main.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_vulkan_pipeline_cache_io.exe build\full\obj\test_vulkan_pipeline_cache_io.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_w7_comic_gpu_text_compositor.exe build\full\obj\test_w7_comic_gpu_text_compositor.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_w7_live_gfx_parity_driver.exe build\full\obj\test_w7_live_gfx_parity_driver.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_w7_runtime_live_wiring_hub.exe build\full\obj\test_w7_runtime_live_wiring_hub.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_w7_win32_launcher_shell.exe build\full\obj\test_w7_win32_launcher_shell.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_wasapi_output.exe build\full\obj\test_wasapi_output.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_wave2_full_pipeline_e2e.exe build\full\obj\test_wave2_full_pipeline_e2e.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_wave3_full_coordinators_e2e.exe build\full\obj\test_wave3_full_coordinators_e2e.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_wave4_step1_runtime_mcp_e2e.exe build\full\obj\test_wave4_step1_runtime_mcp_e2e.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_wave4_step2_gameplay_gfx_e2e.exe build\full\obj\test_wave4_step2_gameplay_gfx_e2e.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_wave5_heavy_gfx_l10n_e2e.exe build\full\obj\test_wave5_heavy_gfx_l10n_e2e.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_wave5_heavy_sdk_lift_e2e.exe build\full\obj\test_wave5_heavy_sdk_lift_e2e.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_wave6_heavy_campaign_end_to_end.exe build\full\obj\test_wave6_heavy_campaign_end_to_end.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_wave6_heavy_gfx_vfx_parity_e2e.exe build\full\obj\test_wave6_heavy_gfx_vfx_parity_e2e.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_wave6_heavy_runtime_host_e2e.exe build\full\obj\test_wave6_heavy_runtime_host_e2e.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_widescreen_scissor_guard.exe build\full\obj\test_widescreen_scissor_guard.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_v3_film_grain_widescreen.exe build\full\obj\test_v3_film_grain_widescreen.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_v3_live_combat_l10n_bridge.exe build\full\obj\test_v3_live_combat_l10n_bridge.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_v3_playability_input_audio_guard.exe build\full\obj\test_v3_playability_input_audio_guard.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_v6_active_vfx_compositor.exe build\full\obj\test_v6_active_vfx_compositor.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_v6_desktop_input_profiles.exe build\full\obj\test_v6_desktop_input_profiles.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_v6_fiber_dvd_watchdog.exe build\full\obj\test_v6_fiber_dvd_watchdog.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_v6_live_host_bridge.exe build\full\obj\test_v6_live_host_bridge.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_v6_toon_ramp_parity_verifier.exe build\full\obj\test_v6_toon_ramp_parity_verifier.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_v6_widescreen_camera_guard.exe build\full\obj\test_v6_widescreen_camera_guard.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_recomp_v7_ax_dvd_stream.exe build\full\obj\test_recomp_v7_ax_dvd_stream.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_recomp_v7_gx_mtx_lighting.exe build\full\obj\test_recomp_v7_gx_mtx_lighting.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_recomp_v7_stage_vfx_cam.exe build\full\obj\test_recomp_v7_stage_vfx_cam.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_v7_dual_backend_render_pack.exe build\full\obj\test_v7_dual_backend_render_pack.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_v7_frame_pacer_sync.exe build\full\obj\test_v7_frame_pacer_sync.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_v7_live_runtime_wiring_pack.exe build\full\obj\test_v7_live_runtime_wiring_pack.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_v7_live_subtitle_engine.exe build\full\obj\test_v7_live_subtitle_engine.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_v7_quick_savestate_mgr.exe build\full\obj\test_v7_quick_savestate_mgr.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_recomp_v8_boss_enemy_ai.exe build\full\obj\test_recomp_v8_boss_enemy_ai.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_recomp_v8_pad_card_exi.exe build\full\obj\test_recomp_v8_pad_card_exi.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_recomp_v8_player_vwatch_fsm.exe build\full\obj\test_recomp_v8_player_vwatch_fsm.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_v8_audio_ring_resiliency.exe build\full\obj\test_v8_audio_ring_resiliency.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_v8_comic_bubble_atlas.exe build\full\obj\test_v8_comic_bubble_atlas.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_v8_launcher_settings_model.exe build\full\obj\test_v8_launcher_settings_model.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_v8_region_iso_adapter.exe build\full\obj\test_v8_region_iso_adapter.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_v8_shader_uniform_bridge.exe build\full\obj\test_v8_shader_uniform_bridge.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_recomp_v9_master_dispatch.exe build\full\obj\test_recomp_v9_master_dispatch.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_v9_desktop_playability_controller.exe build\full\obj\test_v9_desktop_playability_controller.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_v9_final_render_facade.exe build\full\obj\test_v9_final_render_facade.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_v9_pause_quick_menu.exe build\full\obj\test_v9_pause_quick_menu.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_v9_soak_telemetry_recorder.exe build\full\obj\test_v9_soak_telemetry_recorder.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_v10_host_cli_binder.exe build\full\obj\test_v10_host_cli_binder.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1

link /nologo /OUT:build\full\Release\test_recomp_v11_hot_gx_vtx_batch.exe build\full\obj\test_recomp_v11_hot_gx_vtx_batch.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_recomp_v11_hot_hvqm4_yuv.exe build\full\obj\test_recomp_v11_hot_hvqm4_yuv.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_recomp_v11_hot_mem_lzs.exe build\full\obj\test_recomp_v11_hot_mem_lzs.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_recomp_v11_hot_mtx_vec_quat.exe build\full\obj\test_recomp_v11_hot_mtx_vec_quat.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_v11_h4m_av_pacer.exe build\full\obj\test_v11_h4m_av_pacer.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_v11_hotspot_profiler.exe build\full\obj\test_v11_hotspot_profiler.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_v11_inplace_mes_tex_replacer.exe build\full\obj\test_v11_inplace_mes_tex_replacer.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_v11_vulkan_sync_guard.exe build\full\obj\test_v11_vulkan_sync_guard.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_v12_vwatch_vfx_guard.exe build\full\obj\test_v12_vwatch_vfx_guard.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_v12_desktop_hud_hotkeys.exe build\full\obj\test_v12_desktop_hud_hotkeys.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_v13_vulkan_host_wiring.exe build\full\obj\test_v13_vulkan_host_wiring.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_v13_cleanroom_template_modules.exe build\full\obj\test_v13_cleanroom_template_modules.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_v14_vulkan_desktop_e2e_wiring.exe build\full\obj\test_v14_vulkan_desktop_e2e_wiring.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1

link /nologo /OUT:build\full\Release\test_v15_aot_dispatch_runtime.exe build\full\obj\test_v15_aot_dispatch_runtime.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_v15_pc_hotspot_profiler.exe build\full\obj\test_v15_pc_hotspot_profiler.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1
link /nologo /OUT:build\full\Release\test_v15_sdk_native_math_mem.exe build\full\obj\test_v15_sdk_native_math_mem.obj build\full\obj\vj_all.lib %WIN_LIBS% || exit /b 1

echo [OK] Direct MSVC x64 build complete in build\full\Release\
exit /b 0

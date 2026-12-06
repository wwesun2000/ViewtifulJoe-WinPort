add_library(vj_runtime STATIC
    vj_ppc_runtime.hpp
    vj_ppc_runtime.cpp
    vj_v15_aot_dispatch_runtime.cpp
    vj_v15_sdk_native_math_mem.cpp
    vj_v15_pc_hotspot_profiler.cpp
    vj_archive_probe.hpp
    vj_archive_probe.cpp
    vj_iso_reader.hpp
    vj_iso_reader.cpp
    vj_audio_ax.hpp
    vj_audio_ax.cpp
    vj_gx_fifo.hpp
    vj_gx_fifo.cpp
    vj_gc_texture.hpp
    vj_gc_texture.cpp
    vj_h4m_player.hpp
    vj_h4m_player.cpp
    vj_input_mapper.hpp
    vj_input_mapper.cpp
    vj_region_compat.hpp
    vj_card_memcard.hpp
    vj_card_memcard.cpp
    vj_ppc_disasm.hpp
    vj_ppc_disasm.cpp
    vj_ppc_block_cache.hpp
    vj_ppc_block_cache.cpp
    vj_dolphin_gx_state.hpp
    vj_dolphin_gx_state.cpp
    vj_dolphin_vi_exi_si.hpp
    vj_dolphin_vi_exi_si.cpp
    vj_rel_module_loader.hpp
    vj_rel_module_loader.cpp
    vj_dvd_fst_vfs.hpp
    vj_dvd_fst_vfs.cpp
    vj_lzs_rle_codecs.hpp
    vj_lzs_rle_codecs.cpp
    vj_aram_dma_engine.hpp
    vj_aram_dma_engine.cpp
    vj_save_manager.hpp
    vj_save_manager.cpp
    vj_tas_replay.hpp
    vj_tas_replay.cpp
    vj_audio_resampler.hpp
    vj_audio_resampler.cpp
    vj_wasapi_output.hpp
    vj_wasapi_output.cpp
    vj_dsp_voice_mixer.hpp
    vj_dsp_voice_mixer.cpp
    vj_perf_telemetry.hpp
    vj_perf_telemetry.cpp
    vj_crash_dump_handler.hpp
    vj_crash_dump_handler.cpp
    vj_ppc_exec_bridge.hpp
    vj_ppc_exec_bridge.cpp
    vj_hle_subsystem_bridge.hpp
    vj_hle_subsystem_bridge.cpp
    vj_audio_pipeline.hpp
    vj_audio_pipeline.cpp
    vj_save_and_card_bridge.hpp
    vj_save_and_card_bridge.cpp
    vj_mod_loader.hpp
    vj_mod_loader.cpp
    vj_tas_and_capture_bridge.hpp
    vj_tas_and_capture_bridge.cpp
    vj_dolphin_hle.hpp
    vj_dolphin_hle.cpp
    vj_iso_fst_mod_vfs.hpp
    vj_iso_fst_mod_vfs.cpp
    vj_audio_vfx_sync.hpp
    vj_audio_vfx_sync.cpp
    vj_savestate_verifier.hpp
    vj_savestate_verifier.cpp
    vj_live_runtime_coordinator.hpp
    vj_live_runtime_coordinator.cpp
    vj_runtime_host.hpp
    vj_runtime_host.cpp
    vj_bkr_sbb_stream_sequencer.cpp
    vj_bkr_sbb_stream_sequencer.hpp
    vj_capcom_audio_bank.hpp
    vj_card_multislot_broker.cpp
    vj_card_multislot_broker.hpp
    vj_dat_eff_parser.hpp
    vj_dsp_adpcm_decoder.cpp
    vj_dsp_adpcm_decoder.hpp
    vj_eff_dat_resource_indexer.cpp
    vj_eff_dat_resource_indexer.hpp
    vj_exi_rtc_sram_bus.cpp
    vj_exi_rtc_sram_bus.hpp
    vj_h4m_av_sync_clock.cpp
    vj_h4m_av_sync_clock.hpp
    vj_h4m_demux.hpp
    vj_mem_arena_mmu_guard.cpp
    vj_mem_arena_mmu_guard.hpp
    vj_os_thread_scheduler.cpp
    vj_os_thread_scheduler.hpp
    vj_ppc_ps_semantics.cpp
    vj_ppc_ps_semantics.hpp
    vj_si_pad_controller.cpp
    vj_si_pad_controller.hpp
    vj_audio_latency_tuner.cpp
    vj_audio_latency_tuner.hpp
    vj_ax_aux_reverb_dsp.cpp
    vj_ax_aux_reverb_dsp.hpp
    vj_ax_voice_envelope_lpf.cpp
    vj_ax_voice_envelope_lpf.hpp
    vj_crash_minidump_sanitizer.cpp
    vj_crash_minidump_sanitizer.hpp
    vj_dvd_stream_scheduler.cpp
    vj_dvd_stream_scheduler.hpp
    vj_gc_banner_bnr_parser.cpp
    vj_gc_banner_bnr_parser.hpp
    vj_gx_cp_vertex_loader.cpp
    vj_gx_cp_vertex_loader.hpp
    vj_gx_display_list_decoder.cpp
    vj_gx_display_list_decoder.hpp
    vj_gx_pe_zcomp_blender.cpp
    vj_gx_pe_zcomp_blender.hpp
    vj_gx_xf_lighting_mtx.cpp
    vj_gx_xf_lighting_mtx.hpp
    vj_h4m_audio_adpcm_stream.cpp
    vj_h4m_audio_adpcm_stream.hpp
    vj_h4m_yuv_planar_decoder.cpp
    vj_h4m_yuv_planar_decoder.hpp
    vj_host_lifecycle_supervisor.cpp
    vj_host_lifecycle_supervisor.hpp
    vj_input_macro_combo_binder.cpp
    vj_input_macro_combo_binder.hpp
    vj_iso_gcm_disc_verifier.cpp
    vj_iso_gcm_disc_verifier.hpp
    vj_mcp_batch_stdio_harness.cpp
    vj_mcp_batch_stdio_harness.hpp
    vj_mcp_breakpoint_engine.cpp
    vj_mcp_breakpoint_engine.hpp
    vj_mcp_frame_profiler_trace.cpp
    vj_mcp_frame_profiler_trace.hpp
    vj_mcp_gx_draw_capturer.cpp
    vj_mcp_gx_draw_capturer.hpp
    vj_mcp_l10n_live_debugger.cpp
    vj_mcp_l10n_live_debugger.hpp
    vj_mod_rel_hotpatch_engine.cpp
    vj_mod_rel_hotpatch_engine.hpp
    vj_os_cache_coherency.cpp
    vj_os_cache_coherency.hpp
    vj_os_exception_context.cpp
    vj_os_exception_context.hpp
    vj_os_stopwatch_rtc.cpp
    vj_os_stopwatch_rtc.hpp
    vj_ppc_alu_branch_interp.cpp
    vj_ppc_alu_branch_interp.hpp
    vj_ppc_fp_fpu_ieee.cpp
    vj_ppc_fp_fpu_ieee.hpp
    vj_ppc_ir_ssa_builder.cpp
    vj_ppc_ir_ssa_builder.hpp
    vj_ppc_x64_emit_planner.cpp
    vj_ppc_x64_emit_planner.hpp
    vj_savestate_delta_compress.cpp
    vj_savestate_delta_compress.hpp
    vj_synctrl_midi_synth.cpp
    vj_synctrl_midi_synth.hpp
    vj_tas_movie_dtm_codec.cpp
    vj_tas_movie_dtm_codec.hpp
    vj_tpl_mip_atlas_unpacker.cpp
    vj_tpl_mip_atlas_unpacker.hpp
    vj_config_schema_migrator.cpp
    vj_config_schema_migrator.hpp
    vj_crash_telemetry_reporter.cpp
    vj_crash_telemetry_reporter.hpp
    vj_host_audio_master_adapter.cpp
    vj_host_audio_master_adapter.hpp
    vj_host_coordinator_adapter.cpp
    vj_host_coordinator_adapter.hpp
    vj_host_h4m_fmv_adapter.cpp
    vj_host_h4m_fmv_adapter.hpp
    vj_host_hle_dispatch_adapter.cpp
    vj_host_hle_dispatch_adapter.hpp
    vj_host_input_ergonomics_adapter.cpp
    vj_host_input_ergonomics_adapter.hpp
    vj_tas_savestate_rewind_mgr.cpp
    vj_tas_savestate_rewind_mgr.hpp
    vj_prod_audio_vfx_wasapi_bridge.cpp
    vj_prod_audio_vfx_wasapi_bridge.hpp
    vj_prod_h4m_cutscene_theater.cpp
    vj_prod_h4m_cutscene_theater.hpp
    vj_prod_input_macro_pad_bridge.cpp
    vj_prod_input_macro_pad_bridge.hpp
    vj_prod_master_integration_hub.cpp
    vj_prod_master_integration_hub.hpp
    vj_prod_ppc_hle_dispatcher.cpp
    vj_prod_ppc_hle_dispatcher.hpp
    vj_prod_ppc_jit_block_pipeline.cpp
    vj_prod_ppc_jit_block_pipeline.hpp
    vj_prod_runtime_boot_pipeline.cpp
    vj_prod_runtime_boot_pipeline.hpp
    vj_prod_save_card_recovery_host.cpp
    vj_prod_save_card_recovery_host.hpp
    vj_prod_telemetry_crash_guard.cpp
    vj_prod_telemetry_crash_guard.hpp
    vj_prod_vfs_mod_hotpatch_host.cpp
    vj_prod_vfs_mod_hotpatch_host.hpp
    vj_w7_runtime_live_wiring_hub.cpp
    vj_w7_runtime_live_wiring_hub.hpp
    vj_v3_playability_input_audio_guard.cpp
    vj_v3_playability_input_audio_guard.hpp
    vj_v6_live_host_bridge.cpp
    vj_v6_live_host_bridge.hpp
    vj_v6_fiber_dvd_watchdog.cpp
    vj_v6_fiber_dvd_watchdog.hpp
    vj_v7_live_runtime_wiring_pack.cpp
    vj_v7_live_runtime_wiring_pack.hpp
    vj_v7_frame_pacer_sync.cpp
    vj_v7_frame_pacer_sync.hpp
    vj_v7_quick_savestate_mgr.cpp
    vj_v7_quick_savestate_mgr.hpp
    vj_v8_audio_ring_resiliency.cpp
    vj_v8_audio_ring_resiliency.hpp
    vj_v8_region_iso_adapter.cpp
    vj_v8_region_iso_adapter.hpp
    vj_v9_desktop_playability_controller.cpp
    vj_v9_desktop_playability_controller.hpp
    vj_v9_soak_telemetry_recorder.cpp
    vj_v9_soak_telemetry_recorder.hpp
    vj_v10_host_cli_binder.cpp
    vj_v10_host_cli_binder.hpp
    vj_v11_hotspot_profiler.cpp
    vj_v11_hotspot_profiler.hpp
    vj_v11_h4m_av_pacer.cpp
    vj_v11_h4m_av_pacer.hpp
    vj_v12_desktop_hud_hotkeys.cpp
    vj_v12_desktop_hud_hotkeys.hpp
    vj_v13_vulkan_host_wiring.cpp
    vj_v13_vulkan_host_wiring.hpp
    vj_v13_cleanroom_savestate_base.cpp
    vj_v13_cleanroom_savestate_base.hpp
    vj_v14_vulkan_runtime_integrator.cpp
    vj_v14_vulkan_runtime_integrator.hpp
)

option(VJ_ENABLE_LOCAL_AOT "Link a locally generated AOT library" OFF)
set(VJ_AOT_LIB "${CMAKE_SOURCE_DIR}/build/generated_aot/vj_aot_generated.lib" CACHE FILEPATH
    "Local AOT library produced by vj_v15_aot_build_pipeline.py")
if(VJ_ENABLE_LOCAL_AOT)
    if(EXISTS "${VJ_AOT_LIB}")
        target_compile_definitions(vj_runtime PRIVATE VJ_HAS_LOCAL_AOT=1)
        target_link_libraries(vj_runtime PUBLIC "${VJ_AOT_LIB}")
    else()
        message(STATUS "Local AOT library unavailable. Building interpreter configuration.")
    endif()
endif()

target_include_directories(vj_runtime PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/include
)

if(TARGET vj_mcp)
    target_link_libraries(vj_runtime PUBLIC vj_mcp)
endif()

if(TARGET vj_gfx)
    target_link_libraries(vj_runtime PUBLIC vj_gfx)
    target_compile_definitions(vj_runtime PUBLIC VJ_HAS_GFX=1)
endif()

if(TARGET vj_l10n)
    target_link_libraries(vj_runtime PUBLIC vj_l10n)
    target_compile_definitions(vj_runtime PUBLIC VJ_HAS_L10N=1)
endif()

if(WIN32)
    target_link_libraries(vj_runtime PUBLIC winmm gdi32)
endif()

add_executable(vj_port
    vj_main.cpp
    ngc_logger.cpp
)

target_link_libraries(vj_port PRIVATE vj_runtime)

if(TARGET vj_mcp)
    target_link_libraries(vj_port PRIVATE vj_mcp)
endif()

if(TARGET vj_gfx)
    target_link_libraries(vj_port PRIVATE vj_gfx)
    target_compile_definitions(vj_port PRIVATE VJ_HAS_GFX=1)
endif()

if(TARGET vj_l10n)
    target_link_libraries(vj_port PRIVATE vj_l10n)
    target_compile_definitions(vj_port PRIVATE VJ_HAS_L10N=1)
endif()

if(TARGET vj_launcher)
    target_link_libraries(vj_port PRIVATE vj_launcher)
endif()

if(WIN32)
    target_link_libraries(vj_port PRIVATE user32)
endif()

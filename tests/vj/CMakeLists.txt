include_directories(${CMAKE_SOURCE_DIR}/src)

# Several Release test executables use assert() for their checks.
if(MSVC)
    string(REGEX REPLACE "(^| )[-/]DNDEBUG( |$)" " " CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE}")
endif()

add_executable(vj_tests
    test_vj_main.cpp
    ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)

target_include_directories(vj_tests PRIVATE ${CMAKE_SOURCE_DIR}/include)

if(WIN32)
    target_link_libraries(vj_tests PRIVATE user32)
endif()

if(TARGET vj_gfx)
    target_link_libraries(vj_tests PRIVATE vj_gfx)
    target_compile_definitions(vj_tests PRIVATE VJ_HAS_GFX=1)
endif()

if(TARGET vj_l10n)
    target_link_libraries(vj_tests PRIVATE vj_l10n)
    target_compile_definitions(vj_tests PRIVATE VJ_HAS_L10N=1)
endif()

if(TARGET vj_runtime)
    target_link_libraries(vj_tests PRIVATE vj_runtime)
    target_compile_definitions(vj_tests PRIVATE VJ_HAS_RUNTIME=1)
endif()

if(TARGET vj_mcp)
    target_link_libraries(vj_tests PRIVATE vj_mcp)
    target_compile_definitions(vj_tests PRIVATE VJ_HAS_MCP=1)
endif()

add_executable(vj_test_gfx_parity test_gfx_parity.cpp)
target_link_libraries(vj_test_gfx_parity PRIVATE vj_gfx)

add_executable(vj_test_l10n_kinsoku test_l10n_kinsoku.cpp)
target_include_directories(vj_test_l10n_kinsoku PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/src/launcher)

add_executable(vj_test_ppc_paired_singles
    test_ppc_paired_singles.cpp
    ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(vj_test_ppc_paired_singles PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/runtime)
if(TARGET vj_runtime)
    target_link_libraries(vj_test_ppc_paired_singles PRIVATE vj_runtime)
endif()

add_executable(test_camera_vs_fmv_mask
    test_camera_vs_fmv_mask.cpp
    ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_camera_vs_fmv_mask PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/gfx ${CMAKE_SOURCE_DIR}/src/runtime)
if(TARGET vj_runtime)
    target_link_libraries(test_camera_vs_fmv_mask PRIVATE vj_runtime)
endif()

add_executable(test_dialogue_pagination
    test_dialogue_pagination.cpp
    ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_dialogue_pagination PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/gfx ${CMAKE_SOURCE_DIR}/src/l10n)
if(TARGET vj_l10n)
    target_link_libraries(test_dialogue_pagination PRIVATE vj_l10n)
endif()

add_executable(test_h4m_player_and_mask
    test_h4m_player_and_mask.cpp
    ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_h4m_player_and_mask PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/gfx ${CMAKE_SOURCE_DIR}/src/runtime)
if(TARGET vj_runtime)
    target_link_libraries(test_h4m_player_and_mask PRIVATE vj_runtime)
endif()

add_executable(test_input_mapper
    test_input_mapper.cpp
    ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_input_mapper PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/gfx ${CMAKE_SOURCE_DIR}/src/runtime ${CMAKE_SOURCE_DIR}/src/launcher)
if(TARGET vj_runtime)
    target_link_libraries(test_input_mapper PRIVATE vj_runtime)
endif()
if(TARGET vj_gfx)
    target_link_libraries(test_input_mapper PRIVATE vj_gfx)
endif()

add_executable(test_audio_ax_dsp
    test_audio_ax_dsp.cpp
    ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_audio_ax_dsp PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/runtime)
if(TARGET vj_runtime)
    target_link_libraries(test_audio_ax_dsp PRIVATE vj_runtime)
endif()

add_executable(test_region_compat
    test_region_compat.cpp
    ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_region_compat PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/runtime)
if(TARGET vj_runtime)
    target_link_libraries(test_region_compat PRIVATE vj_runtime)
endif()

add_executable(test_d3d11_vfx_states
    test_d3d11_vfx_states.cpp
    ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_d3d11_vfx_states PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/gfx)
if(TARGET vj_gfx)
    target_link_libraries(test_d3d11_vfx_states PRIVATE vj_gfx)
endif()

add_executable(test_hle_input_and_h4m_bridge
    test_hle_input_and_h4m_bridge.cpp
    ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_hle_input_and_h4m_bridge PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/gfx ${CMAKE_SOURCE_DIR}/src/runtime)
if(TARGET vj_runtime)
    target_link_libraries(test_hle_input_and_h4m_bridge PRIVATE vj_runtime)
endif()

add_executable(test_runtime_phase3_integration
    test_runtime_phase3_integration.cpp
    ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_runtime_phase3_integration PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/gfx ${CMAKE_SOURCE_DIR}/src/l10n ${CMAKE_SOURCE_DIR}/src/runtime ${CMAKE_SOURCE_DIR}/src/mcp)
if(TARGET vj_runtime)
    target_link_libraries(test_runtime_phase3_integration PRIVATE vj_runtime)
endif()

add_executable(test_gc_texture_decoders
    test_gc_texture_decoders.cpp
    ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_gc_texture_decoders PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/gfx ${CMAKE_SOURCE_DIR}/src/runtime)
if(TARGET vj_runtime)
    target_link_libraries(test_gc_texture_decoders PRIVATE vj_runtime)
endif()

add_executable(test_gx_widescreen_integration
    test_gx_widescreen_integration.cpp
    ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_gx_widescreen_integration PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/gfx ${CMAKE_SOURCE_DIR}/src/runtime)
if(TARGET vj_runtime)
    target_link_libraries(test_gx_widescreen_integration PRIVATE vj_runtime)
endif()

add_executable(test_hle_card_and_threads
    test_hle_card_and_threads.cpp
    ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_hle_card_and_threads PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/gfx ${CMAKE_SOURCE_DIR}/src/runtime ${CMAKE_SOURCE_DIR}/src/mcp)
if(TARGET vj_runtime)
    target_link_libraries(test_hle_card_and_threads PRIVATE vj_runtime)
endif()

add_executable(test_containers_and_media
    test_containers_and_media.cpp
    ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_containers_and_media PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/runtime)
if(TARGET vj_runtime)
    target_link_libraries(test_containers_and_media PRIVATE vj_runtime)
endif()

add_executable(test_launcher_config
    test_launcher_config.cpp
    ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_launcher_config PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/gfx ${CMAKE_SOURCE_DIR}/src/launcher)
if(TARGET vj_launcher)
    target_link_libraries(test_launcher_config PRIVATE vj_launcher)
endif()
if(TARGET vj_gfx)
    target_link_libraries(test_launcher_config PRIVATE vj_gfx)
endif()

add_executable(test_l10n_overlay_and_locales
    test_l10n_overlay_and_locales.cpp
    ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_l10n_overlay_and_locales PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/gfx ${CMAKE_SOURCE_DIR}/src/l10n)
if(TARGET vj_l10n)
    target_link_libraries(test_l10n_overlay_and_locales PRIVATE vj_l10n)
endif()

add_executable(test_hle_heap_and_fiber_stress
    test_hle_heap_and_fiber_stress.cpp
    ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_hle_heap_and_fiber_stress PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/gfx ${CMAKE_SOURCE_DIR}/src/runtime ${CMAKE_SOURCE_DIR}/src/mcp)
if(TARGET vj_runtime)
    target_link_libraries(test_hle_heap_and_fiber_stress PRIVATE vj_runtime)
endif()

add_executable(test_card_memcard_persistence
    test_card_memcard_persistence.cpp
    ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_card_memcard_persistence PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/runtime)
if(TARGET vj_runtime)
    target_link_libraries(test_card_memcard_persistence PRIVATE vj_runtime)
endif()

# ---- Result59-89 modular tests (explicit add_executable targets for ci_local_verify --check-sync) ----
add_executable(test_ppc_disasm test_ppc_disasm.cpp ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp)
target_include_directories(test_ppc_disasm PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/gfx ${CMAKE_SOURCE_DIR}/src/runtime)
if(TARGET vj_runtime)
    target_link_libraries(test_ppc_disasm PRIVATE vj_runtime)
endif()

add_executable(test_ppc_block_cache test_ppc_block_cache.cpp ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp)
target_include_directories(test_ppc_block_cache PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/gfx ${CMAKE_SOURCE_DIR}/src/runtime)
if(TARGET vj_runtime)
    target_link_libraries(test_ppc_block_cache PRIVATE vj_runtime)
endif()

add_executable(test_dolphin_gx_state test_dolphin_gx_state.cpp ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp)
target_include_directories(test_dolphin_gx_state PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/gfx ${CMAKE_SOURCE_DIR}/src/runtime)
if(TARGET vj_runtime)
    target_link_libraries(test_dolphin_gx_state PRIVATE vj_runtime)
endif()

add_executable(test_dolphin_vi_exi_si test_dolphin_vi_exi_si.cpp ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp)
target_include_directories(test_dolphin_vi_exi_si PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/gfx ${CMAKE_SOURCE_DIR}/src/runtime)
if(TARGET vj_runtime)
    target_link_libraries(test_dolphin_vi_exi_si PRIVATE vj_runtime)
endif()

add_executable(test_rel_module_loader test_rel_module_loader.cpp ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp)
target_include_directories(test_rel_module_loader PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/gfx ${CMAKE_SOURCE_DIR}/src/runtime)
if(TARGET vj_runtime)
    target_link_libraries(test_rel_module_loader PRIVATE vj_runtime)
endif()

add_executable(test_dvd_fst_vfs test_dvd_fst_vfs.cpp ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp)
target_include_directories(test_dvd_fst_vfs PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/gfx ${CMAKE_SOURCE_DIR}/src/runtime)
if(TARGET vj_runtime)
    target_link_libraries(test_dvd_fst_vfs PRIVATE vj_runtime)
endif()

add_executable(test_lzs_rle_codecs test_lzs_rle_codecs.cpp ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp)
target_include_directories(test_lzs_rle_codecs PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/gfx ${CMAKE_SOURCE_DIR}/src/runtime)
if(TARGET vj_runtime)
    target_link_libraries(test_lzs_rle_codecs PRIVATE vj_runtime)
endif()

add_executable(test_aram_dma_engine test_aram_dma_engine.cpp ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp)
target_include_directories(test_aram_dma_engine PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/gfx ${CMAKE_SOURCE_DIR}/src/runtime)
if(TARGET vj_runtime)
    target_link_libraries(test_aram_dma_engine PRIVATE vj_runtime)
endif()

add_executable(test_save_manager test_save_manager.cpp ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp)
target_include_directories(test_save_manager PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/gfx ${CMAKE_SOURCE_DIR}/src/runtime)
if(TARGET vj_runtime)
    target_link_libraries(test_save_manager PRIVATE vj_runtime)
endif()

add_executable(test_tas_replay test_tas_replay.cpp ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp)
target_include_directories(test_tas_replay PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/gfx ${CMAKE_SOURCE_DIR}/src/runtime)
if(TARGET vj_runtime)
    target_link_libraries(test_tas_replay PRIVATE vj_runtime)
endif()

add_executable(test_audio_resampler test_audio_resampler.cpp ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp)
target_include_directories(test_audio_resampler PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/gfx ${CMAKE_SOURCE_DIR}/src/runtime)
if(TARGET vj_runtime)
    target_link_libraries(test_audio_resampler PRIVATE vj_runtime)
endif()

add_executable(test_wasapi_output test_wasapi_output.cpp ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp)
target_include_directories(test_wasapi_output PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/gfx ${CMAKE_SOURCE_DIR}/src/runtime)
if(TARGET vj_runtime)
    target_link_libraries(test_wasapi_output PRIVATE vj_runtime)
endif()

add_executable(test_dsp_voice_mixer test_dsp_voice_mixer.cpp ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp)
target_include_directories(test_dsp_voice_mixer PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/gfx ${CMAKE_SOURCE_DIR}/src/runtime)
if(TARGET vj_runtime)
    target_link_libraries(test_dsp_voice_mixer PRIVATE vj_runtime)
endif()

add_executable(test_perf_telemetry test_perf_telemetry.cpp ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp)
target_include_directories(test_perf_telemetry PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/gfx ${CMAKE_SOURCE_DIR}/src/runtime)
if(TARGET vj_runtime)
    target_link_libraries(test_perf_telemetry PRIVATE vj_runtime)
endif()

add_executable(test_crash_dump_handler test_crash_dump_handler.cpp ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp)
target_include_directories(test_crash_dump_handler PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/gfx ${CMAKE_SOURCE_DIR}/src/runtime)
if(TARGET vj_runtime)
    target_link_libraries(test_crash_dump_handler PRIVATE vj_runtime)
endif()

add_executable(test_gx_tev_hlsl_gen test_gx_tev_hlsl_gen.cpp ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp)
target_include_directories(test_gx_tev_hlsl_gen PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/gfx ${CMAKE_SOURCE_DIR}/src/l10n ${CMAKE_SOURCE_DIR}/src/runtime)
if(TARGET vj_gfx)
    target_link_libraries(test_gx_tev_hlsl_gen PRIVATE vj_gfx)
endif()

add_executable(test_vfx_film_overlay test_vfx_film_overlay.cpp ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp)
target_include_directories(test_vfx_film_overlay PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/gfx ${CMAKE_SOURCE_DIR}/src/l10n ${CMAKE_SOURCE_DIR}/src/runtime)
if(TARGET vj_gfx)
    target_link_libraries(test_vfx_film_overlay PRIVATE vj_gfx)
endif()

add_executable(test_cel_outline_pass test_cel_outline_pass.cpp ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp)
target_include_directories(test_cel_outline_pass PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/gfx ${CMAKE_SOURCE_DIR}/src/l10n ${CMAKE_SOURCE_DIR}/src/runtime)
if(TARGET vj_gfx)
    target_link_libraries(test_cel_outline_pass PRIVATE vj_gfx)
endif()

add_executable(test_hd_texture_pack test_hd_texture_pack.cpp ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp)
target_include_directories(test_hd_texture_pack PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/gfx ${CMAKE_SOURCE_DIR}/src/l10n ${CMAKE_SOURCE_DIR}/src/runtime)
if(TARGET vj_gfx)
    target_link_libraries(test_hd_texture_pack PRIVATE vj_gfx)
endif()

add_executable(test_swapchain_pacing test_swapchain_pacing.cpp ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp)
target_include_directories(test_swapchain_pacing PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/gfx ${CMAKE_SOURCE_DIR}/src/l10n ${CMAKE_SOURCE_DIR}/src/runtime)
if(TARGET vj_gfx)
    target_link_libraries(test_swapchain_pacing PRIVATE vj_gfx)
endif()

add_executable(test_comic_font_atlas test_comic_font_atlas.cpp ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp)
target_include_directories(test_comic_font_atlas PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/gfx ${CMAKE_SOURCE_DIR}/src/l10n ${CMAKE_SOURCE_DIR}/src/runtime)
if(TARGET vj_gfx)
    target_link_libraries(test_comic_font_atlas PRIVATE vj_gfx)
endif()

add_executable(test_ruby_furigana_stripper test_ruby_furigana_stripper.cpp ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp)
target_include_directories(test_ruby_furigana_stripper PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/gfx ${CMAKE_SOURCE_DIR}/src/l10n)
if(TARGET vj_l10n)
    target_link_libraries(test_ruby_furigana_stripper PRIVATE vj_l10n)
endif()

add_executable(test_controller_remap_model test_controller_remap_model.cpp ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp)
target_include_directories(test_controller_remap_model PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/gfx ${CMAKE_SOURCE_DIR}/src/launcher ${CMAKE_SOURCE_DIR}/src/runtime)
if(TARGET vj_launcher)
    target_link_libraries(test_controller_remap_model PRIVATE vj_launcher vj_gfx vj_runtime)
endif()

add_executable(test_cheat_and_unlock_panel test_cheat_and_unlock_panel.cpp ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp)
target_include_directories(test_cheat_and_unlock_panel PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/gfx ${CMAKE_SOURCE_DIR}/src/launcher ${CMAKE_SOURCE_DIR}/src/runtime)
if(TARGET vj_launcher)
    target_link_libraries(test_cheat_and_unlock_panel PRIVATE vj_launcher vj_gfx vj_runtime)
endif()

add_executable(test_mcp_memory_watch test_mcp_memory_watch.cpp ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp)
target_include_directories(test_mcp_memory_watch PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/gfx ${CMAKE_SOURCE_DIR}/src/mcp ${CMAKE_SOURCE_DIR}/src/runtime)
if(TARGET vj_mcp)
    target_link_libraries(test_mcp_memory_watch PRIVATE vj_mcp vj_runtime vj_gfx)
endif()

add_executable(test_mcp_gx_inspector test_mcp_gx_inspector.cpp ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp)
target_include_directories(test_mcp_gx_inspector PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/gfx ${CMAKE_SOURCE_DIR}/src/mcp ${CMAKE_SOURCE_DIR}/src/runtime)
if(TARGET vj_mcp)
    target_link_libraries(test_mcp_gx_inspector PRIVATE vj_mcp vj_runtime vj_gfx)
endif()

add_executable(test_audio_pipeline
  test_audio_pipeline.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_audio_pipeline PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_audio_pipeline PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_comic_callout_localizer
  test_comic_callout_localizer.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_comic_callout_localizer PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_comic_callout_localizer PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_abi_types
  test_decomp_abi_types.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_abi_types PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_abi_types PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_camera_director
  test_decomp_camera_director.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_camera_director PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_camera_director PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_dispatch_registry
  test_decomp_dispatch_registry.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_dispatch_registry PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_dispatch_registry PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_effect_particles
  test_decomp_effect_particles.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_effect_particles PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_effect_particles PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_gx_matrix_hooks
  test_decomp_gx_matrix_hooks.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_gx_matrix_hooks PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_gx_matrix_hooks PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_math_mtx
  test_decomp_math_mtx.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_math_mtx PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_math_mtx PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_shop_progression
  test_decomp_shop_progression.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_shop_progression PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_shop_progression PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_stage_fsm
  test_decomp_stage_fsm.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_stage_fsm PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_stage_fsm PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_title_fsm
  test_decomp_title_fsm.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_title_fsm PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_title_fsm PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_vfx_combat_sim
  test_decomp_vfx_combat_sim.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_vfx_combat_sim PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_vfx_combat_sim PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_gfx_postprocess_pipeline
  test_gfx_postprocess_pipeline.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_gfx_postprocess_pipeline PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_gfx_postprocess_pipeline PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_hd_assets_bridge
  test_hd_assets_bridge.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_hd_assets_bridge PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_hd_assets_bridge PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_hle_subsystem_bridge
  test_hle_subsystem_bridge.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_hle_subsystem_bridge PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_hle_subsystem_bridge PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_l10n_pipeline
  test_l10n_pipeline.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_l10n_pipeline PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_l10n_pipeline PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_launcher_subpanels_bridge
  test_launcher_subpanels_bridge.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_launcher_subpanels_bridge PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_launcher_subpanels_bridge PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_mcp_extended_dispatcher
  test_mcp_extended_dispatcher.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_mcp_extended_dispatcher PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_mcp_extended_dispatcher PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_mod_loader
  test_mod_loader.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_mod_loader PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_mod_loader PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_ppc_exec_bridge
  test_ppc_exec_bridge.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_ppc_exec_bridge PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_ppc_exec_bridge PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_save_and_card_bridge
  test_save_and_card_bridge.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_save_and_card_bridge PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_save_and_card_bridge PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_tas_and_capture_bridge
  test_tas_and_capture_bridge.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_tas_and_capture_bridge PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_tas_and_capture_bridge PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_wave2_full_pipeline_e2e
  test_wave2_full_pipeline_e2e.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_wave2_full_pipeline_e2e PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_wave2_full_pipeline_e2e PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_audio_vfx_sync
  test_audio_vfx_sync.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_audio_vfx_sync PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_audio_vfx_sync PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_gameplay_coordinator
  test_decomp_gameplay_coordinator.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_gameplay_coordinator PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_gameplay_coordinator PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_gx_render_coordinator
  test_gx_render_coordinator.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_gx_render_coordinator PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_gx_render_coordinator PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_iso_fst_mod_vfs
  test_iso_fst_mod_vfs.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_iso_fst_mod_vfs PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_iso_fst_mod_vfs PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_launcher_profile_manager
  test_launcher_profile_manager.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_launcher_profile_manager PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_launcher_profile_manager PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_live_overlay_coordinator
  test_live_overlay_coordinator.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_live_overlay_coordinator PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_live_overlay_coordinator PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_live_runtime_coordinator
  test_live_runtime_coordinator.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_live_runtime_coordinator PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_live_runtime_coordinator PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_mcp_unified_router
  test_mcp_unified_router.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_mcp_unified_router PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_mcp_unified_router PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_savestate_verifier
  test_savestate_verifier.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_savestate_verifier PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_savestate_verifier PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_wave3_full_coordinators_e2e
  test_wave3_full_coordinators_e2e.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_wave3_full_coordinators_e2e PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_wave3_full_coordinators_e2e PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_bkr_sbb_stream_sequencer
  test_bkr_sbb_stream_sequencer.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_bkr_sbb_stream_sequencer PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_bkr_sbb_stream_sequencer PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_card_multislot_broker
  test_card_multislot_broker.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_card_multislot_broker PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_card_multislot_broker PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_cel_aa_compositor
  test_cel_aa_compositor.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_cel_aa_compositor PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_cel_aa_compositor PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_comic_bubble_fitter
  test_comic_bubble_fitter.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_comic_bubble_fitter PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_comic_bubble_fitter PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_comic_typography_engine
  test_comic_typography_engine.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_comic_typography_engine PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_comic_typography_engine PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_boss_ai_act1
  test_decomp_boss_ai_act1.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_boss_ai_act1 PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_boss_ai_act1 PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_boss_ai_act2
  test_decomp_boss_ai_act2.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_boss_ai_act2 PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_boss_ai_act2 PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_collision_solver
  test_decomp_collision_solver.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_collision_solver PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_collision_solver PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_enemy_dodge_ai
  test_decomp_enemy_dodge_ai.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_enemy_dodge_ai PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_enemy_dodge_ai PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_hero_variants
  test_decomp_hero_variants.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_hero_variants PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_hero_variants PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_player_combat_moves
  test_decomp_player_combat_moves.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_player_combat_moves PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_player_combat_moves PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_sdk_math_bridge
  test_decomp_sdk_math_bridge.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_sdk_math_bridge PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_sdk_math_bridge PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_stage_gimmicks
  test_decomp_stage_gimmicks.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_stage_gimmicks PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_stage_gimmicks PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_unlocks_and_extras
  test_decomp_unlocks_and_extras.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_unlocks_and_extras PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_unlocks_and_extras PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_vfx_economy
  test_decomp_vfx_economy.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_vfx_economy PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_vfx_economy PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_dsp_adpcm_decoder
  test_dsp_adpcm_decoder.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_dsp_adpcm_decoder PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_dsp_adpcm_decoder PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_eff_dat_resource_indexer
  test_eff_dat_resource_indexer.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_eff_dat_resource_indexer PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_eff_dat_resource_indexer PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_exi_rtc_sram_bus
  test_exi_rtc_sram_bus.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_exi_rtc_sram_bus PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_exi_rtc_sram_bus PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_gc_text_hook_sanitizer
  test_gc_text_hook_sanitizer.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_gc_text_hook_sanitizer PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_gc_text_hook_sanitizer PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_gx_efb_fog_state
  test_gx_efb_fog_state.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_gx_efb_fog_state PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_gx_efb_fog_state PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_gx_indirect_tex_pass
  test_gx_indirect_tex_pass.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_gx_indirect_tex_pass PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_gx_indirect_tex_pass PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_h4m_av_sync_clock
  test_h4m_av_sync_clock.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_h4m_av_sync_clock PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_h4m_av_sync_clock PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_hd_tex_hasher
  test_hd_tex_hasher.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_hd_tex_hasher PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_hd_tex_hasher PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_hle_abi_edge_matrix
  test_hle_abi_edge_matrix.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_hle_abi_edge_matrix PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_hle_abi_edge_matrix PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_launcher_mod_preview_model
  test_launcher_mod_preview_model.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_launcher_mod_preview_model PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_launcher_mod_preview_model PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_launcher_region_validator
  test_launcher_region_validator.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_launcher_region_validator PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_launcher_region_validator PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_locale_hot_reloader
  test_locale_hot_reloader.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_locale_hot_reloader PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_locale_hot_reloader PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_mcp_script_runner
  test_mcp_script_runner.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_mcp_script_runner PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_mcp_script_runner PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_mcp_struct_inspector
  test_mcp_struct_inspector.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_mcp_struct_inspector PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_mcp_struct_inspector PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_mem_arena_mmu_guard
  test_mem_arena_mmu_guard.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_mem_arena_mmu_guard PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_mem_arena_mmu_guard PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_os_thread_scheduler
  test_os_thread_scheduler.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_os_thread_scheduler PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_os_thread_scheduler PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_ppc_ps_semantics
  test_ppc_ps_semantics.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_ppc_ps_semantics PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_ppc_ps_semantics PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_present_latency_monitor
  test_present_latency_monitor.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_present_latency_monitor PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_present_latency_monitor PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_runtime_host_coordinator_wiring
  test_runtime_host_coordinator_wiring.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_runtime_host_coordinator_wiring PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_runtime_host_coordinator_wiring PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_si_pad_controller
  test_si_pad_controller.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_si_pad_controller PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_si_pad_controller PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_tev_shader_cache
  test_tev_shader_cache.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_tev_shader_cache PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_tev_shader_cache PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_vfx_screentone_pass
  test_vfx_screentone_pass.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_vfx_screentone_pass PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_vfx_screentone_pass PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_widescreen_scissor_guard
  test_widescreen_scissor_guard.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_widescreen_scissor_guard PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_widescreen_scissor_guard PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_audio_latency_tuner
  test_audio_latency_tuner.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_audio_latency_tuner PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_audio_latency_tuner PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_ax_aux_reverb_dsp
  test_ax_aux_reverb_dsp.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_ax_aux_reverb_dsp PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_ax_aux_reverb_dsp PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_ax_voice_envelope_lpf
  test_ax_voice_envelope_lpf.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_ax_voice_envelope_lpf PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_ax_voice_envelope_lpf PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_color_lut_grading
  test_color_lut_grading.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_color_lut_grading PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_color_lut_grading PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_crash_minidump_sanitizer
  test_crash_minidump_sanitizer.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_crash_minidump_sanitizer PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_crash_minidump_sanitizer PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_credits_roll_localizer
  test_credits_roll_localizer.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_credits_roll_localizer PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_credits_roll_localizer PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_d3d11_state_block_pool
  test_d3d11_state_block_pool.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_d3d11_state_block_pool PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_d3d11_state_block_pool PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_anim_state_blender
  test_decomp_anim_state_blender.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_anim_state_blender PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_anim_state_blender PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_checkpoint_save_codec
  test_decomp_checkpoint_save_codec.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_checkpoint_save_codec PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_checkpoint_save_codec PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_cutscene_director
  test_decomp_cutscene_director.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_cutscene_director PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_cutscene_director PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_entity_pool
  test_decomp_entity_pool.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_entity_pool PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_entity_pool PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_hud_meter_model
  test_decomp_hud_meter_model.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_hud_meter_model PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_hud_meter_model PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_sound_trigger_router
  test_decomp_sound_trigger_router.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_sound_trigger_router PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_sound_trigger_router PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_stage1_theater
  test_decomp_stage1_theater.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_stage1_theater PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_stage1_theater PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_stage2_castle
  test_decomp_stage2_castle.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_stage2_castle PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_stage2_castle PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_stage3_undersea
  test_decomp_stage3_undersea.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_stage3_undersea PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_stage3_undersea PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_stage4_escape
  test_decomp_stage4_escape.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_stage4_escape PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_stage4_escape PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_stage5_thunder
  test_decomp_stage5_thunder.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_stage5_thunder PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_stage5_thunder PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_stage6_gauntlet
  test_decomp_stage6_gauntlet.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_stage6_gauntlet PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_stage6_gauntlet PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_stage7_finale
  test_decomp_stage7_finale.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_stage7_finale PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_stage7_finale PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_dialogue_choice_menu_layout
  test_dialogue_choice_menu_layout.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_dialogue_choice_menu_layout PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_dialogue_choice_menu_layout PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_display_hdr_tonemap
  test_display_hdr_tonemap.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_display_hdr_tonemap PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_display_hdr_tonemap PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_dvd_stream_scheduler
  test_dvd_stream_scheduler.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_dvd_stream_scheduler PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_dvd_stream_scheduler PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_gc_banner_bnr_parser
  test_gc_banner_bnr_parser.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_gc_banner_bnr_parser PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_gc_banner_bnr_parser PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_gx_cp_vertex_loader
  test_gx_cp_vertex_loader.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_gx_cp_vertex_loader PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_gx_cp_vertex_loader PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_gx_display_list_decoder
  test_gx_display_list_decoder.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_gx_display_list_decoder PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_gx_display_list_decoder PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_gx_pe_zcomp_blender
  test_gx_pe_zcomp_blender.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_gx_pe_zcomp_blender PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_gx_pe_zcomp_blender PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_gx_vertex_fmt_cache
  test_gx_vertex_fmt_cache.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_gx_vertex_fmt_cache PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_gx_vertex_fmt_cache PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_gx_xf_lighting_mtx
  test_gx_xf_lighting_mtx.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_gx_xf_lighting_mtx PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_gx_xf_lighting_mtx PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_h4m_audio_adpcm_stream
  test_h4m_audio_adpcm_stream.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_h4m_audio_adpcm_stream PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_h4m_audio_adpcm_stream PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_h4m_yuv_planar_decoder
  test_h4m_yuv_planar_decoder.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_h4m_yuv_planar_decoder PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_h4m_yuv_planar_decoder PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_host_lifecycle_supervisor
  test_host_lifecycle_supervisor.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_host_lifecycle_supervisor PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_host_lifecycle_supervisor PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_input_macro_combo_binder
  test_input_macro_combo_binder.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_input_macro_combo_binder PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_input_macro_combo_binder PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_iso_gcm_disc_verifier
  test_iso_gcm_disc_verifier.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_iso_gcm_disc_verifier PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_iso_gcm_disc_verifier PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_l10n_atlas_batch_renderer
  test_l10n_atlas_batch_renderer.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_l10n_atlas_batch_renderer PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_l10n_atlas_batch_renderer PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_launcher_accessibility_panel
  test_launcher_accessibility_panel.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_launcher_accessibility_panel PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_launcher_accessibility_panel PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_launcher_dpi_layout_solver
  test_launcher_dpi_layout_solver.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_launcher_dpi_layout_solver PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_launcher_dpi_layout_solver PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_launcher_first_run_wizard
  test_launcher_first_run_wizard.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_launcher_first_run_wizard PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_launcher_first_run_wizard PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_launcher_gfx_diag_panel
  test_launcher_gfx_diag_panel.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_launcher_gfx_diag_panel PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_launcher_gfx_diag_panel PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_launcher_keyboard_hints
  test_launcher_keyboard_hints.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_launcher_keyboard_hints PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_launcher_keyboard_hints PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_launcher_save_slot_panel
  test_launcher_save_slot_panel.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_launcher_save_slot_panel PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_launcher_save_slot_panel PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_mcp_batch_stdio_harness
  test_mcp_batch_stdio_harness.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_mcp_batch_stdio_harness PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_mcp_batch_stdio_harness PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_mcp_breakpoint_engine
  test_mcp_breakpoint_engine.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_mcp_breakpoint_engine PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_mcp_breakpoint_engine PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_mcp_frame_profiler_trace
  test_mcp_frame_profiler_trace.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_mcp_frame_profiler_trace PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_mcp_frame_profiler_trace PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_mcp_gx_draw_capturer
  test_mcp_gx_draw_capturer.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_mcp_gx_draw_capturer PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_mcp_gx_draw_capturer PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_mcp_l10n_live_debugger
  test_mcp_l10n_live_debugger.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_mcp_l10n_live_debugger PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_mcp_l10n_live_debugger PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_mod_rel_hotpatch_engine
  test_mod_rel_hotpatch_engine.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_mod_rel_hotpatch_engine PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_mod_rel_hotpatch_engine PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_motion_blur_afterimage
  test_motion_blur_afterimage.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_motion_blur_afterimage PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_motion_blur_afterimage PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_os_cache_coherency
  test_os_cache_coherency.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_os_cache_coherency PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_os_cache_coherency PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_os_exception_context
  test_os_exception_context.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_os_exception_context PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_os_exception_context PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_os_stopwatch_rtc
  test_os_stopwatch_rtc.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_os_stopwatch_rtc PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_os_stopwatch_rtc PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_ppc_alu_branch_interp
  test_ppc_alu_branch_interp.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_ppc_alu_branch_interp PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_ppc_alu_branch_interp PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_ppc_fp_fpu_ieee
  test_ppc_fp_fpu_ieee.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_ppc_fp_fpu_ieee PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_ppc_fp_fpu_ieee PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_ppc_ir_ssa_builder
  test_ppc_ir_ssa_builder.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_ppc_ir_ssa_builder PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_ppc_ir_ssa_builder PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_ppc_x64_emit_planner
  test_ppc_x64_emit_planner.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_ppc_x64_emit_planner PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_ppc_x64_emit_planner PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_savestate_delta_compress
  test_savestate_delta_compress.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_savestate_delta_compress PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_savestate_delta_compress PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_screenshot_png_bmp_writer
  test_screenshot_png_bmp_writer.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_screenshot_png_bmp_writer PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_screenshot_png_bmp_writer PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_shadow_projection_pass
  test_shadow_projection_pass.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_shadow_projection_pass PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_shadow_projection_pass PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_subtitle_timeline_sync
  test_subtitle_timeline_sync.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_subtitle_timeline_sync PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_subtitle_timeline_sync PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_synctrl_midi_synth
  test_synctrl_midi_synth.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_synctrl_midi_synth PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_synctrl_midi_synth PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_tas_movie_dtm_codec
  test_tas_movie_dtm_codec.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_tas_movie_dtm_codec PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_tas_movie_dtm_codec PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_tpl_mip_atlas_unpacker
  test_tpl_mip_atlas_unpacker.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_tpl_mip_atlas_unpacker PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_tpl_mip_atlas_unpacker PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_upscale_sharpness_filter
  test_upscale_sharpness_filter.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_upscale_sharpness_filter PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_upscale_sharpness_filter PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_vulkan_pipeline_cache_io
  test_vulkan_pipeline_cache_io.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_vulkan_pipeline_cache_io PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_vulkan_pipeline_cache_io PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_wave4_step1_runtime_mcp_e2e
  test_wave4_step1_runtime_mcp_e2e.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_wave4_step1_runtime_mcp_e2e PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_wave4_step1_runtime_mcp_e2e PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_wave4_step2_gameplay_gfx_e2e
  test_wave4_step2_gameplay_gfx_e2e.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_wave4_step2_gameplay_gfx_e2e PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_wave4_step2_gameplay_gfx_e2e PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_config_schema_migrator
  test_config_schema_migrator.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_config_schema_migrator PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_config_schema_migrator PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_crash_telemetry_reporter
  test_crash_telemetry_reporter.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_crash_telemetry_reporter PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_crash_telemetry_reporter PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_ai_director_pacing
  test_decomp_ai_director_pacing.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_ai_director_pacing PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_ai_director_pacing PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_boss_frame_data_table
  test_decomp_boss_frame_data_table.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_boss_frame_data_table PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_boss_frame_data_table PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_camera_cinematics_mgr
  test_decomp_camera_cinematics_mgr.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_camera_cinematics_mgr PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_camera_cinematics_mgr PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_campaign_runner
  test_decomp_campaign_runner.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_campaign_runner PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_campaign_runner PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_combat_engine_full
  test_decomp_combat_engine_full.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_combat_engine_full PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_combat_engine_full PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_destructible_props_fsm
  test_decomp_destructible_props_fsm.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_destructible_props_fsm PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_destructible_props_fsm PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_fst_stage_loader
  test_decomp_fst_stage_loader.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_fst_stage_loader PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_fst_stage_loader PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_hero_alastor_devil_fx
  test_decomp_hero_alastor_devil_fx.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_hero_alastor_devil_fx PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_hero_alastor_devil_fx PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_hero_captain_blue_fx
  test_decomp_hero_captain_blue_fx.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_hero_captain_blue_fx PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_hero_captain_blue_fx PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_hero_silvia_replay_fx
  test_decomp_hero_silvia_replay_fx.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_hero_silvia_replay_fx PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_hero_silvia_replay_fx PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_input_buffer_grace
  test_decomp_input_buffer_grace.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_input_buffer_grace PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_input_buffer_grace PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_six_machine_shmup
  test_decomp_six_machine_shmup.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_six_machine_shmup PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_six_machine_shmup PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_slot_bonus_gamble
  test_decomp_slot_bonus_gamble.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_slot_bonus_gamble PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_slot_bonus_gamble PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_speedrun_split_tracker
  test_decomp_speedrun_split_tracker.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_speedrun_split_tracker PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_speedrun_split_tracker PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_sweet_mode_rules
  test_decomp_sweet_mode_rules.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_sweet_mode_rules PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_sweet_mode_rules PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_decomp_vwatch_ability_tree
  test_decomp_vwatch_ability_tree.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_decomp_vwatch_ability_tree PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_decomp_vwatch_ability_tree PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_gx_pixel_fmt_transcoder
  test_gx_pixel_fmt_transcoder.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_gx_pixel_fmt_transcoder PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_gx_pixel_fmt_transcoder PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_host_audio_master_adapter
  test_host_audio_master_adapter.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_host_audio_master_adapter PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_host_audio_master_adapter PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_host_coordinator_adapter
  test_host_coordinator_adapter.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_host_coordinator_adapter PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_host_coordinator_adapter PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_host_d3d11_pass_library
  test_host_d3d11_pass_library.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_host_d3d11_pass_library PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_host_d3d11_pass_library PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_host_gfx_frame_adapter
  test_host_gfx_frame_adapter.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_host_gfx_frame_adapter PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_host_gfx_frame_adapter PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_host_h4m_fmv_adapter
  test_host_h4m_fmv_adapter.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_host_h4m_fmv_adapter PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_host_h4m_fmv_adapter PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_host_hle_dispatch_adapter
  test_host_hle_dispatch_adapter.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_host_hle_dispatch_adapter PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_host_hle_dispatch_adapter PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_host_input_ergonomics_adapter
  test_host_input_ergonomics_adapter.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_host_input_ergonomics_adapter PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_host_input_ergonomics_adapter PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_host_l10n_render_adapter
  test_host_l10n_render_adapter.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_host_l10n_render_adapter PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_host_l10n_render_adapter PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_host_launcher_master_model
  test_host_launcher_master_model.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_host_launcher_master_model PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_host_launcher_master_model PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_host_mcp_master_adapter
  test_host_mcp_master_adapter.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_host_mcp_master_adapter PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_host_mcp_master_adapter PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_host_tev_shader_compiler
  test_host_tev_shader_compiler.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_host_tev_shader_compiler PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_host_tev_shader_compiler PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_host_vulkan_pass_library
  test_host_vulkan_pass_library.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_host_vulkan_pass_library PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_host_vulkan_pass_library PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_l10n_memory_text_scanner
  test_l10n_memory_text_scanner.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_l10n_memory_text_scanner PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_l10n_memory_text_scanner PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_l10n_plural_gender_fmt
  test_l10n_plural_gender_fmt.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_l10n_plural_gender_fmt PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_l10n_plural_gender_fmt PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_launcher_static_gdi_painters
  test_launcher_static_gdi_painters.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_launcher_static_gdi_painters PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_launcher_static_gdi_painters PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_lift_game_boot_title_fsm
  test_lift_game_boot_title_fsm.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_lift_game_boot_title_fsm PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_lift_game_boot_title_fsm PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_lift_game_camera_widescreen
  test_lift_game_camera_widescreen.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_lift_game_camera_widescreen PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_lift_game_camera_widescreen PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_lift_game_main_loop_fibers
  test_lift_game_main_loop_fibers.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_lift_game_main_loop_fibers PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_lift_game_main_loop_fibers PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_lift_game_pad_rumble_hooks
  test_lift_game_pad_rumble_hooks.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_lift_game_pad_rumble_hooks PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_lift_game_pad_rumble_hooks PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_lift_game_vfx_shader_hooks
  test_lift_game_vfx_shader_hooks.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_lift_game_vfx_shader_hooks PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_lift_game_vfx_shader_hooks PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_lift_master_catalog
  test_lift_master_catalog.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_lift_master_catalog PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_lift_master_catalog PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_lift_sdk_ax_audio
  test_lift_sdk_ax_audio.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_lift_sdk_ax_audio PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_lift_sdk_ax_audio PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_lift_sdk_card_subsystem
  test_lift_sdk_card_subsystem.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_lift_sdk_card_subsystem PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_lift_sdk_card_subsystem PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_lift_sdk_dsp_mix_reverb
  test_lift_sdk_dsp_mix_reverb.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_lift_sdk_dsp_mix_reverb PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_lift_sdk_dsp_mix_reverb PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_lift_sdk_dvd_vfs
  test_lift_sdk_dvd_vfs.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_lift_sdk_dvd_vfs PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_lift_sdk_dvd_vfs PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_lift_sdk_exi_si_pad
  test_lift_sdk_exi_si_pad.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_lift_sdk_exi_si_pad PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_lift_sdk_exi_si_pad PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_lift_sdk_gx_core
  test_lift_sdk_gx_core.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_lift_sdk_gx_core PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_lift_sdk_gx_core PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_lift_sdk_gx_pipeline
  test_lift_sdk_gx_pipeline.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_lift_sdk_gx_pipeline PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_lift_sdk_gx_pipeline PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_lift_sdk_hvqm4_proview
  test_lift_sdk_hvqm4_proview.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_lift_sdk_hvqm4_proview PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_lift_sdk_hvqm4_proview PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_lift_sdk_ieee_math_libc
  test_lift_sdk_ieee_math_libc.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_lift_sdk_ieee_math_libc PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_lift_sdk_ieee_math_libc PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_lift_sdk_mtx_vec_quat
  test_lift_sdk_mtx_vec_quat.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_lift_sdk_mtx_vec_quat PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_lift_sdk_mtx_vec_quat PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_lift_sdk_os_boot_font_rtc
  test_lift_sdk_os_boot_font_rtc.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_lift_sdk_os_boot_font_rtc PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_lift_sdk_os_boot_font_rtc PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_lift_sdk_os_memory_cache
  test_lift_sdk_os_memory_cache.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_lift_sdk_os_memory_cache PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_lift_sdk_os_memory_cache PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_lift_sdk_os_threads
  test_lift_sdk_os_threads.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_lift_sdk_os_threads PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_lift_sdk_os_threads PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_lift_sdk_syn_seq_axart
  test_lift_sdk_syn_seq_axart.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_lift_sdk_syn_seq_axart PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_lift_sdk_syn_seq_axart PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_mcp_regression_runner_cli
  test_mcp_regression_runner_cli.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_mcp_regression_runner_cli PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_mcp_regression_runner_cli PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_tas_savestate_rewind_mgr
  test_tas_savestate_rewind_mgr.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_tas_savestate_rewind_mgr PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_tas_savestate_rewind_mgr PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_wave5_heavy_gfx_l10n_e2e
  test_wave5_heavy_gfx_l10n_e2e.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_wave5_heavy_gfx_l10n_e2e PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_wave5_heavy_gfx_l10n_e2e PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_wave5_heavy_sdk_lift_e2e
  test_wave5_heavy_sdk_lift_e2e.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_wave5_heavy_sdk_lift_e2e PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_wave5_heavy_sdk_lift_e2e PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_lift_sdk_ax_prof_synth_deep
  test_lift_sdk_ax_prof_synth_deep.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_lift_sdk_ax_prof_synth_deep PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_lift_sdk_ax_prof_synth_deep PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_lift_sdk_card_advanced
  test_lift_sdk_card_advanced.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_lift_sdk_card_advanced PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_lift_sdk_card_advanced PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_lift_sdk_dvd_extended
  test_lift_sdk_dvd_extended.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_lift_sdk_dvd_extended PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_lift_sdk_dvd_extended PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_lift_sdk_gx_perf_pixel_stubs
  test_lift_sdk_gx_perf_pixel_stubs.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_lift_sdk_gx_perf_pixel_stubs PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_lift_sdk_gx_perf_pixel_stubs PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_lift_sdk_ppc_arch_debugger
  test_lift_sdk_ppc_arch_debugger.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_lift_sdk_ppc_arch_debugger PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_lift_sdk_ppc_arch_debugger PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_lift_sdk_vi_video_out
  test_lift_sdk_vi_video_out.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_lift_sdk_vi_video_out PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_lift_sdk_vi_video_out PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_prod_audio_vfx_wasapi_bridge
  test_prod_audio_vfx_wasapi_bridge.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_prod_audio_vfx_wasapi_bridge PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_prod_audio_vfx_wasapi_bridge PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_prod_dual_backend_orchestrator
  test_prod_dual_backend_orchestrator.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_prod_dual_backend_orchestrator PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_prod_dual_backend_orchestrator PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_prod_gx_fifo_hardware_pipeline
  test_prod_gx_fifo_hardware_pipeline.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_prod_gx_fifo_hardware_pipeline PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_prod_gx_fifo_hardware_pipeline PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_prod_h4m_cutscene_theater
  test_prod_h4m_cutscene_theater.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_prod_h4m_cutscene_theater PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_prod_h4m_cutscene_theater PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_prod_input_macro_pad_bridge
  test_prod_input_macro_pad_bridge.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_prod_input_macro_pad_bridge PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_prod_input_macro_pad_bridge PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_prod_l10n_live_hud_router
  test_prod_l10n_live_hud_router.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_prod_l10n_live_hud_router PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_prod_l10n_live_hud_router PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_prod_launcher_settings_bridge
  test_prod_launcher_settings_bridge.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_prod_launcher_settings_bridge PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_prod_launcher_settings_bridge PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_prod_master_integration_hub
  test_prod_master_integration_hub.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_prod_master_integration_hub PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_prod_master_integration_hub PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_prod_mcp_live_session_supervisor
  test_prod_mcp_live_session_supervisor.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_prod_mcp_live_session_supervisor PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_prod_mcp_live_session_supervisor PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_prod_ppc_hle_dispatcher
  test_prod_ppc_hle_dispatcher.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_prod_ppc_hle_dispatcher PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_prod_ppc_hle_dispatcher PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_prod_ppc_jit_block_pipeline
  test_prod_ppc_jit_block_pipeline.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_prod_ppc_jit_block_pipeline PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_prod_ppc_jit_block_pipeline PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_prod_runtime_boot_pipeline
  test_prod_runtime_boot_pipeline.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_prod_runtime_boot_pipeline PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_prod_runtime_boot_pipeline PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_prod_save_card_recovery_host
  test_prod_save_card_recovery_host.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_prod_save_card_recovery_host PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_prod_save_card_recovery_host PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_prod_telemetry_crash_guard
  test_prod_telemetry_crash_guard.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_prod_telemetry_crash_guard PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_prod_telemetry_crash_guard PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_prod_vfs_mod_hotpatch_host
  test_prod_vfs_mod_hotpatch_host.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_prod_vfs_mod_hotpatch_host PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_prod_vfs_mod_hotpatch_host PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_prod_widescreen_fx_compositor
  test_prod_widescreen_fx_compositor.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_prod_widescreen_fx_compositor PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_prod_widescreen_fx_compositor PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_wave6_heavy_campaign_end_to_end
  test_wave6_heavy_campaign_end_to_end.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_wave6_heavy_campaign_end_to_end PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_wave6_heavy_campaign_end_to_end PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_wave6_heavy_gfx_vfx_parity_e2e
  test_wave6_heavy_gfx_vfx_parity_e2e.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_wave6_heavy_gfx_vfx_parity_e2e PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_wave6_heavy_gfx_vfx_parity_e2e PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_wave6_heavy_runtime_host_e2e
  test_wave6_heavy_runtime_host_e2e.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_wave6_heavy_runtime_host_e2e PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_wave6_heavy_runtime_host_e2e PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_recomp_cam_gx_pad_sys
  test_recomp_cam_gx_pad_sys.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_recomp_cam_gx_pad_sys PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_recomp_cam_gx_pad_sys PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_recomp_combat_vfx_bosses
  test_recomp_combat_vfx_bosses.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_recomp_combat_vfx_bosses PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_recomp_combat_vfx_bosses PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_recomp_core_sys_fibers
  test_recomp_core_sys_fibers.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_recomp_core_sys_fibers PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_recomp_core_sys_fibers PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_w7_comic_gpu_text_compositor
  test_w7_comic_gpu_text_compositor.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_w7_comic_gpu_text_compositor PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_w7_comic_gpu_text_compositor PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_w7_live_gfx_parity_driver
  test_w7_live_gfx_parity_driver.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_w7_live_gfx_parity_driver PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_w7_live_gfx_parity_driver PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_w7_runtime_live_wiring_hub
  test_w7_runtime_live_wiring_hub.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_w7_runtime_live_wiring_hub PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_w7_runtime_live_wiring_hub PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_w7_win32_launcher_shell
  test_w7_win32_launcher_shell.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_w7_win32_launcher_shell PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_w7_win32_launcher_shell PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_v3_film_grain_widescreen
  test_v3_film_grain_widescreen.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_v3_film_grain_widescreen PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_v3_film_grain_widescreen PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_v3_live_combat_l10n_bridge
  test_v3_live_combat_l10n_bridge.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_v3_live_combat_l10n_bridge PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_v3_live_combat_l10n_bridge PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_v3_playability_input_audio_guard
  test_v3_playability_input_audio_guard.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_v3_playability_input_audio_guard PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_v3_playability_input_audio_guard PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_v6_active_vfx_compositor
  test_v6_active_vfx_compositor.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_v6_active_vfx_compositor PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_v6_active_vfx_compositor PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_v6_desktop_input_profiles
  test_v6_desktop_input_profiles.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_v6_desktop_input_profiles PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_v6_desktop_input_profiles PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_v6_fiber_dvd_watchdog
  test_v6_fiber_dvd_watchdog.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_v6_fiber_dvd_watchdog PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_v6_fiber_dvd_watchdog PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_v6_live_host_bridge
  test_v6_live_host_bridge.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_v6_live_host_bridge PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_v6_live_host_bridge PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_v6_toon_ramp_parity_verifier
  test_v6_toon_ramp_parity_verifier.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_v6_toon_ramp_parity_verifier PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_v6_toon_ramp_parity_verifier PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_v6_widescreen_camera_guard
  test_v6_widescreen_camera_guard.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_v6_widescreen_camera_guard PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_v6_widescreen_camera_guard PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_recomp_v7_ax_dvd_stream
  test_recomp_v7_ax_dvd_stream.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_recomp_v7_ax_dvd_stream PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_recomp_v7_ax_dvd_stream PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_recomp_v7_gx_mtx_lighting
  test_recomp_v7_gx_mtx_lighting.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_recomp_v7_gx_mtx_lighting PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_recomp_v7_gx_mtx_lighting PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_recomp_v7_stage_vfx_cam
  test_recomp_v7_stage_vfx_cam.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_recomp_v7_stage_vfx_cam PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_recomp_v7_stage_vfx_cam PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_v7_dual_backend_render_pack
  test_v7_dual_backend_render_pack.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_v7_dual_backend_render_pack PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_v7_dual_backend_render_pack PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_v7_frame_pacer_sync
  test_v7_frame_pacer_sync.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_v7_frame_pacer_sync PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_v7_frame_pacer_sync PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_v7_live_runtime_wiring_pack
  test_v7_live_runtime_wiring_pack.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_v7_live_runtime_wiring_pack PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_v7_live_runtime_wiring_pack PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_v7_live_subtitle_engine
  test_v7_live_subtitle_engine.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_v7_live_subtitle_engine PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_v7_live_subtitle_engine PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_v7_quick_savestate_mgr
  test_v7_quick_savestate_mgr.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_v7_quick_savestate_mgr PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_v7_quick_savestate_mgr PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_recomp_v8_boss_enemy_ai
  test_recomp_v8_boss_enemy_ai.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_recomp_v8_boss_enemy_ai PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_recomp_v8_boss_enemy_ai PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_recomp_v8_pad_card_exi
  test_recomp_v8_pad_card_exi.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_recomp_v8_pad_card_exi PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_recomp_v8_pad_card_exi PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_recomp_v8_player_vwatch_fsm
  test_recomp_v8_player_vwatch_fsm.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_recomp_v8_player_vwatch_fsm PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_recomp_v8_player_vwatch_fsm PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_v8_audio_ring_resiliency
  test_v8_audio_ring_resiliency.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_v8_audio_ring_resiliency PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_v8_audio_ring_resiliency PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_v8_comic_bubble_atlas
  test_v8_comic_bubble_atlas.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_v8_comic_bubble_atlas PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_v8_comic_bubble_atlas PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_v8_launcher_settings_model
  test_v8_launcher_settings_model.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_v8_launcher_settings_model PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_v8_launcher_settings_model PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_v8_region_iso_adapter
  test_v8_region_iso_adapter.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_v8_region_iso_adapter PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_v8_region_iso_adapter PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_v8_shader_uniform_bridge
  test_v8_shader_uniform_bridge.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_v8_shader_uniform_bridge PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_v8_shader_uniform_bridge PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_recomp_v9_master_dispatch
  test_recomp_v9_master_dispatch.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_recomp_v9_master_dispatch PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_recomp_v9_master_dispatch PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_v9_desktop_playability_controller
  test_v9_desktop_playability_controller.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_v9_desktop_playability_controller PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_v9_desktop_playability_controller PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_v9_final_render_facade
  test_v9_final_render_facade.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_v9_final_render_facade PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_v9_final_render_facade PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_v9_pause_quick_menu
  test_v9_pause_quick_menu.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_v9_pause_quick_menu PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_v9_pause_quick_menu PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_v9_soak_telemetry_recorder
  test_v9_soak_telemetry_recorder.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_v9_soak_telemetry_recorder PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_v9_soak_telemetry_recorder PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_v10_host_cli_binder
  test_v10_host_cli_binder.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_v10_host_cli_binder PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_v10_host_cli_binder PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_recomp_v11_hot_gx_vtx_batch
  test_recomp_v11_hot_gx_vtx_batch.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_recomp_v11_hot_gx_vtx_batch PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_recomp_v11_hot_gx_vtx_batch PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_recomp_v11_hot_hvqm4_yuv
  test_recomp_v11_hot_hvqm4_yuv.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_recomp_v11_hot_hvqm4_yuv PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_recomp_v11_hot_hvqm4_yuv PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_recomp_v11_hot_mem_lzs
  test_recomp_v11_hot_mem_lzs.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_recomp_v11_hot_mem_lzs PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_recomp_v11_hot_mem_lzs PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_recomp_v11_hot_mtx_vec_quat
  test_recomp_v11_hot_mtx_vec_quat.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_recomp_v11_hot_mtx_vec_quat PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_recomp_v11_hot_mtx_vec_quat PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_v11_h4m_av_pacer
  test_v11_h4m_av_pacer.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_v11_h4m_av_pacer PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_v11_h4m_av_pacer PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_v11_hotspot_profiler
  test_v11_hotspot_profiler.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_v11_hotspot_profiler PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_v11_hotspot_profiler PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_v11_inplace_mes_tex_replacer
  test_v11_inplace_mes_tex_replacer.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_v11_inplace_mes_tex_replacer PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_v11_inplace_mes_tex_replacer PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_v11_vulkan_sync_guard
  test_v11_vulkan_sync_guard.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_v11_vulkan_sync_guard PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_v11_vulkan_sync_guard PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_v12_desktop_hud_hotkeys
  test_v12_desktop_hud_hotkeys.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_v12_desktop_hud_hotkeys PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_v12_desktop_hud_hotkeys PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_v12_vwatch_vfx_guard
  test_v12_vwatch_vfx_guard.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_v12_vwatch_vfx_guard PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_v12_vwatch_vfx_guard PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_v13_cleanroom_template_modules
  test_v13_cleanroom_template_modules.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_v13_cleanroom_template_modules PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_v13_cleanroom_template_modules PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_v13_vulkan_host_wiring
  test_v13_vulkan_host_wiring.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_v13_vulkan_host_wiring PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_v13_vulkan_host_wiring PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_v14_vulkan_desktop_e2e_wiring
  test_v14_vulkan_desktop_e2e_wiring.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_v14_vulkan_desktop_e2e_wiring PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_v14_vulkan_desktop_e2e_wiring PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_v15_aot_dispatch_runtime
  test_v15_aot_dispatch_runtime.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_v15_aot_dispatch_runtime PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_v15_aot_dispatch_runtime PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_v15_pc_hotspot_profiler
  test_v15_pc_hotspot_profiler.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_v15_pc_hotspot_profiler PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_v15_pc_hotspot_profiler PRIVATE ${_vj_dep})
  endif()
endforeach()

add_executable(test_v15_sdk_native_math_mem
  test_v15_sdk_native_math_mem.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/ngc_logger.cpp
)
target_include_directories(test_v15_sdk_native_math_mem PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/src/decompiled
  ${CMAKE_SOURCE_DIR}/src/gfx
  ${CMAKE_SOURCE_DIR}/src/l10n
  ${CMAKE_SOURCE_DIR}/src/launcher
  ${CMAKE_SOURCE_DIR}/src/mcp
  ${CMAKE_SOURCE_DIR}/src/runtime
)
foreach(_vj_dep IN ITEMS vj_runtime vj_gfx vj_l10n vj_launcher vj_mcp vj_decompiled)
  if(TARGET ${_vj_dep})
    target_link_libraries(test_v15_sdk_native_math_mem PRIVATE ${_vj_dep})
  endif()
endforeach()

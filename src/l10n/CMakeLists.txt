add_library(vj_l10n STATIC
    vj_l10n.hpp
    vj_l10n.cpp
    vj_overlay_tracker.hpp
    vj_overlay_tracker.cpp
    vj_dialogue_parser.hpp
    vj_dialogue_parser.cpp
    vj_ruby_furigana_stripper.hpp
    vj_ruby_furigana_stripper.cpp
    vj_l10n_pipeline.hpp
    vj_l10n_pipeline.cpp
    vj_comic_callout_localizer.hpp
    vj_comic_callout_localizer.cpp
    vj_live_overlay_coordinator.hpp
    vj_live_overlay_coordinator.cpp
    vj_comic_bubble_fitter.cpp
    vj_comic_bubble_fitter.hpp
    vj_comic_typography_engine.cpp
    vj_comic_typography_engine.hpp
    vj_gc_text_hook_sanitizer.cpp
    vj_gc_text_hook_sanitizer.hpp
    vj_locale_hot_reloader.cpp
    vj_locale_hot_reloader.hpp
    vj_credits_roll_localizer.cpp
    vj_credits_roll_localizer.hpp
    vj_dialogue_choice_menu_layout.cpp
    vj_dialogue_choice_menu_layout.hpp
    vj_l10n_atlas_batch_renderer.cpp
    vj_l10n_atlas_batch_renderer.hpp
    vj_subtitle_timeline_sync.cpp
    vj_subtitle_timeline_sync.hpp
    vj_host_l10n_render_adapter.cpp
    vj_host_l10n_render_adapter.hpp
    vj_l10n_memory_text_scanner.cpp
    vj_l10n_memory_text_scanner.hpp
    vj_l10n_plural_gender_fmt.cpp
    vj_l10n_plural_gender_fmt.hpp
    vj_prod_l10n_live_hud_router.cpp
    vj_prod_l10n_live_hud_router.hpp
    vj_w7_comic_gpu_text_compositor.cpp
    vj_w7_comic_gpu_text_compositor.hpp
    vj_v3_live_combat_l10n_bridge.cpp
    vj_v3_live_combat_l10n_bridge.hpp
    vj_v7_live_subtitle_engine.cpp
    vj_v7_live_subtitle_engine.hpp
    vj_v8_comic_bubble_atlas.cpp
    vj_v8_comic_bubble_atlas.hpp
    vj_v11_inplace_mes_tex_replacer.cpp
    vj_v11_inplace_mes_tex_replacer.hpp
)

target_compile_features(vj_l10n PUBLIC cxx_std_20)

target_include_directories(vj_l10n PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/src/gfx
)

if(MSVC)
    target_compile_options(vj_l10n PRIVATE /W4 /utf-8)
else()
    target_compile_options(vj_l10n PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(WIN32)
    target_link_libraries(vj_l10n PUBLIC user32 gdi32)
endif()

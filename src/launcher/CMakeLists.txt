add_library(vj_launcher STATIC
    vj_launcher_layout.hpp
    vj_launcher_window.hpp
    vj_launcher_window.cpp
    vj_controller_remap_model.hpp
    vj_controller_remap_model.cpp
    vj_cheat_and_unlock_panel.hpp
    vj_cheat_and_unlock_panel.cpp
    vj_launcher_subpanels_bridge.hpp
    vj_launcher_subpanels_bridge.cpp
    vj_launcher_profile_manager.hpp
    vj_launcher_profile_manager.cpp
    vj_launcher_mod_preview_model.cpp
    vj_launcher_mod_preview_model.hpp
    vj_launcher_region_validator.cpp
    vj_launcher_region_validator.hpp
    vj_launcher_accessibility_panel.cpp
    vj_launcher_accessibility_panel.hpp
    vj_launcher_dpi_layout_solver.cpp
    vj_launcher_dpi_layout_solver.hpp
    vj_launcher_first_run_wizard.cpp
    vj_launcher_first_run_wizard.hpp
    vj_launcher_gfx_diag_panel.cpp
    vj_launcher_gfx_diag_panel.hpp
    vj_launcher_keyboard_hints.cpp
    vj_launcher_keyboard_hints.hpp
    vj_launcher_save_slot_panel.cpp
    vj_launcher_save_slot_panel.hpp
    vj_host_launcher_master_model.cpp
    vj_host_launcher_master_model.hpp
    vj_launcher_static_gdi_painters.cpp
    vj_launcher_static_gdi_painters.hpp
    vj_prod_launcher_settings_bridge.cpp
    vj_prod_launcher_settings_bridge.hpp
    vj_w7_win32_launcher_shell.cpp
    vj_w7_win32_launcher_shell.hpp
    vj_v6_desktop_input_profiles.cpp
    vj_v6_desktop_input_profiles.hpp
    vj_v8_launcher_settings_model.cpp
    vj_v8_launcher_settings_model.hpp
    vj_v9_pause_quick_menu.cpp
    vj_v9_pause_quick_menu.hpp
    vj_v13_cleanroom_launcher_settings.cpp
    vj_v13_cleanroom_launcher_settings.hpp
)

target_compile_features(vj_launcher PUBLIC cxx_std_20)

target_include_directories(vj_launcher PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/gfx
    ${CMAKE_SOURCE_DIR}/src/runtime
)

if(MSVC)
    target_compile_options(vj_launcher PRIVATE /W4 /utf-8)
else()
    target_compile_options(vj_launcher PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(WIN32)
    target_link_libraries(vj_launcher PUBLIC
        user32
        gdi32
        comdlg32
        shell32
    )
endif()

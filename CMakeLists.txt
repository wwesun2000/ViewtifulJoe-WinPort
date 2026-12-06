cmake_minimum_required(VERSION 3.20)
project(ViewtifulJoe_WinPort LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    add_compile_options(/std:c++20 /utf-8 /bigobj /MP /W4)
    add_definitions(-DUNICODE -D_UNICODE -DNOMINMAX -DWIN32_LEAN_AND_MEAN)
endif()

include_directories(${CMAKE_CURRENT_SOURCE_DIR}/include)

add_library(ngc_config_path STATIC src/runtime/ngc_config_path.cpp)

# ---- Template baseline smoke target (kept from ngc-winport-template, do not remove) ----
add_executable(ngc_template_smoke
    tests/test_template_smoke.cpp
    src/runtime/ngc_logger.cpp
)
target_link_libraries(ngc_template_smoke PRIVATE ngc_config_path)
if(WIN32)
    target_link_libraries(ngc_template_smoke PRIVATE user32)
endif()

# ---- Per-role build areas (DEC-012) ----
# Each Swarm role owns the CMakeLists.txt inside its exclusive directory and
# defines its own targets there; the Orchestrator owns only this root file.
#   src/runtime/CMakeLists.txt  -> Recomp & Runtime  (vj_runtime static lib, vj_port executable)
#   src/mcp/CMakeLists.txt      -> Recomp & Runtime  (vj_mcp static lib)
#   src/gfx/CMakeLists.txt      -> GFX / L10n / Launcher (vj_gfx static lib)
#   src/l10n/CMakeLists.txt     -> GFX / L10n / Launcher (vj_l10n static lib)
#   src/launcher/CMakeLists.txt -> GFX / L10n / Launcher (vj_launcher static lib)
#   tests/vj/CMakeLists.txt     -> Audit / CI (vj_tests)
foreach(_vj_area IN ITEMS src/mcp src/gfx src/l10n src/launcher src/runtime src/decompiled tests/vj)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/${_vj_area}/CMakeLists.txt)
        add_subdirectory(${_vj_area})
    endif()
endforeach()

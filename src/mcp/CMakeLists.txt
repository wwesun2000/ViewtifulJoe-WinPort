add_library(vj_mcp STATIC
    vj_mcp_server.hpp
    vj_mcp_server.cpp
    vj_mcp_memory_watch.hpp
    vj_mcp_memory_watch.cpp
    vj_mcp_gx_inspector.hpp
    vj_mcp_gx_inspector.cpp
    vj_mcp_extended_dispatcher.hpp
    vj_mcp_extended_dispatcher.cpp
    vj_mcp_unified_router.hpp
    vj_mcp_unified_router.cpp
    vj_mcp_script_runner.cpp
    vj_mcp_script_runner.hpp
    vj_mcp_struct_inspector.cpp
    vj_mcp_struct_inspector.hpp
    vj_host_mcp_master_adapter.cpp
    vj_host_mcp_master_adapter.hpp
    vj_mcp_regression_runner_cli.cpp
    vj_mcp_regression_runner_cli.hpp
    vj_prod_mcp_live_session_supervisor.cpp
    vj_prod_mcp_live_session_supervisor.hpp
)

target_include_directories(vj_mcp PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/gfx
    ${CMAKE_SOURCE_DIR}/src/runtime
)

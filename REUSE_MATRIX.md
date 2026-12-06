# NGC WinPort Module Reuse Matrix (Verified Baseline: P.N.03 GPNE08)

Empirical classification based on hardcoded `0x80xxxxxx` address density and coupling observed in `PN03`:

## Layer A — 100% Generic Platform Core (0 Game Addresses -> Copy & Prefix-Rename)

| P.N.03 Source | Purpose | Notes for Next Game |
| :--- | :--- | :--- |
| `include/pn03_vulkan_minimal.hpp` | Standalone Vulkan 1.3 minimal header | Direct copy; zero external Vulkan SDK needed |
| `include/pn03_vulkan_shaders.hpp` + `tools/gen_vulkan_shaders.py` | Offline SPIR-V 1.0 shader generator & blobs | Direct copy; expand only if new GX TEV modes needed |
| `src/runtime/win32_vulkan_host.cpp` + `win32_d3d11_host.cpp` | Dual backends, MSAA/FXAA, swapchain, `IsIconic` guards, edge text clamping | Rename namespace; decouple UI overlay glue via host common struct |
| `include/pn03_host_common.hpp` | Win32 GDI `Microsoft YaHei` UTF-8 rasterizer (`DT_NOPREFIX`) + shared structs | Direct copy; parameterize font/size cleanly |
| `include/pn03_logger.hpp` + `src/runtime/pn03_logger.cpp` | Bounded rotating runtime log engine | Rename prefix |
| `src/runtime/config.cpp` | JSON config load/save + runtime CLI/UI sync | Parameterize config path & fields |
| `src/launcher/win32_cyber_launcher.cpp` (+ headers) | Pre-launch GUI (resolution, backend, aspect, AA, lang, XInput, ISO picker) | Keep layout engine; swap banner/art assets & title |
| `.gitignore`, `CMakeLists.txt`, `scripts/build_windows_port.bat` | Zero-copyright ignore rules, system-lib-only MSVC C++20 build + `vcvars64` fallback | Update executable/target names cleanly |

## Layer B — Parameterizable Adapters (1–9 Game Hooks -> Extract Config Struct)

| P.N.03 Source | Hardcoded Addr Count | How to Adapt Next Game |
| :--- | :---: | :--- |
| `src/runtime/pad_xinput.cpp` | 1 | Pass target `Pad_data` / `Vib_level` addresses via Game Adapter config |
| `src/runtime/iso_reader.cpp` | 3 | Keep ISO/GCM/NKit/Dir streaming generic; swap decompression codec if game does not use `LzsDecode` |
| `src/runtime/localization_zh.cpp` | 4 | Keep `wrap_comm_text`, `cp_no_line_start`, page slicing, safe-box clamping; inject target game control codes & safe box coords |
| `src/runtime/gx_renderer.cpp` | 9 | Keep `GXHighResRenderer` 16:9/21:9 symmetric ortho calculation; inject SDA ortho global addresses |
| `tools/pn03_loc_tool.py` & `tools/pn03_debug_mcp.py` | Metadata driven | Swap target ISO FST paths / binary name; reuse JSON `--verify-dict` & stdio MCP scaffolding |

## Layer C — Per-Game Reverse Engineering (48–244 Game Addrs -> Rebuild Every Game)

- `re_data/*.json` (symbols, FST, vtables, REL relocations, BNR banner)
- `src/decompiled/` & `src/decompiled_hl/` (static PPC-to-C++20 lifted functions + `.rel` units)
- `include/pn03_symbols.hpp`, `src/runtime/dolphin_sdk_hle.cpp` (`244` addrs), `src/runtime/gx_3d_interface.cpp` (`137` addrs — 3D `4/3` perspective patch targets), `src/runtime/audio_ax_hle.cpp` (`92` addrs — `__AXVPB` offsets & `AX` vs `MusyX` driver hooks)
- `assets/locales/zh_CN.json` (game script dictionary; validator tool stays reusable)

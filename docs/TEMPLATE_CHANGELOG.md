# Template Changelog

## v1.0.2 — Graphics Parity, Blocking HLE Flush, High-DPI Zero-Motion Launcher & CI Gates
- **GX FIFO & Dual-Backend Parity**: Synchronized `CMODE0`, `ZMODE`, `SU_SSIZE`, `AlphaCompare`, and `Konst` registers into a `static_assert`-locked 192-byte UBO; aligned Vulkan 1.3 2D/3D winding (`VK_FRONT_FACE_COUNTER_CLOCKWISE`) and cel-outline depth bias with Direct3D 11; added explicit `VkSubpassDependency` + transfer barriers for `capture_framebuffer_rgba8` and hardened `0x0` minimized swapchain handling.
- **Dolphin HLE & Multi-Region Timing**: Added automatic async DVD/CARD/`OSAlarm` callback pumping inside `OSReceiveMessage(OS_MESSAGE_BLOCK)` to prevent cooperative-fiber stalls; added `ViTimingParams` (`NTSC60` / `PAL50` / `PAL60`) and `sanitize_adapter_for_region()` safe degradation for unverified revisions and cross-region discs.
- **HD Localization Overlay**: Introduced `OverlayScope` stylized-art skip filtering, uniform-scale safe-box clamping across `4:3` / `16:9` / `21:9`, FNV-1a per-frame deduplication, and oscillation-free vertical collision avoidance.
- **High-DPI Zero-Motion Static Launcher & Path Hardening**: Upgraded the double-buffered Win32 GDI launcher with dynamic `GetDpiForWindow` / `WM_DPICHANGED` 1:1 physical-pixel rendering, full `Tab`/Arrow/`Home`/`End` static focus navigation, and pure-static UTF-8-safe `WM_MOUSEWHEEL` pagination; strengthened `include/ngc_config_path.hpp` with lexical normalization and Proton `Z:/` POSIX fallback.
- **MCP Diagnostics & CI Compliance**: Added backwards-compatible read-only `runtime_diag` telemetry to the embedded `--mcp-stdio` server; added `--check-launcher-static` zero-motion scanning to `tools/ngc_audit.py`, `--check-sync` three-way manifest alignment checks to `tools/ci_local_verify.py`, and a pre-zip zero-copyright staging gate in Windows CI.

## v1.0.1 — Proton / iGPU / Multi-Controller / Asset-Language Backports (from P.N.03 Community Feedback)
- Added header-only `include/ngc_config_path.hpp` (`resolve_config_path`, `ensure_config_parent_dir`, `normalize_config_json_path`) so settings persist reliably on direct EXE launches, window `WM_CLOSE`, and Linux Proton `Z:/` paths (always creating parent dirs).
- Added opt-in cheat flags schema (`cheat_*`, default `false`) in `config/game_settings.template.json`.
- Captured reusable multi-backend controller cascade pattern (`SDL2.dll` runtime load -> XInput `1.4/1.3/9.1.0` slots `0..3` -> DirectInput8 with inline SDK GUIDs for DualShock 4/DualSense/HID -> WinMM `joyGetPosEx`) requiring zero extra `.lib`/SDK build dependencies.
- Documented `1x` native EFB presets for weak/integrated GPUs, removing synchronous per-frame `ID3D11DeviceContext::Flush()` stalls (especially under Proton/DXVK), expanding GPU texture caches to `2048`, and inspecting USA ISO FST manifests for hidden Multi-5/JPN asset bundles (guarded against `<=64B` stub files).

## v1.0.0 — Initial Baseline (Distilled from P.N.03 `GPNE08` / `98e5b56`)
- Hardened zero-copyright `.gitignore`, clean `config/game_settings.template.json`, and `tools/ngc_audit.py` (Day-1 HLE entry-point audit + repo hygiene check).
- Offline Vulkan 1.3 SPIR-V shader generator (`tools/gen_vulkan_shaders.py`) and standalone `include/ngc_vulkan_minimal.hpp`.
- Bounded rotating runtime logger (`include/ngc_logger.hpp`, `src/runtime/ngc_logger.cpp` in `namespace ngc`).
- Standardized 4-card C++20 adapter contract (`include/ngc_game_adapter.hpp`) with verified symmetric 4:3 / 16:9 / 21:9 ortho math helpers.
- Verified MSVC C++20 smoke build & test harness (`CMakeLists.txt`, `scripts/build_windows_template.bat`, `tests/test_template_smoke.cpp`).

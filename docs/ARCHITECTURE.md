# Viewtiful Joe Revival (GVFJ08) — Architecture Guide / 架构设计文档

## 1. Modular Directory Layout / 模块化目录结构

| Module | Path | Responsibility |
| :--- | :--- | :--- |
| **Game Adapter & Region Compat** | `include/vj_game_adapter.hpp`, `src/runtime/vj_region_compat.hpp` | Verified `.text` entry anchors (`0x80003100..0x801F6760`), Card 1–4 widescreen/l10n/audio/ISO bindings, `ViTimingParams` (NTSC60/PAL50/PAL60), and `GVFJ08`/`GVFE08`/`GVFP08` safe degradation |
| **PPC, HLE & Runtime Host** | `src/runtime/vj_ppc_runtime.*`, `vj_dolphin_hle.*`, `vj_runtime_host.*`, `vj_main.cpp` | Gekko PowerPC paired-singles interpreter, Dolphin HLE (`OSHeap`/fiber, `OSThread`, `OSReceiveMessage` async callback flush, `DVD`, `VI`, `PAD`, `CARD`, `AI/AX`, `HVQM4` bridge without hooking `GXInit()`), `VJ_DESKTOP_AUTO_LAUNCHER 1` & `--dump-launcher` |
| **Input, Media & Containers** | `src/runtime/vj_input_mapper.hpp`, `vj_h4m_player.hpp`, `vj_iso_reader.hpp`, `vj_dat_eff_parser.hpp`, `vj_archive_probe.*`, `vj_gc_texture.*` | XInput/WinMM/keyboard -> GameCube PAD + rumble bridge, 4:3 masked `HVQM4` player, `.dat`/`.eff`/`.bin`/`.mt2`/TPL probing, and standalone 11-format GC texture decoder with edge clipping, stack TLUTs & FNV-1a LRU cache |
| **Dual GFX Host** | `src/gfx/vj_vulkan_host.*`, `vj_d3d11_host.*`, `vj_gx_fifo.*`, `vj_gx_types.hpp`, `vj_config.*` | Feature-parity **Vulkan 1.3** and **Direct3D 11** backends, `CMODE0`/`ZMODE`/`SU_SSIZE`/`AlphaCompare`/`Konst` 192B UBO lock, Cel outline depth bias, `VK_FRONT_FACE_COUNTER_CLOCKWISE` parity, 4:3 FMV mask clear+scissor isolation, EFB CopyTex invalidation & `RuntimeConfig::sanitize()` |
| **HD Localization** | `src/l10n/vj_l10n.*`, `vj_dialogue_parser.*`, `vj_overlay_tracker.*`, `assets/locales/*.json` | `269`-entry base trilingual UTF-8 dictionaries (`365` symmetric entries with Stage 4–7 patch), nested color stack + `<04>` pagination, `DEC-022` `OverlayScope` (`StylizedArtSkip`), FNV-1a dedup & collision-free safe-box clamping |
| **Static Launcher** | `src/launcher/vj_launcher_window.*`, `vj_launcher_layout.hpp`, `include/ngc_config_path.hpp` | Zero-motion `DEC-004` Win32 + GDI `960x600` comic launcher with `GetDpiForWindow` 1:1 high-DPI rendering, `Tab`/Arrow/`Home`/`End` focus navigation, pure-static `WM_MOUSEWHEEL` pagination, trilingual UI, `WM_DROPFILES`, `Ctrl+S`/`F5`/`Esc`, and Proton `Z:/` path normalization |
| **Embedded MCP** | `src/mcp/vj_mcp_server.*` | `--mcp-stdio` JSON-RPC 2.0 debug server exposing **16 tools** (12 core control/inspection tools + `read_be_range`, `l10n_diag`, `audio_diag`, and read-only `runtime_diag`) |
| **RE Anchors, Audit, Showcase & CI** | `re_data/`, `tools/ngc_audit.py`, `tools/validate_locales.py`, `tools/vj_mcp_regression.py`, `tools/ci_local_verify.py`, `tools/vj_showcase_capture.py`, `.github/workflows/` | Phase 4 gameplay FSM anchors (`re_anchors_phase4_gameplay.json`), zero-copyright/HLE/DEC-004 `--check-launcher-static` audit gate, locale validator, `--check-sync` CI mirror, zero-dependency PNG showcase composer, and **19 core C++20 unit targets** |

## 2. Core Architectural Invariants / 核心架构红线

1. **Zero-Copyright Frontend (`DEC-002`)**: No disc images, extracted assets, or disassembled PPC instructions are stored in the repository or release archives. Runtime data is streamed directly from the user-provided `.iso`/`.gcm` via `IsoStreamReader`, and CI enforces a pre-archive zero-copyright staging gate.
2. **Verified HLE Entry-Point Gate (`DEC-010`, `DEC-011`)**: Every `case 0x80xxxxxx:` HLE dispatch in `src/runtime/` and every Verified Phase 4 function entry must exist in `re_data/vj_text_symbols.json`, enforced automatically by `tools/ngc_audit.py`. `GXInit()` is never intercepted, and `OSGetFontTexel` callbacks are preserved.
3. **Dual-Backend GFX Parity (`DEC-005`)**: Both Vulkan 1.3 and D3D11 consume the same `VjGxFifo` state snapshot and `static_assert`-locked 192B UBO. Vulkan preserves `VK_FRONT_FACE_COUNTER_CLOCKWISE` and `CMODE0`/`ZMODE` write masks for verified 2D/UI glyph winding and Cel-shading parity.
4. **Zero-Motion Launcher (`DEC-004`)**: `src/launcher/` uses pure static 4-state palette/border swaps (`Normal`, `Hover`, `Focused`, `Pressed`) with native-DPI double-buffered GDI `BitBlt` and `DT_NOPREFIX`—zero `SetTimer`, zero `AlphaBlend`, zero `AnimateWindow`, enforced by `ngc_audit.py --check-launcher-static`.
5. **Camera True Widescreen, FMV Mask & Non-Art Localization (`DEC-022`)**: 3D camera frustums expand to `16:9`/`21:9` while `HVQM4` FMV playback and `512x448` UI/dialogue overlays stay locked inside centered `4:3` safe bounds (`scale_x == scale_y`). Stylized title/logo art fonts tagged `StylizedArtSkip` remain untouched.

## 3. Embedded `--mcp-stdio` Protocol Flow / 内嵌调试协议流程

```text
Client (vj_mcp_regression.py / AI Agent)
  ├── initialize + notifications/initialized + ping
  ├── tools/list (16 tools)
  ├── tools/call("boot", {"iso_path": "..."})
  ├── tools/call("read_be_range", {"address": "0x80000000", "length": 32})
  ├── tools/call("step_frames", {"frames": 12})
  ├── tools/call("screenshot", {"path": "pre_a.bmp"})
  ├── tools/call("inject_pad", {"port": 0, "buttons": 0x0100})
  ├── tools/call("step_frames", {"frames": 24})
  └── tools/call("gx_diag") / tools/call("l10n_diag") / tools/call("audio_diag") / tools/call("runtime_diag") / tools/call("framebuffer_info")
```

## 4. Verification Matrix (19 Core C++20 Unit Targets + Smoke & Python Suites)

- **Static Audits & Python Tests**: `tools/ngc_audit.py --check-todos --check-launcher-static`, `tools/validate_locales.py`, `tests/vj/test_vj_audit_and_symbols.py`, `tests/vj/test_eff_text_probe.py`, `tests/vj/test_validate_locales.py`, `tests/vj/test_showcase_capture.py`, `tools/vj_mcp_regression.py` (`--stage1-vfx --backend vulkan|d3d11 --aspect 16:9`), orchestrated locally by `tools/ci_local_verify.py --check-sync`.
- **19 Core C++20 Unit Targets**: `vj_tests`, `vj_test_gfx_parity`, `vj_test_l10n_kinsoku`, `vj_test_ppc_paired_singles`, `test_gx_widescreen_integration`, `test_hle_card_and_threads`, `test_containers_and_media`, `test_launcher_config`, `test_l10n_overlay_and_locales`, `test_camera_vs_fmv_mask`, `test_dialogue_pagination`, `test_h4m_player_and_mask`, `test_input_mapper`, `test_audio_ax_dsp`, `test_region_compat`, `test_d3d11_vfx_states`, `test_hle_input_and_h4m_bridge`, `test_runtime_phase3_integration`, `test_gc_texture_decoders` (plus optional upcoming probes `test_hle_heap_and_fiber_stress` & `test_card_memcard_persistence`, and smoke binaries `ngc_template_smoke`, `vj_gfx_smoke`, `vj_port --smoke-test --headless`).

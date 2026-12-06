# Phase 5: Template Backport Checklist (`ngc-winport-template`)

This document inventories which modules matured during the *Viewtiful Joe: Revival* (`GVFJ08`) native Windows x64 C++20 port can be backported with zero coupling into the reusable `ngc-winport-template` repository, and which game-specific assets/anchors must remain strictly isolated.

## 1. Zero-Coupling Generic Modules Approved for Backport

| Domain | Source Files | Reusable Capability | Backport Requirements |
| :--- | :--- | :--- | :--- |
| **Dual GFX Parity (Vulkan 1.3 + D3D11)** | `src/gfx/vj_gx_fifo.hpp/.cpp`, `src/gfx/vj_gx_types.hpp`, `src/runtime/vj_host_common.hpp` | `CMODE0`/`ZMODE`/`AlphaCompare`/`Konst` UBO state sync, `GXInit` default state, EFB/XFB copy bounds & YUY2 pitch guards, `VK_FRONT_FACE_COUNTER_CLOCKWISE` parity, and `DEC-022` separation between 3D true-widescreen FOV projection and 4:3 pillarbox FMV/fixed-card viewports | Rename `vj::` namespace aliases to `ngc::` and parameterize default EFB dimensions (`640x480` / `512x448`) via `NgcGameAdapter` |
| **Gekko PowerPC Runtime** | `src/runtime/vj_ppc_runtime.hpp/.cpp`, `tests/vj/test_ppc_paired_singles.cpp` | Paired-singles (`psq_l`/`psq_lu`/`psq_st`/`psq_stu`, GQR quantization encode/decode, single-rounding `std::fma` for `op59`), update-form `ra != 0 && ra != rd` guards, byte-reversed loads/stores, `mcrxr`, `dcbf`/`sync`, and 160-assertion unit suite | Zero game coupling; drop directly into `template/src/runtime/` |
| **HVQM4 (`.h4m`) FMV Player** | `src/runtime/vj_h4m_demux.hpp`, `src/runtime/vj_h4m_player.hpp/.cpp`, `tests/vj/test_h4m_player_and_mask.cpp` | HVQM4 1.5 video frame state machine, IMA-ADPCM audio/video clock sync, and 4:3 pillarbox RGBA8 film-mask compositor for 16:9 / 21:9 displays | Zero game coupling; applicable to any GameCube title using Hudson HVQM4 SDK |
| **Dolphin AX Audio DSP** | `src/runtime/vj_audio_ax.hpp/.cpp`, `tests/vj/test_audio_ax_dsp.cpp` | 64-voice AX mixer with `int16` saturation clamp, DSP-ADPCM `loop_start` predictor/`yn1`/`yn2` continuity (including seamless fallback when `AXSetVoiceAdpcmLoop` is omitted), cross-subframe phase-continuous 32kHz → 48kHz resampler, `src_ratio` pitch scaling, and WinMM multi-ring underrun watermark stats | Zero game coupling; ready for direct backport |
| **Input & Rumble Mapper** | `src/runtime/vj_input_mapper.hpp/.cpp`, `tests/vj/test_input_mapper.cpp` | Zero-external-dependency XInput + Win32 keyboard → 12-byte big-endian GameCube `PADStatus` mapper, radial stick deadzone with smooth rescaling, progressive analog L/R trigger digital latch (`>= 170`), virtual PAD override merge, and `PADControlMotor` rumble decay envelope | Keep `StandardGc` preset generic; move game-specific key hints into per-game docs/config |
| **HD Localization & Safe-Box Overlay** | `src/l10n/vj_l10n.hpp/.cpp`, `src/l10n/vj_overlay_tracker.hpp/.cpp` | External UTF-8 JSON dictionary (`\uXXXX` & UTF-16 surrogate pairs), CJK kinsoku line-breaking, uniform-scale (`scale_x == scale_y`) 4:3 safe-box projection, and `OverlayScope` filtering so stylized 3D/model title art is never overwritten | Move game-specific color token names out of the generic tracker into a pluggable palette table |
| **Multi-Region Safe Degradation** | `src/runtime/vj_region_compat.hpp`, `tests/vj/test_region_compat.cpp` | IEEE 802.3 DOL CRC32 + Game ID + revision + `.text` span verification with automatic `sanitize_adapter_for_region()` fallback to SDK signature matching and generic projection rewrite | Parameterize region table per game adapter |
| **Zero-Motion Static Launcher & MCP Server** | `src/launcher/`, `src/mcp/` | `DEC-004` zero-timer/zero-fade double-buffered Win32 GDI launcher and embedded `--mcp-stdio` JSON-RPC 2.0 regression harness (`boot`, `step_frames`, `inject_pad`, `screenshot`, `gx_diag`) | Abstract comic-panel theme colors into a template theme struct |

## 2. Strictly Forbidden from Backport (Game-Specific Isolation)

The following items are specific to *Viewtiful Joe* (`GVFJ08`) and **must never** be copied into `ngc-winport-template` or any other GameCube port:

1. **Verified `GVFJ08` `.text` and Data Anchors**: All `0x80xxxxxx` addresses in `include/vj_game_adapter.hpp`, `re_data/vj_text_symbols.json`, and `re_data/re_anchors_batch01.json` (each target game must generate and verify its own symbol map).
2. **Capcom Container & Dialogue Parsers**: `vj_dat_eff_parser.hpp` (`.dat`/`.eff` FST/pack structures), `vj_dialogue_parser.hpp/.cpp` (*Viewtiful Joe*-specific `ComicPaletteToken` inline color codes and speaker tags), and `vj_capcom_audio_bank.hpp` (`.bkr`/`.sbb`/`.blk`/`.pcm` bank headers).
3. **Game-Specific Trilingual Dictionaries**: `assets/locales/zh_CN.json`, `en_US.json`, and `ja_JP.json` containing *Viewtiful Joe* UI/dialogue/shop/memory-card terminology.
4. **Sweet Mode & Comic Launcher Branding**: *Viewtiful Joe: Revival* Sweet Mode badges, comic halftone art layout constants, and game-specific VFX Slow/Mach Speed UI labels.

## 3. Pre-Backport Verification Gate

Before merging any Tier-1 module into `ngc-winport-template`:

- [ ] Build cleanly under MSVC x64 (`/std:c++20 /W4 /WX`) and GCC/Clang (`-std=c++20 -Wall -Wextra -Wpedantic -Werror -Wshadow -Wconversion`).
- [ ] Run `python tools/ngc_audit.py . --check-todos` and confirm **0 copyrighted files**, **0 unverified `0x80xxxxxx` addresses**, **0 unfinished placeholder markers**, and **0 hardcoded local drive paths**.
- [ ] Run `ctest --test-dir build -C Release --output-on-failure` and verify 100% pass across PPC, GX FIFO/projection, H4M player, AX DSP, Input Mapper, Overlay Tracker, and Region Compat unit tests.

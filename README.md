# Viewtiful Joe: Revival — Windows Native C++20 Port

[简体中文说明](README.zh-CN.md) · [User Guide](docs/USER_GUIDE.md) · [Architecture Guide](docs/ARCHITECTURE.md) · [Runtime State Map](docs/GVFJ08_RUNTIME_STATE_MAP.md) · [Showcase Script](docs/SHOWCASE_SCRIPT.md)

A zero-copyright, native Windows x64 C++20 static recompilation frontend for **Viewtiful Joe: Revival** (`GVFJ08` Rev 0, NTSC-J) with multi-region fingerprint, PAL 50/60 Hz VI timing, and safe degradation support (`GVFE08` NTSC-U Rev 0/1 & `GVFP08` PAL via `vj_region_compat`).

> **Zero-Copyright Frontend**: This repository contains **zero** game binaries, `.iso`/`.gcm`/`.dol`/`.dat`/`.eff`/`.tpl`/`.h4m`/`.bkr`/`.sbb`/`.blk`/`.pcm` assets, BIOS dumps, or disassembled instructions. You must supply your own legally dumped GameCube disc image at runtime.

## Key Features

- **Dual Graphics Backends (Vulkan 1.3 + Direct3D 11)**: Feature-parity GX FIFO/BP/XF pipelines with dynamic blend/`CMODE0`/`ZMODE`/`SU_SSIZE`/`AlphaCompare`/`Konst` UBO parity (`static_assert`-locked 192B layout), `VK_FRONT_FACE_COUNTER_CLOCKWISE` winding, Cel outline bias, EFB 1x–6x internal scaling, EFB CopyTex cache invalidation, and `512x448` / YUY2 copy guards.
- **DEC-022 Camera True Widescreen & 4:3 FMV Mask Isolation**: Expands 3D camera frustums (`4:3`, `16:9`, `21:9`) while isolating 2D HUD, comic localization overlays, and `HVQM4` FMV playback (`vj_h4m_player`) inside centered `4:3` masked viewports without horizontal stretching.
- **High-DPI Zero-Motion Static Comic Launcher (`VJ_DESKTOP_AUTO_LAUNCHER 1` / `--launcher` / `--dump-launcher`)**: Native Win32 + GDI `960x600` (1:1 `GetDpiForWindow` / `WM_DPICHANGED` physical-pixel scaling) double-buffered comic-panel launcher (`DEC-004` strictly zero timers/animations) with `Tab`/Arrow/`Home`/`End` static focus navigation, pure-static `WM_MOUSEWHEEL` hint pagination, trilingual UI (`zh-CN`/`en-US`/`ja-JP`), `WM_DROPFILES` ISO/GCM probing, `Ctrl+S`/`F5`/`Esc` shortcuts, Sweet Mode detection, and Proton-safe `config/game_settings.json` persistence.
- **Desktop Input, HLE Bridge & 11-Format Texture Decoder**: `vj_input_mapper` bridges XInput + WinMM + keyboard to `PADRead`/`PADControlMotor` rumble; `vj_dolphin_hle` pumps async DVD/CARD/Alarm callbacks on blocking `OSReceiveMessage` without intercepting `GXInit()`; standalone `vj_gc_texture` decodes all 11 GameCube texture formats with edge clipping, stack pre-decoded TLUTs, and FNV-1a LRU caching.
- **DEC-022 Non-Invasive HD Trilingual Localization (`assets/locales/`, `vj_dialogue_parser`)**: External UTF-8 no-BOM JSON dictionaries (**`269` base entries** in `zh_CN.json` / `en_US.json` / `ja_JP.json`, expanding to **`365` symmetric entries** when merged with `assets/locales/vj_locales_stage4_7_patch.json` via `scripts/merge_locale_patch.py`, validated by `tools/validate_locales.py`) with `<04>` pagination, nested color stack, `OverlayScope::StylizedArtSkip`, and portrait/sprocket safe-zone clamping.
- **Embedded Self-Debug MCP (`--mcp-stdio`)**: Built-in JSON-RPC 2.0 stdio server exposing **16 tools** (`boot`, `reset`, `step_frames`, `inject_pad`, `framebuffer_info`, `screenshot`, `read_be_u32`, `write_be_u32`, `read_be_range`, `read_regs`, `gx_diag`, `l10n_diag`, `audio_diag`, `iso_info`, `fst_list`, and read-only `runtime_diag`).

## Quick Start (Windows x64)

1. Place your legally dumped disc image in a local folder ignored by `.gitignore`, or drag and drop it onto the launcher window.
2. Build with CMake + Visual Studio 2022 (`x64`, `/std:c++20 /W4`):

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
```

3. Run the desktop launcher (opens automatically when `VJ_DESKTOP_AUTO_LAUNCHER 1` is enabled without CLI flags), dump a static BMP snapshot, or run headless:

```powershell
# Launch the 960x600 high-DPI zero-motion comic launcher
.\build\src\runtime\Release\vj_port.exe --launcher

# Capture a headless 24-bit BMP snapshot of the static launcher
.\build\src\runtime\Release\vj_port.exe --dump-launcher build/launcher_preview.bmp

# Run headless with a user-supplied ISO and 16:9 true widescreen
.\build\src\runtime\Release\vj_port.exe --headless --iso path/to/your_disc.iso --backend vulkan --aspect 16:9 --frames 30
```

## Verification, Audits & 19 Core C++20 Unit Targets

Run the one-click local CI mirror script (executes `ngc_audit.py --check-todos --check-launcher-static`, `--check-sync` three-way build manifest verification, `validate_locales.py`, Python unit tests, headless `vj_port --smoke-test`, and all Release C++ unit test binaries):

```powershell
python tools/ci_local_verify.py --repo . --build-dir build/full/Release --check-sync
```

Or run individual checks manually:

```powershell
# Zero-copyright, hardcoded-drive-path, DEC-004 launcher zero-motion & HLE entry-point audit
python tools/ngc_audit.py . --text-lo 0x80003100 --text-hi 0x801F6760 --check-todos --check-launcher-static

# Trilingual dictionary validation (UTF-8 no BOM, balanced tags, placeholder parity)
python tools/validate_locales.py assets/locales

# CTest across all 19 core C++20 unit test targets (+ smoke targets)
ctest --test-dir build -C Release --output-on-failure

# Automated --mcp-stdio regression (no-ISO, Title Screen, and Phase 4 Stage 1 + VFX modes)
python tools/vj_mcp_regression.py --port-exe build/src/runtime/Release/vj_port.exe
python tools/vj_mcp_regression.py --port-exe build/src/runtime/Release/vj_port.exe --iso path/to/your_disc.iso --stage1-vfx --backend vulkan --aspect 16:9
```

## Open-Source References & Attribution

Architectural patterns and debugging workflows were informed by open-source GameCube/Wii and emulation projects studied strictly as conceptual references (zero direct code copying or incompatible license contamination):

- `drhelius/Geargrafx` — Embedded `--headless` / `--mcp-stdio` self-debugging architecture.
- `aharonahdoot/GXRuntime`, `BlackLineInteractive/NWiiRecomp`, `encounter/aurora`, `ExpansionPak/GCRecompiler` — Conceptual references for GameCube GX state parity and static recompilation structure.
- `morluto/rea` — On-demand offline static reverse-engineering evidence workflow.

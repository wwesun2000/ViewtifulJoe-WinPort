# Next GameCube Port Quickstart (5-Stage Boot & Self-Iteration Recipe)

Use alongside the global Antigravity plugin `ngc-winport-kit` (`~/.gemini/config/plugins/ngc-winport-kit`).

## Step 0: Copy Template & Align Knowledge
1. Copy `ngc-winport-template/` to your new project folder (e.g. `c:\gemini projects\<NewGame>`) and `git init`.
2. Ask the agent to read SiYuan KB (`00 · 知识库使用说明` + prior project indexes such as `20261115072023-m4s9fl5` *P.N.03*) for applicable patterns and known pitfalls. Never copy hex addresses (`0x80xxxxxx`) across games.
3. Place your legally owned `.iso` / `.gcm` locally (keep `.gitignore` blocking it) and fill `config/game_settings.json` locally only when testing (keep template/repo `iso_path` empty `""`).

## Step 1: Metadata & Minimal Boot Loop
1. Extract `re_data/*symbols*.json`, `fst_manifest.json`, and vtable/REL metadata from `sys/main.dol` (e.g., via `tools/dol_to_elf.py` + Ghidra/REA).
2. Copy/adapt a narrow stdio MCP server (`tools/<game>_debug_mcp.py`, modeled on `PN03/tools/pn03_debug_mcp.py`) backed by `re_data/*.json`.
3. Implement minimal `IsoStreamReader` + game decompressor (`GameIsoBindingConfig`) and Dolphin OS/DVD/VI/PAD HLE until title screen and initial audio frame loop run cleanly.
4. Keep `python tools/ngc_audit.py .` green from Day 1 (zero non-entry `case 0x80......:` hooks).

## Step 2: Dual Rendering Backends, Visual Enhancements & True Widescreen
1. Pull `win32_vulkan_host.cpp`, `win32_d3d11_host.cpp`, `pn03_host_common.hpp`, and `gx_renderer.cpp` from `PN03` using `REUSE_MATRIX.md`, switching namespace/config to `WidescreenPatchConfig`.
2. Locate the new game's `4:3` perspective constants (`C_MTXPerspective`) and 2D ortho bounds in Ghidra/decompiled source.
3. Fill `WidescreenPatchConfig` + re-assert symmetric 2D ortho bounds every frame (`begin_frame`) so 3D geometry widens for 16:9 / 21:9 while 2D HUD stays centered and unstretched.
4. Expose **`1x` Native EFB (`480p`/`720p`/`1080p @ 1x`)** alongside `2x..6x` presets for integrated GPUs & Proton, avoid synchronous `ID3D11DeviceContext::Flush()` in the live frame loop, and size GPU texture caches (`>= 2048` entries) conservatively.

## Step 3: Non-Destructive HD Localization Overlay
1. Check `re_data/fst_manifest.json` before assuming Euro/JPN texts are absent: many USA discs already embed full `/id/spa`, `/id/fra`, `/id/ger`, `/id/ita`, `/id/`, or `/etc/*_{s,f,g,i}` assets that can be remapped via DVD FST (skipping missing paths or `<= 64B` stub files, while clamping `GetLanguage` < slot count if adding external `zh_CN`).
2. Reverse-engineer the target game's real text dispatch/draw entry point, pagination/control codes, and portrait/UI safe-box coordinates.
3. Fill `LocalizationOverlayConfig` and connect the GDI `Microsoft YaHei` (`DT_NOPREFIX`) UTF-8 rasterizer, CJK kinsoku line-wrapper, and dual-backend edge clamping.
4. Build a `--verify-dict` validator validating placeholder parity and zero leaked control tags.

## Step 4: Audio HLE, Multi-Backend Controller, Cyber GUI & Zero-Copyright Release
1. Configure `AudioDriverConfig` (`Dolphin_AX` vs `MusyX` / custom stream): enforce immediate `>= end_addr` loop wrap after each sample step and 5ms DSP subframe callback flushing; inspect decompiled scripts for intentional `Snd_str_fadeout_*` calls.
2. Wire Win32 pre-launch GUI using `resolve_config_path()` + `ensure_config_parent_dir()`, saving on Launch, `WM_CLOSE`, and interactive edits to `config/<game>_settings.json`. Support opt-in cheat switches (off by default) strictly against verified RAM symbols.
3. Implement dynamic controller cascading (`SDL2.dll` optional load -> XInput `1.4/1.3/9.1.0` scanning `0..3` -> DirectInput8 HID/DS4 -> WinMM `joyGetPosEx`) so Linux/Proton and DualShock 4 work without extra build `.lib`s.
4. Run `python tools/ngc_audit.py .`, C++ unit tests, and 150-frame headless Vulkan/D3D11 smoke runs. Mark interactive full-campaign human verification separately until played through.

## Step 5: Self-Iteration Closeout
1. Backport generic platform fixes back into `c:\gemini projects\ngc-winport-template` (`docs/TEMPLATE_CHANGELOG.md`).
2. Add any new engine/audio/text variant patterns to `ngc-winport-kit` plugin references.
3. Distill verified findings & pending checks into SiYuan KB (`01`..`07`) and link a new `06 · 项目索引`.

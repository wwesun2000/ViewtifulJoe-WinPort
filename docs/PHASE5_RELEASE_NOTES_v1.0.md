# Viewtiful Joe: Revival (Windows x64) — v1.0 Release Notes

[简体中文发布说明](PHASE5_RELEASE_NOTES_v1.0.zh-CN.md) · [User Guide](USER_GUIDE.md) · [FAQ & Troubleshooting](FAQ_AND_TROUBLESHOOTING.md) · [Compatibility Matrix](COMPATIBILITY_MATRIX.md)

We are thrilled to announce **v1.0** of the native Windows x64 C++20 static recompilation frontend for **Viewtiful Joe: Revival (`GVFJ08`)** — built from the ground up with zero copyrighted assets, dual Vulkan 1.3 / Direct3D 11 rendering backends, true 16:9 & 21:9 widescreen, a zero-motion High-DPI comic launcher, and non-invasive HD trilingual localization.

> **Zero-Copyright Compliance Notice (`DEC-002`)**: This release contains **zero** copyrighted Nintendo or Capcom binaries, `.iso`/`.gcm`/`.dol`/`.rel`/`.eff`/`.bkr`/`.h4m` archives, BIOS/IPL firmware, or disassembled instructions. You must supply your own legally dumped GameCube disc image at runtime.

---

## Highlights in v1.0

### 1. Multi-Region Disc Support & Safe Degradation (`vj_region_compat`)
- **`GVFJ08` (Japan — *Viewtiful Joe: Revival*, Rev 0, NTSC-J)**: Primary verified target (`NTSC60`, `59.94 Hz`, `480` XFB) with verified `.text` integrity checks, SDK signatures, and full **Sweet Mode** support.
- **`GVFE08` (North America, NTSC-U, Rev 0 / Rev 1)**: Runs at `NTSC60` (`59.94 Hz`) in automatic **Safe Mode** (SDK signature matching + generic GX projection override; zero unverified static hooks).
- **`GVFP08` (Europe, PAL)**: Supports both `PAL50` (`50.00 Hz`, `528` XFB, exact `4.0` AX subframes/VI) and `PAL60` (`59.94 Hz`, `480` XFB) in **Safe Mode**.

### 2. Dual Graphics Backends: Vulkan 1.3 & Direct3D 11 Parity
- Feature-parity GX FIFO/BP/XF pipelines across **Vulkan 1.3** (recommended for modern GPUs) and **Direct3D 11** (seamless fallback for older GPUs and recording overlays).
- Crisp **1x–6x internal EFB resolution scaling** (up to 4K cinema clarity), **4x MSAA** and **FXAA** anti-aliasing options, and cel-shading outline bias for razor-sharp black comic ink edges.
- Verified with zero-dependency pixel-level regression comparison (`tools/vj_golden_pixel_diff.py`).

### 3. True Widescreen (`4:3` / `16:9` / `21:9`) & VFX Film Mask Isolation (`DEC-022`)
- **3D/2D Separation**: Expands 3D camera frustums horizontally for true `16:9` and `21:9` widescreen while keeping 2D HUD badges, comic localization overlays, and `.h4m` (`HVQM4`) FMV cutscenes locked inside a centered `4:3` safe box with zero horizontal stretching.
- **VFX Cinema Effects**: Full support for **Slow**, **Mach Speed**, and **Zoom-In** film-frame masks, dynamic arena camera edge-clamping, HD scale-independent comic burst particles, and 64-voice Dolphin AX audio with VFX pitch shifting (`32 kHz -> 48 kHz` phase-continuous resampling).

### 4. High-DPI Zero-Motion Static Comic Launcher (`DEC-004`)
- Native Win32 + GDI `960x600` comic-panel launcher (`--launcher` / `--dump-launcher`) with 1:1 physical-pixel High-DPI scaling (`GetDpiForWindow` / `WM_DPICHANGED`) and **strictly zero timers, fades, or micro-animations**.
- Drag-and-drop `.iso`/`.gcm` probing (`WM_DROPFILES`) with automatic `GVFJ08` Sweet Mode badge detection.
- Full keyboard accessibility (`Tab` / Arrow keys / `Home` / `End` / `PageUp` / `PageDown` / Mouse Wheel), instant trilingual UI switching (`zh_CN` / `en_US` / `ja_JP`), and `Ctrl+S` / `F5` / `Esc` shortcuts with Proton-safe `config/game_settings.json` persistence.

### 5. Non-Invasive HD Trilingual Comic Localization
- External UTF-8 (no-BOM) trilingual JSON dictionaries (`zh_CN` / `en_US` / `ja_JP`) rendered with authentic comic ink outlines and calibrated `ComicPaletteToken` colors (`DialogueWhite`, `HeroRed`, `VfxGold`, `AlertYellow`, `SystemCyan`).
- **`DEC-022` `OverlayScope::StylizedArtSkip`**: Preserves iconic 3D title and difficulty logos untouched while translating live menus, V-Watch shop items, progressive-scan prompts, story dialogues, and combat callouts (`vj_comic_callout_localizer`).
- Wave 2 expands the merged 365-entry baseline with **+280** additional trilingual entries covering enemy/Six Majin bios, Episode 1–7 posters & Director's Cut tips, Jukebox tracks, and High-DPI accessibility/remap/trainer UI labels.

### 6. Controls, Saves & Self-Debug Engineering
- **Multi-Backend Input**: XInput (`1.4`/`1.3`/`9.1.0`) with automatic WinMM fallback, `Standard GC` / `Bumper VFX` / `Classic Action` presets, radial stick deadzone remapping, rumble decay, and full keyboard controls.
- **Atomic Saves**: Virtual Memory Card persistence with `.tmp` staging, `.bak` backup rotation, and IEEE 802.3 CRC32 verification.
- **Embedded `--mcp-stdio` & Zero-Copyright CI**: Built-in JSON-RPC 2.0 debug server (`16+` tools), automated build-manifest synchronization (`tools/vj_sync_build_manifests.py`), and `SHA256SUMS.txt`-verified portable release packaging (`tools/vj_release_packager.py`).

---

## Getting Started (User-Supplied Legal ISO)

1. Download the portable `ViewtifulJoe_WinPort_v1.0.0_win64.zip` archive and verify its checksum against `SHA256SUMS.txt`.
2. Extract to a local folder and place your own **legally dumped, uncompressed** GameCube `.iso` or `.gcm` anywhere on your PC (never inside a public repository).
3. Launch `vj_port.exe --launcher`, drag and drop your disc image onto the window, pick your graphics backend (`Vulkan 1.3` or `Direct3D 11`), aspect ratio (`4:3` / `16:9` / `21:9`), and language, then press `Ctrl+S` or click **Launch**.
4. For headless verification or CLI launch:
   ```powershell
   .\vj_port.exe --iso path/to/your_disc.iso --backend vulkan --aspect 16:9
   ```

*Henshin-a-Go-Go, Baby!*

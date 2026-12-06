# Viewtiful Joe: Revival — Player User Guide (Windows x64)

[简体中文](USER_GUIDE.zh-CN.md) · [Architecture Guide](ARCHITECTURE.md) · [README](../README.md)

## 1. Zero-Copyright Notice & Multi-Region Disc Preparation

This native Windows x64 C++20 frontend contains **zero copyrighted game assets, disc images, BIOS files, or original disassembled instructions**. Before playing, supply your own legally dumped Nintendo GameCube disc image (uncompressed `.iso` or `.gcm` with GameCube DVD magic `0xC2339F3D` at offset `0x1C`):

| Disc ID | Region / Edition | Video Standard & Pacing | Sweet Mode | Runtime Anchor Policy |
| :--- | :--- | :--- | :---: | :--- |
| **`GVFJ08` (Rev 0)** | Japan — *Viewtiful Joe: Revival* (NTSC-J) | `NTSC60` (`59.94 Hz`, `16683 us`, `480` XFB) | **Supported** | Verified static anchors + SDK signatures |
| **`GVFE08` (Rev 0 / Rev 1)** | North America (NTSC-U) | `NTSC60` (`59.94 Hz`, `16683 us`, `480` XFB) | Not present | Safe Mode (SDK signature + generic GX projection) |
| **`GVFP08` (PAL)** | Europe (PAL50 / PAL60) | `PAL50` (`50.00 Hz`, `20000 us`, `528` XFB) or `PAL60` (`59.94 Hz`, `480` XFB) | Not present | Safe Mode (SDK signature + generic GX projection) |
| **Alternate / Unknown Rev** | Unrecognized revision or `.text` span | Auto-detected from BI2 region | Disabled | Safe Mode (all static hooks stripped automatically) |

> **Sweet Mode (`GVFJ08`)**: Detected automatically from the disc header and displayed in the launcher badge. On `GVFJ08` Revival, Sweet Mode appears directly in the Difficulty Select screen alongside Kids / Adult (and V-Rated / Ultra V-Rated once unlocked in your Memory Card save).

Place your legally dumped `.iso` or `.gcm` in a local folder of your choice (ignored by `.gitignore`) and select it via the launcher or `--iso`.

## 2. Launching & High-DPI Zero-Motion Static Launcher (`--launcher`)

Open the native `960x600` (DPI-scaled via `GetDpiForWindow` with crisp 1:1 physical-pixel GDI rendering) zero-motion comic-panel launcher (strictly no timers, no fades, instant 4-state palette swaps):

```powershell
.\vj_port.exe --launcher
```

- **Drag & Drop ISO**: Drop any `.iso` or `.gcm` onto the launcher window (`WM_DROPFILES`) to probe Game ID, region, and Sweet Mode immediately.
- **Keyboard & Accessibility**: Navigate with `Tab` / `Shift+Tab`, 2D Arrow keys, `Home` / `End`; activate with `Enter` / `Space`; adjust Master Volume in 5% steps with `Left`/`Right`, `+/-`, or the mouse wheel; scroll long status/hint text with the **mouse wheel** or `PageUp`/`PageDown`.
- **Shortcuts**: `Ctrl+S` saves to `config/game_settings.json` (with automatic relative and Linux/Proton `Z:/` path normalization); `F5` re-probes the selected disc; `Esc` cancels and exits.
- **Trilingual UI**: Switch instantly between Simplified Chinese (`zh_CN`), Japanese (`ja_JP`), and English (`en_US`)—updating window titles, labels, hints, and `locale_overlay_path` together.

### Command-Line & Headless Launch

```powershell
# Launch directly in 16:9 true widescreen with Vulkan 1.3
.\vj_port.exe --iso path/to/your_disc.iso --backend vulkan --aspect 16:9

# Force Direct3D 11 fallback on older GPUs
.\vj_port.exe --iso path/to/your_disc.iso --backend d3d11 --aspect 16:9

# Capture an offscreen 960x600 24-bit BMP preview of the static launcher
.\vj_port.exe --dump-launcher build/launcher_preview.bmp

# Headless diagnostic verification (30 frames)
.\vj_port.exe --headless --iso path/to/your_disc.iso --aspect 16:9 --frames 30
```

## 3. Aspect Ratios (4:3 / 16:9 / 21:9): 3D Widescreen vs. 4:3 FMV/UI Mask

| Aspect Mode | 3D Camera Frustum (`MTX44`) | 2D HUD & HD Localization Safe Box | `.h4m` FMV Cutscenes |
| :--- | :--- | :--- | :--- |
| **`4:3` (Original)** | Native `4:3` (`0 .. 640`) | Centered `4:3` (`scale_x == scale_y`) | Native full-frame `4:3` |
| **`16:9` (True Widescreen)** | Expanded horizontal FOV (`-106.67 .. 746.67`) | Uniform-scale centered `4:3` safe box (zero stretching) | Centered `4:3` with side film/pillarbox masks |
| **`21:9` (Ultrawide)** | Expanded horizontal FOV (`-240.00 .. 880.00`) | Uniform-scale centered `4:3` safe box + portrait/sprocket clamping | Centered `4:3` with side film/pillarbox masks |

Stylized 3D/bitmap title screen logos are tagged `StylizedArtSkip` so original art typography remains untouched while menus, prompts, shop screens, and dialogues render with crisp external HD trilingual overlays (`365` symmetric entries when Stage 4–7 patch is merged).

## 4. Controls & VFX Powers (`Slow` / `Mach Speed` / `Zoom`)

### Controller Mapping (XInput & WinMM Fallback)

The input bridge (`vj_input_mapper`) polls XInput (`1.4`/`1.3`/`9.1.0`) first and automatically falls back to WinMM (`joyGetPosEx`) for legacy/HID gamepads.

| Action | GameCube Input | `Standard GC` (Default) | `Bumper VFX` Preset | `Classic Action` Preset | Notes |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **VFX Slow** | `L` Trigger | `LT` | `LB` | `LT` | Full 0–255 analog preserved; digital `L` latches at `>= 170` |
| **VFX Mach Speed** | `R` Trigger | `RT` | `RB` | `RT` | Full 0–255 analog preserved; digital `R` latches at `>= 170` |
| **VFX Zoom In** | `Z` | `RB` | `RT` | `LB` | Instant zoom toggle for Red Hot Kick / Zoom combos |
| **Jump / Confirm** | `A` | `A` | `A` | `A` | — |
| **Dodge / Cancel** | `B` | `B` | `B` | `B` | — |
| **Kick / Punch** | `X` / `Y` | `X` / `Y` | `X` / `Y` | `X` / `Y` | — |
| **Pause / Start** | `Start` | `Start` | `Start` | `Start` | Guide button target configurable in JSON |

Dual analog sticks apply smooth radial deadzone rescaling (`left_stick_deadzone` / `right_stick_deadzone`, default `0.15`), and `PADControlMotor` maps to a smooth XInput rumble decay envelope.

### Keyboard & Mouse Mapping (`Keyboard-WASD-JKL`)

| Action | Key(s) | Action | Key(s) |
| :--- | :--- | :--- | :--- |
| **Move (Main Stick)** | `W` / `A` / `S` / `D` | **VFX Slow (`L`)** | `Shift` |
| **D-Pad** | Arrow Keys | **VFX Mach Speed (`R`)** | `L` or `E` |
| **Punch (`Y`)** | `J` | **Kick (`X`)** | `K` |
| **Jump (`A`)** | `Space` | **Dodge (`B`)** | `U` or `Q` |
| **VFX Zoom (`Z`)** | `I` or `O` | **Start / Pause** | `Enter` |

## 5. Audio, Saves & Practical Troubleshooting

- **Audio**: 64-voice Dolphin AX DSP mixer with click-free ADPCM loop continuity, VFX Slow (`0.5x`) / Mach Speed (`2.0x`) pitch shifting, and phase-continuous `32 kHz -> 48 kHz` resampling.
- **Saves & Logs**: Virtual GameCube Memory Card files live in `saves/` (`save_dir`); rotating diagnostic logs live in `logs/` (`4 MB` per file, `16 MB` total cap).
- **Troubleshooting FAQ**:
  - **Vulkan 1.3 fails to initialize or crashes on older / integrated GPUs**: Switch **Graphics Backend** to **Direct3D 11** in the launcher or pass `--backend d3d11`; for weak iGPUs, lower **Internal Scale** to `1x` (native 480p) or `2x`.
  - **Corrupted `config/game_settings.json`**: Out-of-bounds values (scale, MSAA, volume, brightness) and truncated JSON are sanitized automatically to safe defaults on startup; click **Reset Defaults** in the launcher to rewrite a clean file while keeping your ISO path.
  - **Disc not recognized**: Verify your dump is an uncompressed GameCube `.iso` or `.gcm` (`0xC2339F3D` at offset `0x1C`). Compressed formats (`.rvz`/`.gcz`/`.ciso`) must be converted back to standard `.iso` locally before mounting.
  - **Worn analog triggers make Slow/Mach hard to latch**: Switch to the **Bumper VFX** controller preset (`LB`/`RB`) in the launcher, or lower `trigger_threshold` in `config/game_settings.json`.
  - **Audio crackles under heavy CPU load**: Enable **60Hz Lock** (`limit_fps_60: true`) and check `logs/` for WinMM ring-buffer underrun warnings.

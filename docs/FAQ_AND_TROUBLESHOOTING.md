# Viewtiful Joe: Revival (Windows x64) — FAQ & Troubleshooting Guide

[简体中文](FAQ_AND_TROUBLESHOOTING.zh-CN.md) · [User Guide](USER_GUIDE.md) · [Compatibility Matrix](COMPATIBILITY_MATRIX.md)

## 1. Legal ISO Placement & Multi-Region Detection (`GVFJ08` / `GVFE08` / `GVFP08`)

**Q: Where should I place my legally dumped GameCube disc image?**  
Place your uncompressed `.iso` or `.gcm` (verified with GameCube DVD magic `0xC2339F3D` at offset `0x1C`) in any local directory outside version control (the repository `.gitignore` excludes all `.iso`/`.gcm` files). You can either:
- Drag and drop the file directly onto the static launcher window (`WM_DROPFILES`), or
- Pass it via command line: `.\vj_port.exe --iso path/to/your_disc.iso`.

**Q: What is the difference between `GVFJ08`, `GVFE08`, and `GVFP08`?**
- **`GVFJ08` (Japan — *Viewtiful Joe: Revival*, Rev 0, NTSC-J)**: Primary verified target (`NTSC60`, `59.94 Hz`, `480` XFB) with verified static anchors, SDK signatures, and built-in **Sweet Mode**.
- **`GVFE08` (North America, NTSC-U, Rev 0 / Rev 1)**: Runs at `NTSC60` (`59.94 Hz`) in **Safe Mode** (SDK signature matching + generic GX projection rewrite; no unverified static hooks).
- **`GVFP08` (Europe, PAL)**: Supports both `PAL50` (`50.00 Hz`, `528` XFB) and `PAL60` (`59.94 Hz`, `480` XFB) in **Safe Mode**.

**Q: Why did the launcher say "Unknown Disc / Safe Mode"?**  
If your disc image is compressed (e.g., RVZ/NKIT without unpacking) or uses an unrecognized revision, the runtime automatically strips static hooks and falls back to Safe Mode to prevent crashes. Re-dump as an uncompressed `.iso` or `.gcm` and press `F5` in the launcher to re-probe.

## 2. Sweet Mode & Difficulty Unlocks

**Q: How do I access Sweet Mode?**  
Sweet Mode is exclusive to the Japanese *Revival* edition (`GVFJ08`). Once `GVFJ08` is detected, the launcher lights up the Sweet Mode badge automatically, and **Sweet** appears alongside **Kids** and **Adult** on the in-game Difficulty Select screen.

**Q: How do I unlock V-Rated and Ultra V-Rated difficulties?**
- Clear Episode 7 on **Adult** to unlock **V-Rated** (`difficulty_unlock_flags` bit `0x01`) and playable **Sexy Silvia**.
- Clear Episode 7 on **V-Rated** to unlock **Ultra V-Rated** (`difficulty_unlock_flags` bit `0x02`) and playable **Alastor**.
- Clear **Ultra V-Rated** to unlock **Super Joe** (infinite VFX gauge) and **Captain Blue**.

## 3. XInput Controller & VFX L/R Trigger Mapping

**Q: My Slow (`L`) or Mach Speed (`R`) trigger feels unresponsive on an Xbox/XInput controller.**  
By default (`Standard GC` preset), analog triggers `LT` and `RT` preserve full `0–255` pressure and assert the digital click threshold at `>= 170`. If you prefer instant digital activation for fast boss fights:
- Switch to the **`Bumper VFX`** preset (maps Slow to `LB` and Mach Speed to `RB`), or
- Lower the trigger actuation threshold in the controller calibration settings.

**Q: My non-XInput / DirectInput USB gamepad is not responding.**  
`vj_input_mapper` polls XInput (`1.4`/`1.3`/`9.1.0`) first and automatically falls back to WinMM (`joyGetPosEx`). Ensure the controller is plugged in before launch, and verify the radial stick deadzone (default `0.15`) is not set too high.

## 4. Graphics Backends: Vulkan 1.3 vs. Direct3D 11 Fallback

**Q: When should I switch from Vulkan 1.3 to Direct3D 11?**  
Vulkan 1.3 is recommended on modern GPUs for lowest driver overhead. Switch to Direct3D 11 (`--backend d3d11`) if:
- You are running on older integrated GPUs or drivers without Vulkan 1.3 support, or
- You encounter swapchain/overlay conflicts with third-party recording tools.  
Both backends maintain feature-parity GX rendering, 16:9 / 21:9 true widescreen, and 4:3 FMV pillarbox isolation.

**Q: How do I get the sharpest 4K cel-shading outlines without shimmering?**
1. Set internal resolution scale to **3x (1440p)** or **4x (4K)** in the launcher.
2. Enable **4x MSAA** (hardware multisampling) for crisp black comic ink outlines; use **FXAA** only on bandwidth-constrained GPUs.
3. Keep 2D HUD and HD localization overlay on uniform scaling (`scale_x == scale_y`) so comic text outlines stay sharp and unstretched.

## 5. Zero-Motion Static Launcher Shortcuts (`DEC-004`)

The `960x600` native Win32 launcher strictly forbids timers, fades, and micro-animations (`DEC-004`) for instant response and accessibility:

| Shortcut / Action | Function |
| :--- | :--- |
| **Drag & Drop `.iso` / `.gcm`** | Immediately probe disc ID, region, video standard, and Sweet Mode |
| **`Tab` / `Shift+Tab` / Arrow Keys** | Move high-contrast static focus rectangle |
| **`Enter` / `Space`** | Activate focused button or toggle |
| **`Left` / `Right` / `+` / `-` / Wheel** | Adjust Master Volume in 5% increments |
| **`PageUp` / `PageDown` / Wheel** | Discrete static paging for long status or diagnostic notes |
| **`Ctrl+S`** | Save `config/game_settings.json` (normalizes relative & Proton `Z:/` paths) |
| **`F5`** | Re-probe the currently selected disc image |
| **`Esc`** | Cancel and close the launcher |

## 6. Audio, Saves & Quick Diagnostics

- **Crackling audio during Slow / Mach Speed**: Confirm Windows audio output is set to `48 kHz` stereo; the 64-voice Dolphin AX mixer resamples `32 kHz -> 48 kHz` with continuous phase across subframes.
- **Corrupted save recovery**: Every write creates an atomic `.tmp` staging file and rotates a `.bak` backup with IEEE 802.3 CRC32 verification. If the primary save fails checksum validation, the save manager automatically recovers from `.bak`.
- **Headless smoke test**: Run `.\vj_port.exe --headless --iso path/to/your_disc.iso --aspect 16:9 --frames 30` to verify boot, rendering, and configuration without opening a window.

# Viewtiful Joe WinPort — Controls, Input Remapping & Multi-Region Compatibility Guide

[简体中文](CONTROLS_AND_REGION_COMPAT.zh-CN.md) · [Compatibility Matrix](COMPATIBILITY_MATRIX.md) · [User Guide](USER_GUIDE.md) · [README](../README.md)

> **Source of Truth**: `src/runtime/vj_input_mapper.hpp`, `src/launcher/vj_controller_remap_model.hpp`, and `src/runtime/vj_region_compat.hpp`.

## 1. GameCube -> XInput & Keyboard Control Mapping

Every GameCube controller input maps onto the standard 12-byte Dolphin `PADStatus` structure (`GcPadStatus`), supporting hot-plugged XInput gamepads, WinMM HID fallback (`JOYINFOEX`), and full keyboard play.

| GameCube Input | Bitmask | In-Game Action | XInput Default (`StandardGc`) | Keyboard (`WASD-JKL`) |
| :--- | :---: | :--- | :--- | :--- |
| **`L`** | `0x0040` | **VFX Slow** | Left Trigger (`LT`) | `Q` / `LShift` |
| **`R`** | `0x0020` | **VFX Mach Speed** | Right Trigger (`RT`) | `E` / `RShift` |
| **`Z`** | `0x0010` | **VFX Zoom In** | Right Bumper (`RB`) | `O` / `U` |
| **`A`** | `0x0100` | Jump / Double Jump / Confirm | `A` | `Space` / `K` |
| **`B`** | `0x0200` | Dodge / Shocking Pink / Cancel | `B` | `L` |
| **`X`** | `0x0400` | Kick (High / Air Joe) | `X` | `I` |
| **`Y`** | `0x0800` | Punch (High / Red Hot One Hundred) | `Y` | `J` |
| **`START`** | `0x1000` | Pause Menu / Skip Cutscene | `Start` (or `Guide` optional) | `Enter` |
| **Control Stick** | Analog | Move / High-Low Dodge (`Up`/`Down`) | Left Stick | `W` / `A` / `S` / `D` |
| **C-Stick** | Analog | Camera Pan / Zoom Nudge | Right Stick | Arrow Keys |
| **D-Pad** | `0x0001..0x0008` | Menu Navigation / Quick Items | D-Pad | Arrow Keys |

### Built-In Controller Presets (`ControllerRemapModel`)

1. **`TypeA_Classic` (`StandardGc`)**: Faithfully mirrors the GameCube controller (`LT` = Slow, `RT` = Mach Speed, `RB` = Zoom In).
2. **`TypeB_Swapped` (`BumperVfx`)**: Moves VFX Slow/Mach onto `LB`/`RB` for instant digital actuation without trigger travel.
3. **`TypeC_Modern` (`ClassicAction`)**: Aligns face buttons to modern action-brawler conventions while keeping VFX powers on shoulders/triggers.

## 2. Stick Calibration, Trigger Curves & Rumble

All calibration values are configurable in the static launcher (`config/game_settings.json`) and evaluated deterministically:

- **Inner / Outer Deadzone**: Default radial inner deadzone `0.15` (`15%`, range `0.00..0.50`) and outer deadzone `0.95`; supports both `Radial` and `Axial` deadzone shapes with authentic GameCube octagonal stick clamping.
- **VFX Trigger Actuation**: Configurable analog onset threshold (default `0.18..0.35`) and full-press digital click threshold (`0.92`) so Slow (`L`) and Mach Speed (`R`) engage crisply on both hall-effect and standard triggers.
- **Rumble Feedback**: Supports Dolphin `PadMotorCommand` (`Stop`, `Rumble`, `StopHard`) scaled by `vibration_strength` (`0.0..1.0`).
- **Conflict Guard**: `ControllerRemapModel::detect_conflicts()` prevents saving duplicate host bindings to two different GameCube actions.

## 3. Multi-Region Differences: `GVFJ08` vs `GVFE08` vs `GVFP08`

| Feature / Behavior | `GVFJ08` (NTSC-J *Revival*) | `GVFE08` (NTSC-U) | `GVFP08` (PAL50) | `GVFP08` (PAL60) |
| :--- | :--- | :--- | :--- | :--- |
| **BI2 Region Code** | `0` (Japan) | `1` (North America) | `2` (Europe) | `2` (Europe) |
| **Sweet Mode Difficulty** | **Available** (Revival exclusive, gentler enemy pacing & damage) | Not present | Not present | Not present |
| **Video Standard** | `VI_NTSC` (`59.94 Hz`) | `VI_NTSC` (`59.94 Hz`) | `VI_PAL` (`50.00 Hz`) | `VI_EURGB60` (`59.94 Hz`) |
| **Frame Period** | `16,683 us` (`525` lines) | `16,683 us` (`525` lines) | `20,000 us` (`625` lines) | `16,683 us` (`525` lines) |
| **Active XFB Height** | `480 px` | `480 px` | `528 px` | `480 px` |
| **AX Audio Subframes / VI** | `~3.337` (5ms @ 32 kHz) | `~3.337` (5ms @ 32 kHz) | **Exact `4.000`** (`640` samples/VI) | `~3.337` (5ms @ 32 kHz) |
| **Anchor Binding Mode** | `VerifiedStaticAndSignature` (Rev 0 `.text` span `0x1F3660`) | `SdkSignatureAndGenericProjection` (Safe Mode) | `SdkSignatureAndGenericProjection` (Safe Mode) | `SdkSignatureAndGenericProjection` (Safe Mode) |
| **Save Isolation Path** | `saves/GVFJ08/card_a.raw` | `saves/GVFE08/card_a.raw` | `saves/GVFP08/card_a.raw` | `saves/GVFP08/card_a.raw` |

### Gameplay & Audio Notes Across Regions

- **Sweet Mode (`GVFJ08`)**: Detected automatically from the disc header; the static launcher highlights the Sweet Mode badge, and `g_sys + 0x00D4` unlock flags (`V-Rated` bit `0x01`, `Ultra V-Rated` bit `0x02`) operate identically alongside Sweet/Kids/Adult.
- **PAL50 vs PAL60 (`GVFP08`)**: Setting `prefer_pal60 = true` (default) locks PAL copies to `59.94 Hz` (`480p` XFB) for authentic arcade speed on modern monitors. Switching to `PAL50` adjusts VI pacing to `50.00 Hz` (`20,000 us`) and locks the Dolphin AX audio mixer to exactly `4.0` 5ms subframes (`640` samples) per VI retrace to prevent pitch drift or buffer underruns.
- **Memory Card Isolation**: Virtual Memory Card files are isolated per 6-character GameID so NTSC-J, NTSC-U, and PAL saves never overwrite or corrupt each other.

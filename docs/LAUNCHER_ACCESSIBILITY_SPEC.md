# Viewtiful Joe WinPort — DEC-004 Zero-Motion Launcher & Windows Accessibility Specification

[Architecture Guide](ARCHITECTURE.md) · [Launcher Design Brief](../src/launcher/DESIGN_BRIEF.md) · [`vj_launcher_window.hpp`](../src/launcher/vj_launcher_window.hpp) · [`vj_launcher_accessibility_panel.hpp`](../src/launcher/vj_launcher_accessibility_panel.hpp) · [README](../README.md)

> **Scope**: Engineering specification for the static `960x600` comic-book Win32 + GDI launcher (`DEC-004`), Per-Monitor DPI v2 physical-pixel scaling, high-contrast comic palettes, photosensitive strobe flash dampening, and hold-versus-toggle VFX ergonomics.

## 1. DEC-004 Zero-Motion Static UI Engineering

The launcher in `src/launcher/` is strictly **zero-motion**:

- **Zero Timers & Zero Animations**: No frame loops, no easing curves, no hover glow pulses, and no alpha fade transitions. `A11yStaticCompliance` (`vj_launcher_accessibility_panel.hpp`) encodes `zero_motion_static_only = true`, `uses_timers = false`, `uses_animations = false`.
- **Automated Audit Gate**: `tools/ngc_audit.py --check-launcher-static` scans every C/C++ file under `src/launcher/` and fails CI if any timer or window-animation Win32 symbol appears.
- **4-State Instant Repaint Model**: Every interactive control transitions instantaneously between `Normal`, `Hover`, `Focused`, and `Pressed` via solid palette and 3px ink-border swaps (`#101014` ink black, `#E62117` hero crimson, `#FFD21E` VFX gold, `#FFFDF8` paper cream, `#1B2036` deep cel navy, `#38C6F4` cel cyan).
- **Crisp Double-Buffered GDI Painting**: Offscreen memory DC blitted via `BitBlt` with `DT_NOPREFIX` to prevent flicker and preserve literal `&` characters in ISO paths or labels.
- **Full Keyboard & Discrete Scroll Ergonomics**:
  - Focus navigation (`FocusNavDirection`): `Tab` / `Shift+Tab`, Arrow keys (`Up`/`Down`/`Left`/`Right`), `Home` (`First`), and `End` (`Last`).
  - Global shortcuts (`LauncherShortcut`): `Ctrl+S` (Save), `F5` (Reprobe ISO), `Esc` (Cancel/Exit), plus `WM_DROPFILES` drag-and-drop ISO selection.
  - Discrete `WM_MOUSEWHEEL` scrolling (`kWheelNotchDelta = 120`, `kDefaultHintWindowCols = 68`) steps hint text in deterministic discrete increments with zero smooth-scroll inertia.

## 2. Per-Monitor DPI v2 Physical-Pixel Scaling (`DpiMetrics`)

`DpiMetrics` (`src/launcher/vj_launcher_window.hpp`) converts logical `960x600` layout coordinates into exact 1:1 physical pixels across `100 percent` (`96 DPI`) through `400 percent` (`384 DPI`):

| DPI Setting | Scale Factor | Logical Canvas | Physical Canvas (`canvas_width_px` x `canvas_height_px`) |
| :---: | :---: | :---: | :---: |
| `96` (`kBaseDpi`) | `1.00x` | `960 x 600` | `960 x 600` |
| `120` | `1.25x` | `960 x 600` | `1200 x 750` |
| `144` | `1.50x` | `960 x 600` | `1440 x 900` |
| `192` | `2.00x` | `960 x 600` | `1920 x 1200` |
| `384` (`kMaxDpi`) | `4.00x` | `960 x 600` | `3840 x 2400` |

- `DpiMetrics::scale()` uses integer half-up rounding with a minimum 1 px floor for non-zero strokes so 3px comic ink borders never collapse on fractional DPI monitors.
- `DpiMetrics::unscale()` maps physical mouse hit-test coordinates back into logical `960x600` space for `LauncherModel::hit_test()`.

## 3. High-Contrast Comic Palettes & Subtitle Scaling (`VjLauncherAccessibilityPanel`)

`VjLauncherAccessibilityPanel` (`src/launcher/vj_launcher_accessibility_panel.hpp`) provides headless-testable, JSON-persisted accessibility controls decoupled from Win32 headers:

- **Subtitle Scale (`subtitle_scale_percent`)**: Clamped to `[100, 150]` percent (`kMinSubtitleScalePct = 100`, `kMaxSubtitleScalePct = 150`), exposed as `subtitle_scale_factor()` (`1.00f`..`1.50f`) to the HD comic localization overlay.
- **Comic Speech-Bubble Contrast Presets (`A11yContrastPreset`)**:
  - `StandardComic`: Classic cream paper (`#FFFDF8`) with ink-black lettering (`#101014`) and 2px outline (`wcag_contrast >= 18.0`).
  - `HighContrastDarkInk`: High-contrast dark ink surface with crisp light text and optional `bold_comic_outline` thickening.
  - `HighContrastYellowOnBlack`: High-visibility VFX gold/yellow lettering on solid black for low-vision readability.
- **WCAG Contrast Verification**: `compute_wcag_contrast(rgba_a, rgba_b)` computes sRGB-linearized relative luminance ratios deterministically to verify AAA legibility across presets.

## 4. Photosensitive Strobe Flash Dampening (`A11yFlashDampenLevel`)

High-intensity combat effects (VFX Burnout demorph flashes, Zoom-In spotlight bursts, and boss impact strobes) are attenuated through `dampen_strobe_flash(float raw_flash_01)`:

| Level (`A11yFlashDampenLevel`) | Behavior |
| :--- | :--- |
| `Off` | Unmodified original luminance gain (`1.00x`). |
| `Moderate` | Caps peak strobe luminance gain (`max_strobe_luma_gain()`) to soften sudden full-screen brightness spikes. |
| `StrictPhotosensitive` | Aggressive ceiling on full-screen flash luma gain for photosensitive comfort without obscuring gameplay readability. |

## 5. Hold-vs-Toggle VFX Ergonomics (`A11yVfxAssistMode`)

Original GameCube gameplay requires sustained trigger holds (`L` for Slow, `R` for Mach Speed, `Z` for Zoom), which can cause finger fatigue during extended sessions. `A11yVfxAssistMode` offers four ergonomic profiles:

- **`HoldStandard`**: Original press-and-hold trigger behavior.
- **`ToggleSlow`**: Single press toggles Slow (`L`) on/off; Mach Speed remains hold.
- **`ToggleMachSpeed`**: Single press toggles Mach Speed (`R`) on/off; Slow remains hold.
- **`ToggleAllVfx`**: Single press toggles Slow, Mach Speed, and Zoom independently (automatically cancelling on Burnout).

All preferences serialize cleanly via `serialize_json()` / `save_to_file()` into local user config without ever writing non-empty local paths into tracked `*.template.json` files.

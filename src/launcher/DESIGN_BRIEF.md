# Viewtiful Joe Revival (GVFJ08) — Static Comic Launcher UI Design Brief & M3 Comic L10n Palette Plan

> **HARD RULE (DEC-004)**: ZERO animations, ZERO transitions, ZERO easing, ZERO hover pulse/glow micro-motion.
> C++ implementation in `src/launcher/` MUST NOT begin until the static visual concept mockup is generated and approved by the user.

---

## 1. Static Comic-Style Launcher UI Specification (960 × 600, Zero-Motion)

### Visual Theme & Palette (Original Comic / Film-Reel Aesthetic)
| Role | Hex | Usage |
| :--- | :--- | :--- |
| **Comic Ink Black** | `#101014` | 3px solid panel borders, hard 4px offset drop shadows (zero blur), primary typography outlines |
| **Hero Crimson** | `#E62117` | Header action banner, primary "LAUNCH / 开始游戏" CTA button, active tab underline |
| **VFX Gold** | `#FFD21E` | Film-reel sprocket trim, active option highlights, secondary accents, badge tags |
| **Comic Paper Cream** | `#FFFDF8` | Main settings panel surface, high-contrast control backgrounds |
| **Deep Cel Navy** | `#1B2036` | Outer window frame, film-strip border rails, inactive tab surface |
| **Cel Cyan** | `#38C6F4` | Status indicator ("ISO Verified: GVFJ08 Rev 0"), info badges |

### Layout Blueprint (3-Zone Comic Panel Grid, Fixed 960×600)
1. **Top Hero Header Strip (960 × 116 px)**
   - Left/Center: Bold comic-book title banner **"VIEWTIFUL JOE: REVIVAL — PC NATIVE PORT"** with slanted halftone red/gold backdrop and 35mm film-strip sprocket holes along top and bottom edges.
   - Right: Static status badge showing detected ISO fingerprint (`GVFJ08 · NTSC-J · READY` or `NO ISO SELECTED`).
2. **Main 2-Column Settings Panel (960 × 404 px, 3px ink-bordered comic frames)**
   - **Left Column — Display & Graphics (460 px)**:
     - Graphics Backend: `Vulkan 1.3` / `Direct3D 11` (instant segmented toggle)
     - Output Resolution: `1280×720`, `1920×1080`, `2560×1440`, `3840×2160`
     - Internal EFB Scale: `1x (Native 480p)`, `2x`, `3x`, `4x`, `5x`, `6x`
     - Aspect Ratio: `4:3 Original`, `16:9 True Widescreen`, `21:9 Ultrawide`
     - Window Mode: `Windowed`, `Borderless Fullscreen`, `Exclusive Fullscreen`
     - Anti-Aliasing: `Off`, `MSAA 2x`, `MSAA 4x`, `MSAA 8x`, `FXAA`
     - Frame Limiter / VSync: `60Hz Lock (59.94Hz NTSC)` checkbox + `VSync` checkbox
   - **Right Column — ISO, Language & Controls (460 px)**:
     - Game ISO Path: Read-only path display + instant `Browse ISO...` button (writes only to local `config/vj_settings.json`)
     - Language / Localization: `简体中文 (漫画高清覆层)`, `日本語 (Original)`, `English` + `HD Comic Font Overlay` toggle
     - Audio: Master Volume slider (0–100%) + Mute checkbox
     - Controller (XInput): Enable XInput checkbox, Preset (`Standard GC`, `Bumper VFX`, `Classic Action`), Vibration toggle
3. **Bottom Action Bar (960 × 80 px, Deep Cel Navy + Film Sprockets)**
   - Left: `Save Settings` (Gold `#FFD21E`, 3px black ink border) + `Reset Defaults` (Paper Cream `#FFFDF8`)
   - Right: Prominent **`LAUNCH GAME / 启动游戏`** button (Hero Crimson `#E62117`, bold white comic lettering, 4px hard black shadow; instant color inversion on press, **zero animation**).

### Image-Engine Prompt for Static Concept Mockup (For Coordinator / User Approval)
> Clean flat 2D desktop game launcher UI mockup, 960x600 aspect ratio, American/Japanese cel-shaded comic book style inspired by classic red-and-yellow tokusatsu film-reel action aesthetics. Crisp 3px solid black ink borders, hard flat comic drop shadows, subtle halftone dot texture in the top red-and-gold header banner with 35mm cinema film sprocket holes along top and bottom rails. Two-column cream comic-panel settings grid with crisp readable controls for Graphics Backend (Vulkan 1.3 / Direct3D 11), Resolution (1920x1080), Internal EFB Scale (1x to 6x), Aspect Ratio (16:9 True Widescreen), Anti-Aliasing (MSAA 4x + FXAA), 60Hz Frame Lock, ISO Picker, and Language Selector (简体中文 / 日本語 / English). Bottom dark navy bar with bold red "LAUNCH GAME" button and gold "SAVE" button. Static high-contrast UI design, sharp vector edges, no motion blur, no 3D perspective tilt, no glow effects.

---

## 2. M3 Comic-Style Localization Font & Palette Analysis Plan (`src/l10n/`)

1. **Original Framebuffer Color Sampling (M2/M3 via `--mcp-stdio`)**:
   - Capture raw 4:3 title screen, dialogue speech bubbles, VFX tutorial banners, and pause/HUD menus via `Win32D3D11Host` / `Win32VulkanHost` `capture_framebuffer_rgba8`.
   - Sample exact foreground fill RGB, stroke/outline RGB, and drop-shadow alpha for each UI category and update `vj::l10n::ComicPaletteToken` in `src/l10n/vj_l10n.hpp` so Chinese overlay colors match the original Japanese/English artwork 1:1.
2. **Comic CJK Font Selection & Rendering**:
   - Use bold, punchy comic-compatible CJK font weights (`FW_EXTRABOLD`, configurable via `vj::l10n::ComicTextStyle`) with our 2px dilated comic ink outline (`outline_px = 2`) and 1.5px hard drop shadow.
   - Support optional external user-supplied `.ttf`/`.otf` comic font loading via Win32 `AddFontResourceExW(..., FR_PRIVATE, 0)` without bundling any copyrighted fonts in the repository.
3. **Dual-Backend Parity**:
   - Both Vulkan 1.3 and Direct3D 11 consume `vj::l10n::rasterize_utf8_text_rgba8` and `vj::clamp_overlay_text_rect`, ensuring identical comic ink outline thickness, palette accuracy, and safe-zone edge clamping across both backends.

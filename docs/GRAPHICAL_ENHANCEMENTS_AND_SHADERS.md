# Viewtiful Joe: Revival (`GVFJ08`) — True Widescreen, Sobel Cel-Outline & Vulkan/D3D11 Shaders

> **Language**: English · [简体中文](GRAPHICAL_ENHANCEMENTS_AND_SHADERS.zh-CN.md)  
> **Source References**: [Dual-Backend Parity Notes](gfx_backend_parity_notes.md) · [GX Render Coordinator](../src/gfx/vj_gx_render_coordinator.hpp) · [Widescreen & Scissor Guard](../src/gfx/vj_widescreen_scissor_guard.hpp)

This document explains how the native Windows x64 C++20 renderer preserves *Viewtiful Joe*'s signature comic-book visual identity across `4:3`, `16:9`, and `21:9` displays while maintaining feature parity between **Vulkan 1.3** and **Direct3D 11**.

## 1. True Widescreen: 3D Perspective Expansion vs. 2D Ortho Clamping

Implemented in [vj_widescreen_scissor_guard.hpp](../src/gfx/vj_widescreen_scissor_guard.hpp) (`vj::gfx::VjWidescreenScissorGuard`), the projection split classifies incoming GameCube `4x4` projection matrices (`classify_projection`) before applying aspect adaptation:

| Projection Kind | Adaptation Policy (`adapt_projection`) | Visual Result |
| :--- | :--- | :--- |
| **3D Perspective (`Perspective3D`)** | Divides `m[0][0]` by `widescreen_expand_factor()` (`1.333x` for `16:9`, `1.75x` for `21:9`) | True **Hor+** 3D camera FOV expansion showing wider theater curtains and arena geometry |
| **2D Orthographic (`Ortho2D`)** | Expands symmetric left/right clip bounds around center (`compute_centered_hud_ortho()`, e.g., `[-106.67, 746.67]` at `16:9`) | Preserves exact `1.0` HUD pixel aspect ratio (`hud_pixel_aspect_ratio == 1.0f`) with zero horizontal stretching |
| **HVQM4 FMV Cutscenes** | Locks viewport & scissor via `compute_fmv_43_rect(surface_w, surface_h)` | Clean centered `4:3` pillarbox isolation inside `16:9` and `21:9` displays |
| **2D VFX Film Masks** | Clamps GameCube `640x480` scissor rectangles via `adapt_scissor_box()` | Prevents edge bleed and negative-origin scissor clipping (`PARITY-06`) |

## 2. Scale-Compensated Sobel Cel-Shading Ink Outlines (`1x` .. `6x`)

Higher internal EFB resolution scales (`1x` native `480p` up to `6x` `4K+`) naturally thin single-texel screen-space ink outlines if left uncompensated. `VjGxRenderCoordinator` ([vj_gx_render_coordinator.hpp](../src/gfx/vj_gx_render_coordinator.hpp)) coordinates `set_internal_scale(1..6)` across the post-process pipeline:

1. **Resolution-Aware Edge Kernel**: Scales Sobel edge-detection sampling offsets proportionally to `internal_scale` (`1x` .. `6x`) so *Viewtiful Joe*'s thick black comic ink silhouettes retain consistent visual weight at `1080p`, `1440p`, and `4K`.
2. **Pre-Present Render Packet**: `prepare_pre_present_frame()` steps `CameraDirectorModel` (handling `Zoom In` FOV tightening and hit-stop camera shake), projects comic particles (`ComicParticlePool`), resolves HD texture replacements via `VjHdAssetsBridge` with automatic fallback, and plans post-process + VFX overlay passes in one deterministic packet.
3. **Anti-Aliasing Harmony**: Supports `MSAA` (`2x` / `4x` / `8x`) alongside optional `FXAA` (`FxaaConstantsCPU`, 32-byte `alignas(16)` UBO) without blurring comic ink thresholds.

## 3. Flipper TEV to HLSL / SPIR-V Dual-Backend Parity

Both **Vulkan 1.3** and **Direct3D 11** backends adhere to the locked acceptance matrix in [gfx_backend_parity_notes.md](gfx_backend_parity_notes.md):

- **Front-Face Winding (`PARITY-02`)**: Vulkan strictly retains `VK_FRONT_FACE_COUNTER_CLOCKWISE` with negative viewport height (`-vh`) to match D3D11's `FrontCounterClockwise = TRUE` with `+vh`, guaranteeing identical 2D font and 3D character winding.
- **16-Byte Aligned UBO Contract**: `GXSceneConstantsCPU` (`192` bytes, `alignas(16)`) packs `uProjection`, `uModelView`, `uTevColor0`, `uKonstColor` (`PARITY-05`), viewport size, and Flipper BP `0xF3` alpha-compare bits (`PARITY-03`) identically across HLSL and GLSL 450 / SPIR-V.
- **Blend, Depth & Write-Mask Parity (`PARITY-04`, `PARITY-08`, `PARITY-09`)**: Dynamic pipeline/blend caches map all 8 Flipper `GXBlendFactor` modes, `GX_BM_SUBTRACT`, all 8 `ZMODE` comparison functions, and 4-bit color/alpha write masks (`0x0`, `0x7`, `0x8`, `0xF`) identically on both APIs.
- **HLSL Reserved Keyword Hygiene**: `verify_cel_shader_hygiene()` enforces that generated HLSL shader strings never declare variables or parameters named `pass`, `in`, `out`, or `sample`, preventing D3DCompile syntax failures.

## 4. Slow / Mach Speed / Zoom In VFX Film Overlays

VFX states modulate both the 3D shader grade and the 2D comic film frame:

- **Slow**: Applies cool cinematic film-grain/frame-border tinting while keeping 3D geometry sharp and HUD counters legible.
- **Mach Speed**: Activates fiery warm color grading and afterimage trails coordinated with `ComicParticlePool` bursts.
- **Zoom In**: Tightens camera FOV smoothly via `CameraDirectorModel` and frames the focal action inside a centered comic spotlight mask without distorting 2D overlays.

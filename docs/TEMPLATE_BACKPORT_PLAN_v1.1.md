# `ngc-winport-template` v1.1 Generic Architecture Backport Plan

> **Scope**: Game-agnostic C++20 / Win32 / Vulkan 1.3 / Direct3D 11 platform core evolution for `ngc-winport-template`.  
> **Coupling Policy**: 100% Layer A / Layer B generic modules. Zero per-game memory addresses, zero studio-specific archive formats, zero game titles, and zero copyrighted assets.

---

## 1. Executive Summary & Architectural Goals

This plan specifies the v1.1 backport package for `ngc-winport-template`, consolidating production-verified fixes across graphics parity, Dolphin OS HLE scheduling, HD localization overlay safety, high-DPI zero-motion Win32 launcher UI, and CI/MCP verification gates. Every item below integrates cleanly with the existing 4-card `include/ngc_game_adapter.hpp` contract without breaking backwards compatibility.

---

## 2. Backport Workstreams (Layer A & Layer B)

### 2.1 GX FIFO & Dual-Backend Graphics Parity (Vulkan 1.3 + Direct3D 11)
- **BP Register & State Accuracy (`CMODE0` / `ZMODE` / `SU_SSIZE`)**:
  - Synchronize `CMODE0` (blend enable, src/dst factors, subtract/logic-op), `ZMODE` (depth test, compare function, depth write), `AlphaCompare`, and `Konst` color registers into a single 192-byte `std140`-locked UBO verified by compile-time `static_assert(offsetof(...))`.
  - Fix `SU_SSIZE` (`0x30`..`0x37`) texture coordinate scale/wrap decoding so non-power-of-two and tiled 2D/UI sprites sample accurately without half-texel drift.
  - Lock `GXInit` default register state without hooking `GXInit()` itself (preserving pure entry-point HLE hygiene).
- **2D Winding & Pipeline Parity (`VK_FRONT_FACE_COUNTER_CLOCKWISE`)**:
  - Standardize `VK_FRONT_FACE_COUNTER_CLOCKWISE` across Vulkan 1.3 graphics pipelines (coupled with negative-height viewport flip) so 2D screen-space quads, cel-outline passes, and 3D meshes share identical front/back culling behavior with Direct3D 11.
  - Extend dynamic `PipelineKey` bitfields to encode outline depth-bias states with identical slope/constant bias parameters across D3D11 and Vulkan.
- **Frame Capture & Minimized-Window Hardening**:
  - Insert explicit `VkSubpassDependency` and `COLOR_ATTACHMENT_WRITE -> TRANSFER_READ` image barriers before offscreen RGBA8 readback (`capture_framebuffer_rgba8`).
  - Guard `0x0` minimized swapchain extents (`IsIconic` / zero-area rect) and drain pending staging uploads cleanly on resize or device reset.
- **EFB/Texture Decoder & Runtime Sanitizer**:
  - Optimize GC tile-stride decoders (`I4`/`I8`/`IA4`/`IA8`/`RGB565`/`RGB5A3`/`RGBA8`/`CI4`/`CI8`/`CMPR`) with edge clipping for odd/non-tile-aligned dimensions and stack pre-decoded TLUT tables.
  - Enforce `RuntimeConfig::sanitize()` clamping internal EFB scale (`1x`–`6x`), power-of-two anisotropic filtering (`1x`–`16x`), valid MSAA/FXAA presets, and NaN/Inf float safety.

### 2.2 Dolphin OS HLE, Blocking Message Flush & Multi-Region Safety
- **Async Callback Flush on `OSReceiveMessage(OS_MESSAGE_BLOCK)`**:
  - When a guest thread calls `OSReceiveMessage` with `OS_MESSAGE_BLOCK` on an empty queue, immediately pump pending asynchronous DVD, CARD, and `OSAlarm` completion callbacks before yielding or re-evaluating the queue, eliminating cooperative-fiber deadlocks during asset streaming.
- **OSHeap & Cooperative Fiber Scheduler Hardening**:
  - Enforce free-list coalescing, canary boundary checks, and bounded stack-frame inspection in the OSHeap / cooperative fiber layer so multi-thread stress workloads remain ASan/UBSan clean.
- **Multi-Region & PAL 50/60Hz Safe Degradation**:
  - Parameterize `ViTimingParams` for `NTSC60` (`59.94 Hz`, `16683 us`, `525` lines, `480` XFB), `PAL50` (`50.00 Hz`, `20000 us`, `625` lines, `528` XFB, `4.0` AX 5ms subframes/VI), and `PAL60` (`59.94 Hz`, `VI_EURGB60`).
  - Verify mounted disc `boot.bin` Game ID, revision, BI2 region, and `.text` span; automatically invoke `sanitize_adapter_for_region()` to strip static hooks and fall back to SDK signature matching + generic GX projection override on unknown revisions or cross-region discs.

### 2.3 HD Localization Overlay & `OverlayScope` Stylized Art Protection
- **Stylized Art Filtering (`OverlayScope`)**:
  - Classify incoming font/text draw calls by `OverlayScope` (HUD, Dialogue, Menu, System, StylizedArtSkip) so 3D-rendered or stylized bitmap title art is skipped by default instead of being overwritten by flat 2D text overlays.
- **Safe-Zone Clamping & Oscillation-Free Layout**:
  - Project overlay safe boxes with uniform scaling (`scale_x == scale_y`) across `4:3`, `16:9`, and `21:9` viewports while respecting portrait and film-border margins.
  - Deduplicate per-frame overlay entries via FNV-1a composite keys (`source_key`, `display_text`, `page_index`, `scope`) and apply deterministic vertical collision avoidance (`>= 4px` separation) to eliminate frame-to-frame text jitter.
- **Generic Locale Validator**:
  - Validate UTF-8 (no BOM), balanced inline color/control tags, non-empty page breaks, cross-locale placeholder parity, and CJK/ASCII column-width warnings in CI.

### 2.4 Zero-Motion High-DPI Static Launcher & Path Normalization
- **Strictly Static Zero-Motion Win32 GDI Architecture**:
  - Prohibit all timer- or fade-based UI APIs (`SetTimer`, `KillTimer`, `WM_TIMER`, `AlphaBlend`, `AnimateWindow`, `timeSetEvent`) in `src/launcher/`. All interaction uses instant 4-state palette swaps (`Normal` / `Hover` / `Focused` / `Pressed`) over double-buffered GDI `BitBlt`.
- **High-DPI Clarity (`GetDpiForWindow`)**:
  - Dynamically resolve `SetProcessDpiAwarenessContext`, `GetDpiForWindow`, and `AdjustWindowRectExForDpi` from `user32.dll` (with `GetDeviceCaps(LOGPIXELSX)` fallback), handle `WM_DPICHANGED`, and render directly at physical pixel dimensions `(cw, ch)` with scaled fonts and strokes—eliminating blurry `StretchBlt` upscaling.
- **Accessibility & Discrete Scrolling**:
  - Provide complete `Tab` / `Shift+Tab` / 2D Arrow / `Home` / `End` focus navigation with a high-contrast static inner focus ring, `WM_MOUSEWHEEL` UTF-8-safe discrete pagination for long status/hint strings, `WM_DROPFILES` disc probing, and `Ctrl+S` / `F5` / `Esc` shortcuts.
- **Cross-Platform & Proton `Z:/` Path Normalization**:
  - Upgrade `include/ngc_config_path.hpp` with lexical `.` / `..` normalization, duplicate slash folding, Wine/Proton `Z:/` prefix detection and POSIX fallback, and clean empty `iso_path` template contract validation.

### 2.5 Embedded `--mcp-stdio` Diagnostics & CI Compliance Gates
- **Read-Only `runtime_diag` MCP Tool**:
  - Extend `IMcpDebugTarget` with a backwards-compatible default virtual `mcp_runtime_diag()` exposing current PC, active `OSThread` count/states, `arena_lo`/`arena_hi`/`free_arena_bytes`, `pending_dvd_callbacks`, and submitted `GXDrawBatch` count.
- **Automated Static Gates (`ngc_audit.py` & `ci_local_verify.py`)**:
  - Add `--check-launcher-static` to `tools/ngc_audit.py` to enforce zero-motion launcher hygiene automatically.
  - Add `--check-sync` / `--sync-only` to `tools/ci_local_verify.py` to guarantee 100% alignment of unit-test executable targets across `CMakeLists.txt`, Windows `.bat` fallback scripts, and GitHub Actions YAML.
  - Enforce a pre-archive zero-copyright staging check in CI before generating portable release ZIP packages.

---

## 3. Layer Isolation Boundary Check

| Layer | Inclusion in `ngc-winport-template` v1.1 | Boundary Rule |
| :--- | :---: | :--- |
| **Layer A (Generic Core)** | Included directly | Zero game-specific symbols; lives in `namespace ngc` |
| **Layer B (Parameterized Adapters)** | Included via `NgcGameAdapter` hooks | All addresses, control codes, palettes, and region tables injected by consumer repo |
| **Layer C (Per-Game RE & Assets)** | Strictly excluded | Symbol maps, lifted `.dol`/`.rel` code, proprietary archive parsers, and game script dictionaries stay in downstream port repos |

---

## 4. Verification & Merge Criteria for `ngc-winport-template`

1. **Zero-Warning Dual-Compiler Build**: Clean compile under MSVC x64 (`/std:c++20 /W4 /WX`) and GCC/Clang (`-std=c++20 -O2 -Wall -Wextra -Wpedantic -Werror -Wshadow -fsanitize=address,undefined`).
2. **Automated Compliance Gate**: `python tools/ngc_audit.py . --check-todos --check-launcher-static` returns `0` violations (zero copyrighted files, zero hardcoded drive paths, zero forbidden launcher motion APIs, zero unverified static addresses).
3. **Manifest & Unit-Test Parity**: `python tools/ci_local_verify.py --repo . --check-sync` confirms 100% target alignment and 100% pass across all C++ and Python unit suites.

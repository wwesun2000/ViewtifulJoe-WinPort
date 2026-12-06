# Viewtiful Joe: Revival (GVFJ08) — Developer Architecture Guide

> **Target Platform**: Windows x64 (`MSVC /std:c++20 /utf-8 /W4 /bigobj`, GCC C++20 verification)  
> **Companion References**: `docs/ARCHITECTURE.md`, `docs/GVFJ08_RUNTIME_STATE_MAP.md`, `re_data/re_anchors_phase4_gameplay.json`  
> **Compliance Policy (`DEC-002`)**: Strictly zero-copyright frontend. Never commit `.iso`, `.gcm`, `.dol`, `.rel`, `.eff`, `.bkr`, `.sbb`, `.tpl`, `.h4m`, or disassembly dumps.

## 1. Zero-Copyright Architecture & ISO Stream Flow

The repository ships **zero** proprietary game assets or binaries. At runtime, the user mounts their own legally dumped GameCube disc image (`.iso` / `.gcm`) through the launcher drag-and-drop UI or CLI arguments:

1. **Disc Fingerprinting (`src/runtime/vj_region_compat.hpp`)**: `IsoStreamReader` reads `boot.bin` (Game ID, revision) and `bi2.bin` (region code) without extracting files to disk.
   - `GVFJ08` Rev 0 (NTSC-J, *Viewtiful Joe: Revival*, `.text` span `0x1F3660`) enables verified static anchors and Sweet Mode metadata.
   - `GVFE08` (NTSC-U), `GVFP08` (PAL50/PAL60), or alternate revisions automatically degrade via `sanitize_adapter_for_region()` to SDK signature matching + generic GX projection widening—never injecting unverified static addresses.
2. **On-Demand Streaming (`src/runtime/vj_iso_reader.*`, `vj_dvd_fst_vfs.*`)**: GameCube FST entries (`/bgm/*.bkr`, `/core/st*mes.eff`, `/data/*.dat`, `/movie/*.h4m`) are read directly from the mounted image stream into guest MEM1 (`24 MiB`) or ARAM (`16 MiB`).
3. **Automated Compliance Gate**: `tools/ngc_audit.py` blocks any copyrighted extension, hardcoded local drive path, or unverified `0x80xxxxxx` dispatch in CI and local verification.

## 2. PowerPC Interpreter & HLE Entry-Point-Only Contract (`DEC-010`, `DEC-011`)

The CPU core (`src/runtime/vj_ppc_runtime.*`, `vj_ppc_block_cache.*`) executes Gekko PowerPC instructions (including paired-singles SIMD) against big-endian MEM1, ARAM, Locked L1 Cache (`0xE0000000`), and Flipper MMIO (`0xCC000000`).

### Hard HLE Rules
- **Entry-Point-Only Dispatch**: Every HLE `case` targeting a guest virtual address MUST correspond to a verified symbol entry in `re_data/vj_text_symbols.json` (enforced by `tools/ngc_audit.py`). Never hook mid-function offsets.
- **Never Intercept `GXInit()`**: Dolphin SDK's `GXInit()` initializes the guest `__GXData` shadow struct with upper 8-bit BP/CP/XF register command IDs (`0x41` for `CMODE0`, `0x40` for `ZMODE`, `0x30..0x37` for `SU_SSIZE`). Stubbing `GXInit()` leaves those command IDs zeroed and silently corrupts every subsequent GX register write. Execute `GXInit()` natively and observe state at the Write-Gather Pipe (`0xCC008000`).
- **Preserve `OSGetFontTexel` Callbacks**: Intercept IPL text only at the non-invasive draw/measurement boundary so original glyph advance widths remain intact.

## 3. Cooperative Fiber Scheduling & `OSReceiveMessage` DVD Callback Flush

Capcom/Clover GameCube engines drive scene transitions (Title, Card/ProgScan, Stage Loader, Live Combat, Movie) via a deterministic cooperative fiber scheduler inside the main loop (`0x800E1D58`), paired with Dolphin `OSThread` workers for async `DVDReadAsyncPrio`, `CARDMountAsync`, and `OSAlarm`.

### Preventing Blocking Message Deadlocks
When a guest fiber or worker calls `OSReceiveMessage(queue, &msg, OS_MESSAGE_BLOCK)` on an empty queue:
1. A naive HLE stub that immediately yields or spins forever starves pending async I/O completions.
2. **Required Pattern**: Inside the blocking receive path, pump `pending_dvd_callbacks_` (and CARD/alarm completions) with a bounded spin budget (`spin=256`) so queued async callbacks execute, post their completion messages to the target `OSMessageQueue`, and unblock the waiting fiber deterministically.
3. `OSHeap` tracks free-list coalescing and canary boundaries to keep multi-fiber allocations ASan/UBSan clean.

## 4. 3D Frustum vs. 2D Ortho VFX Clamp Separation (`DEC-022`)

True widescreen (`16:9` / `21:9`) must expand the 3D world without stretching 2D HUD elements or exposing garbage outside 4:3 FMV/card frames:

- **3D Projection Classification (`VjGxFifoDecoder::classify_projection_matrix`)**:
  - Perspective matrices (`C_MTXPerspective`) for `Live3DGameplay` / `RealtimeCutscene3D` are widened horizontally by `base_aspect / target_aspect`.
  - Shadow maps, light maps, reflections, and already-widened matrices are explicitly skipped.
- **2D Ortho & VFX Film Mask Isolation**:
  - 2D HUD quads keep symmetric ortho bounds (`scale_x == scale_y`) anchored safely inside the active viewport.
  - VFX Slow / Mach Speed / Zoom film overlays extend cleanly across `4:3`, `16:9`, and `21:9` with zero edge gaps.
  - `HVQM4` (`.h4m`) FMV playback and fixed 2D cards (`PresentationSurfaceKind::PrerenderedFmvMovie`) lock to a centered `4:3` viewport with black pillarbox clear + scissor isolation.
- **Cel-Shading Outlines**: Backface-extruded ink passes use matched constant/slope depth bias (`-8.0f` / `-0.5f`) and resolution-invariant extrusion scaling across `1x`–`6x` internal EFB multipliers.

## 5. Vulkan 1.3 & Direct3D 11 Dual-Backend Parity (`DEC-005`)

Both `Win32VulkanHost` (`src/gfx/vj_vulkan_host.*`) and `Win32D3D11Host` (`src/gfx/vj_d3d11_host.*`) consume identical `GXFrameData` snapshots from `VjGxFifoDecoder`:

- **192-Byte `std140` UBO Lock**: `CMODE0` (color/alpha write masks, blend/subtract/logic-op), `ZMODE` (depth test/write/compare func including `GX_ALWAYS` depth-clear quads), `SU_SSIZE` texture coordinate scaling, `AlphaCompare`, and `Konst` registers are packed into a compile-time `static_assert`-verified 192-byte UBO shared between HLSL and offline SPIR-V (`include/ngc_vulkan_shaders.hpp`).
- **Winding Parity**: Vulkan locks `VK_FRONT_FACE_COUNTER_CLOCKWISE` with negative-height viewport flip so 2D UI quads and inverted-hull cel outlines match Direct3D 11 identically.
- **Readback & Resize Hardening**: Vulkan inserts explicit `VkSubpassDependency` and `COLOR_ATTACHMENT_WRITE -> TRANSFER_READ` barriers before `capture_framebuffer_rgba8`, and both backends guard `0x0` minimized swapchains.
- **Offline Shader Verification**: Run `python3 tools/vj_shader_offline_compiler.py --header include/ngc_vulkan_shaders.hpp --host-header src/gfx/vj_vulkan_host.hpp` to verify SPIR-V 1.0 magic, `OpCapability Shader`, `OpEntryPoint`, and descriptor bindings without requiring the Vulkan SDK.

## 6. Non-Invasive HD Localization Overlay & Hydrogen Workflow

Localization (`src/l10n/`, `assets/locales/*.json`) operates purely as an external UTF-8 overlay without mutating guest disc archives:

- **`OverlayScope` Protection (`DEC-022`)**: Title logo and stylized bitmap art are tagged `OverlayScope::StylizedArtSkip` so original artistic typography stays untouched while menus, shops, prompts, and story dialogues receive crisp HD comic fonts.
- **Live Shift-JIS Interception & Pagination**: Guest Shift-JIS strings are decoded, stripped of optional ruby furigana markers, parsed for nested color tags and `<04>` page breaks, deduplicated via FNV-1a, and clamped inside safe zones.
- **Hydrogen Translation Workflow**:
  1. Author symmetric `ja_JP` / `en_US` / `zh_CN` entries in `assets/locales/*.json`.
  2. Keep control tags (`<04>`, `\n`, color escapes) balanced across all three locales.
  3. Validate with `python3 tools/validate_locales.py` and `python3 tools/vj_locale_glossary_lint.py`.

## 7. `--mcp-stdio` Self-Debug & Local Verification Workflow

The runtime embeds a JSON-RPC 2.0 stdio server (`src/mcp/vj_mcp_server.*`, `--mcp-stdio`) exposing 16 core tools (`boot`, `reset`, `step_frames`, `inject_pad`, `framebuffer_info`, `save_screenshot_bmp`, `read_be_u32`, `write_be_u32`, `read_be_range`, `read_regs`, `gx_diag`, `iso_info`, `list_fst`, `l10n_diag`, `audio_diag`, `runtime_diag`), complemented by `VjMcpMemoryWatch` (`g_sys` / `g_title_ctx` decoders & watchpoints) and `VjMcpGxInspector` (draw-call & NaN/HUD-clipping diagnostics).

### Standard Contributor Checklist
1. **Static Launcher Compliance (`DEC-004`)**: Never add `SetTimer`, `KillTimer`, `WM_TIMER`, `AnimateWindow`, `AlphaBlend`, or `timeSetEvent` to `src/launcher/`. Verify via `python3 tools/ngc_audit.py --check-launcher-static`.
2. **Local CI Gate**: Run `python3 tools/ci_local_verify.py --check-sync` to verify C++20 unit targets, locale schemas, shader integrity, and workflow manifest synchronization before pushing.
3. **MCP Progression Smoke Test**: Use `g_title_ctx` (`0x8030C9A0`) and `g_sys` (`*0x80338F90`, `+0xB4` frame counter, `+0xD4` difficulty unlocks, `+0xAB8` VFX bitmask, `+0x1B8C` camera FOV) with `tools/vj_mcp_regression.py` to validate deterministic frame stepping and screenshot hashes.

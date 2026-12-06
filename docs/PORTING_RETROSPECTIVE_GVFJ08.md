# Viewtiful Joe: Revival (GVFJ08) — Porting Engineering Retrospective

> **Project**: *Viewtiful Joe: Revival* (`GVFJ08`, Rev 0, NTSC-J) Native Windows x64 C++20 Static Recompilation Frontend  
> **Baseline Inputs**: `docs/TEMPLATE_BACKPORT_PLAN_v1.1.md`, `docs/skill_evolution/capcom_clover_variant.md`  
> **Compliance**: Zero copyrighted disc assets, zero raw disassembly dumps, zero hardcoded local paths.

## 1. Executive Summary

Porting a Capcom/Clover-engine GameCube title to native Windows x64 without bundling proprietary assets or relying on an opaque emulator exposed six high-leverage architectural failure modes. Each failure mode was resolved at its root cause rather than patched with brittle per-scene workarounds, yielding reusable Layer A/B improvements scheduled for backport into `ngc-winport-template` v1.1.

## 2. Root Causes & Generalizable Engineering Patterns

### 2.1 `GXInit()` BP Upper-8-Bit Register Command Wipe
- **Symptom**: Early boot frames rendered solid black or silently ignored blend/depth states despite valid Dolphin GX API traffic.
- **Root Cause**: Dolphin SDK's `GXInit()` pre-populates `__GXData` in MEM1 with the upper 8-bit BP/CP/XF command IDs (`0x41` for `CMODE0`, `0x40` for `ZMODE`, `0x30..0x37` for `SU_SSIZE`). Intercepting `GXInit()` via an HLE stub left those upper bytes zeroed, causing subsequent `GXSetBlendMode`/`GXSetZMode` calls to emit register `0x00` NOP/corrupt commands into the FIFO.
- **Generalizable Fix**: **Never HLE-stub `GXInit()`**. Execute it natively through the PowerPC runtime and decode GX state strictly at the Write-Gather Pipe (`0xCC008000`) and synchronization boundaries (`GXCopyDisp`, `GXCopyTex`, `GXSetDrawDone`).

### 2.2 `CMODE0` / `ZMODE` / `SU_SSIZE` & Dual-Backend Winding Parity (`DEC-005`)
- **Symptom**: Mid-frame depth-clear quads overwrote color buffers, VFX film masks erased HUD layers, non-power-of-two UI sprites drifted by half a texel, and Vulkan 2D/cel-outline culling diverged from Direct3D 11.
- **Root Cause**:
  1. Clover engines submit full-screen 2D quads with `ZMODE(GX_ALWAYS, update=1)` + `CMODE0(color_update=0)` to prime depth/mask regions. Collapsing `ZMODE`/`CMODE0` into a single pipeline broke mask composition.
  2. Ignoring `SU_SSIZE` (`BP 0x30..0x37`) manual texcoord scales caused UV seams on dialogue/UI atlases.
  3. Vulkan's default clockwise front-face convention conflicted with negative-height viewport flipping relative to D3D11.
- **Generalizable Fix**: Pack `CMODE0`, `ZMODE`, `AlphaCompare`, and `Konst` into a `static_assert`-locked 192-byte `std140` UBO shared between HLSL and offline-validated SPIR-V (`tools/vj_shader_offline_compiler.py`), lock Vulkan to `VK_FRONT_FACE_COUNTER_CLOCKWISE`, encode cel-outline depth bias (`-8.0f` / `-0.5f`) in `PipelineKey`, and insert explicit `VkSubpassDependency` + `COLOR_ATTACHMENT_WRITE -> TRANSFER_READ` barriers before offscreen readback.

### 2.3 `DEC-022` True Widescreen, 4:3 FMV Isolation & Stylized Title Exclusion
- **Symptom**: Naive aspect-ratio overrides stretched 2D HUD icons, exposed uninitialized edges during `.h4m` FMV playback, and stamped flat HD overlay text on top of 3D-modeled stylized title logos.
- **Root Cause**: Treating all GX draws uniformly ignored the distinction between main 3D gameplay cameras, shadow/reflection passes, pre-rendered `HVQM4` FMVs, and stylized bitmap art.
- **Generalizable Fix**:
  1. Classify projection matrices (`VjGxFifoDecoder::classify_projection_matrix`) so only eligible 3D gameplay/cutscene cameras widen while shadow/reflection/ortho passes stay untouched.
  2. Isolate `PrerenderedFmvMovie` and `FixedAspectCard2D` inside a centered `4:3` pillarbox clear + scissor rect.
  3. Tag artistic title logos with `OverlayScope::StylizedArtSkip` and enforce FNV-1a per-frame deduplication + uniform-scale safe-box clamping on active HD comic text overlays.

### 2.4 `OSReceiveMessage(OS_MESSAGE_BLOCK)` Cooperative Fiber Starvation
- **Symptom**: Boot progression hung indefinitely during `data/card.dat` and `title00.dat` async loads under step-budgeted execution.
- **Root Cause**: Clover's cooperative scene fibers enqueue `DVDReadAsyncPrio` / `CARDMountAsync` requests and immediately block on `OSReceiveMessage(..., OS_MESSAGE_BLOCK)`. Yielding without draining queued async completions caused permanent starvation.
- **Generalizable Fix**: On blocking receive against an empty queue, execute a bounded flush loop (`spin=256` pumping `pending_dvd_callbacks_`, CARD, and `OSAlarm` completions) before re-checking the queue. Pair with `OSHeap` free-list coalescing and canary validation.

### 2.5 `DEC-004` Zero-Motion Static Win32 Launcher
- **Symptom**: Timer-driven animations and layered alpha fades caused flicker under high-DPI scaling, complicated headless `--dump-launcher` capture, and violated visual stability requirements.
- **Root Cause**: Unnecessary `SetTimer`/`AlphaBlend`/`AnimateWindow` state machines in desktop launcher dialogs.
- **Generalizable Fix**: Render the `960x600` comic launcher via pure static 4-state (`Normal`/`Hover`/`Focused`/`Pressed`) double-buffered GDI `BitBlt` with `GetDpiForWindow` 1:1 scaling, full keyboard navigation (`Tab`/Arrows/`Ctrl+S`/`F5`/`Esc`), `WM_DROPFILES` disc detection, and an automated CI ban (`ngc_audit.py --check-launcher-static`).

### 2.6 Multi-Region Safe Degradation & 3-Way CI Manifest Sync
- **Symptom**: Cross-region discs (`GVFE08` US, `GVFP08` PAL50/PAL60) risk invalid jumps if `GVFJ08`-specific static anchors are blindly applied; meanwhile, local build scripts and GitHub Actions workflows easily drift out of sync.
- **Generalizable Fix**:
  1. Verify `boot.bin` Game ID, revision, BI2 region, and `.text` span (`0x1F3660` for `GVFJ08` Rev 0); invoke `sanitize_adapter_for_region()` on non-matching discs to fall back to SDK signature matching + generic projection widening and `ViTimingParams` (`NTSC60`/`PAL50`/`PAL60`).
  2. Enforce 3-way verification sync (`CMakeLists.txt` unit targets, `tools/ci_local_verify.py`, and `.github/workflows/`) via `ci_local_verify.py --check-sync`, alongside `ngc_audit.py`, `validate_locales.py`, and `vj_shader_offline_compiler.py`.

## 3. Reusable Backport Summary (`ngc-winport-template` v1.1)

| Subsystem | Reusable Pattern | Target Template Layer |
| :--- | :--- | :--- |
| GX FIFO & Shaders | Native `GXInit()`, 192B `std140` UBO, `VK_FRONT_FACE_COUNTER_CLOCKWISE`, pure-Python SPIR-V validator | Layer A (Generic GFX) |
| Dolphin OS HLE | `OSReceiveMessage` `spin=256` async callback flush, `OSHeap` canaries, `ViTimingParams` PAL50/60 | Layer A (Generic HLE) |
| Localization | `OverlayScope::StylizedArtSkip`, `<04>` paginator, FNV-1a dedup, glossary linter | Layer B (Generic L10n) |
| Launcher & Tooling | `DEC-004` static Win32+GDI DPI launcher, `--mcp-stdio` + MemoryWatch/GxInspector, 3-way CI sync | Layer A/B (Platform & CI) |

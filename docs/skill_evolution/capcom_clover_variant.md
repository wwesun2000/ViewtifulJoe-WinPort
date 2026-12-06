# Capcom / Clover Engine Variant Reference (`ngc-porting-blueprint`)

> **Target Skill Path**: `ngc-winport-kit/skills/ngc-porting-blueprint/references/capcom_clover_variant.md`  
> **Staging Path**: `docs/skill_evolution/capcom_clover_variant.md`  
> **Applicability**: GameCube titles built on Capcom / Clover-family custom C++ engines (cooperative scene fibers, Dolphin SDK `OS`/`DVD`/`VI`/`GX`/`AX`/`CARD`, Hudson `HVQM4` `.h4m` FMVs, uncompressed MRAM+ARAM pack containers, and stripped retail `main.dol` images without `.sym`/`.map` debug symbols).

---

## 1. Anti-Pattern #1: Never HLE-Intercept `GXInit()`

### Symptom & Root Cause
In Dolphin SDK titles, `GXInit()` initializes the in-memory `__GXData` shadow struct—specifically pre-populating the **upper 8-bit BP/CP/XF register command IDs** inside cached register fields (`cmode0`, `cmode1`, `zmode`, `peCtrl`, `suSsize[]`, `tevColorEnv[]`, `tevAlphaEnv[]`, etc.). Subsequent SDK calls such as `GXSetBlendMode()`, `GXSetZMode()`, `GXSetCopyFilter()`, or `GXSetTevOrder()` perform read-modify-write bitfield updates on `__GXData` and flush the resulting 32-bit words into the GX FIFO (`0xCC008000`) **assuming those upper 8-bit register IDs are already present**.

If a port intercepts `GXInit()` with an HLE stub and returns early:
- `__GXData` remains zero-initialized in MEM1;
- Every subsequent BP register write emits register ID `0x00` (`GX_BP_REG_GENMODE` / NOP corruption) instead of `0x41` (`CMODE0`), `0x40` (`ZMODE`), or `0x30..0x37` (`SU_SSIZE`);
- 2D UI, depth testing, cel-shading outlines, and blend modes silently break or render solid black/corrupted geometry.

### Required Rule
1. **Always execute the game's original `GXInit()` natively** through the lifted/interpreted PowerPC path so `__GXData` is populated byte-for-byte identically to hardware.
2. Observe and decode GX state at the **FIFO write boundary** (`WGPipe`) and `GXSetDrawDone` / `GXCopyDisp` / `GXCopyTex` synchronization points—never by stubbing `GXInit()`.
3. Similarly, preserve `OSGetFontTexel` callbacks when intercepting built-in IPL font rendering so game text measurement and glyph width accumulation stay intact.

---

## 2. GX Parity Pitfalls: `CMODE0` Write Masks, `ZMODE` `GX_ALWAYS` Depth Clears & 2D Winding

### 2.1 `CMODE0` Color/Alpha Write Masks & `ZMODE` `GX_ALWAYS` Quads
Capcom/Clover engines frequently clear or prime depth/stencil/mask regions mid-frame by submitting a full-screen 2D quad with:
- `ZMODE` (`BP 0x40`): `compare_enable = 1`, `func = GX_ALWAYS`, `update_enable = 1`;
- `CMODE0` (`BP 0x41`): `color_update = 0` and/or `alpha_update = 0` (or subtractive/multiplicative VFX film-mask blends).

If the host renderer ignores `CMODE0` color/alpha write masks or collapses `ZMODE` into a single default `LESS_EQUAL` pipeline:
- Depth-clear quads overwrite the color buffer with black/garbage;
- VFX screen masks (Slow / Mach / Zoom / Film border) either erase HUD layers or fail to composite.

### 2.2 `SU_SSIZE` Coordinate Scaling & Vulkan 2D Winding
- Decode `SU_SSIZE` (`BP 0x30..0x37`) scale/wrap bits accurately so non-power-of-two UI atlases and tiled dialogue sprites sample without half-texel seam artifacts.
- Keep **Vulkan 1.3** locked to `VK_FRONT_FACE_COUNTER_CLOCKWISE` (paired with negative-height viewport flip) so 2D ortho quads, inverted-hull cel-shading outlines (depth bias `-8.0f` / `-0.5f`), and 3D meshes match **Direct3D 11** culling and depth parity identically.
- Encode `CMODE0`, `ZMODE`, `AlphaCompare`, `Konst` modes, and cel-outline depth bias into both a dynamic `PipelineKey` and a `static_assert(offsetof(...))`-verified 192-byte UBO shared across HLSL and offline-generated SPIR-V.
- Insert explicit `VkSubpassDependency` and `COLOR_ATTACHMENT_WRITE -> TRANSFER_READ` barriers before offscreen RGBA8 framebuffer readback, and guard `0x0` minimized swapchains.

---

## 3. Cooperative Fiber Scheduler & `OSReceiveMessage(OS_MESSAGE_BLOCK)` Deadlock Prevention

### Engine Architecture Pattern
Capcom/Clover GameCube titles commonly run a single deterministic per-frame main loop driving a **cooperative fiber scheduler** (title fiber, stage loader fiber, gameplay fiber, movie fiber) alongside Dolphin SDK `OSThread` workers for async `DVDReadAsyncPrio`, `CARDMountAsync` / `CARDReadAsync`, and `OSAlarm` timers.

### Deadlock Anti-Pattern
In single-threaded or step-budgeted HLE hosts, a guest fiber or helper thread often enqueues an async DVD/CARD request and immediately blocks on `OSReceiveMessage(queue, &msg, OS_MESSAGE_BLOCK)`. If the HLE stub simply yields or spins without pumping pending async completions:
- The completion callback that calls `OSSendMessage(queue, ...)` never executes;
- The main loop stalls permanently before reaching the title screen or stage handoff.

### Required Rule
1. Inside `OSReceiveMessage(..., OS_MESSAGE_BLOCK)` when the target `OSMessageQueue` is empty, **immediately pump and flush pending asynchronous DVD, CARD, and `OSAlarm` callbacks** (advancing virtual timebase ticks as needed) before re-checking the queue.
2. Pair this with an `OSHeap` implementation featuring free-list coalescing and canary guards, and expose read-only runtime telemetry (`PC`, active `OSThread` count/states, `arena_lo`/`arena_hi`, `pending_dvd_callbacks`, submitted `GXDrawBatch` count) via `--mcp-stdio` `runtime_diag` so stalls are diagnosable in one call.

---

## 4. Stripped Retail DOL Entry Discovery & Uncompressed MRAM+ARAM Containers

### 4.1 Symbol-Less Function Entry Discovery (`bl` + Prologue Pass)
Retail Capcom GameCube `main.dol` binaries ship with zero `.sym`/`.map` metadata. To obey the **zero non-entry HLE hook** gate:
1. Scan `.text` for all direct `bl` branch targets within `[text_start, text_end)`.
2. Combine with canonical PowerPC prologue patterns (`mflr r0` + `stwu r1, -frame(r1)` + `stw r0, frame+4(r1)` and leaf-function alignment boundaries).
3. Emit a clean metadata-only `re_data/*_text_symbols.json` (address, size, section, synthetic/matched SDK name — **strictly zero raw instruction bytes or disassembly dumps**).
4. Gate every `case 0x80......:` HLE dispatch and every verified Phase 4 anchor against that symbol table in CI via `tools/ngc_audit.py`.

### 4.2 Uncompressed MRAM+ARAM Pack Containers & Audio Banks
Unlike LZSS-heavy titles, Capcom/Clover stages frequently stream uncompressed aligned pack containers directly into MEM1 (MRAM) and ARAM:
- **Archive & Dialogue Packs (`.dat` / `.eff`)**: Fixed header + entry offset table + aligned payloads combining TPL textures and Shift-JIS dialogue tables using control byte `<04>` (`0x04`) for page breaks and inline color tags. Always validate aligned TPL counts and strip whitespace-only `<04>` pages during offline extraction/parsing.
- **Audio Banks (`.bkr` / `.sbb` / `.blk` / `.pcm`)**: Paired with Dolphin `AX` + `AI`/`AR` + `synctrl/mix` at 32 kHz (160 samples per 5 ms subframe). Preserve DSP-ADPCM `loop_start` predictor/`yn1`/`yn2` continuity and cross-subframe phase-continuous 32 kHz -> 48 kHz resampling to eliminate click/pop artifacts on looping stage BGM.

---

## 5. True Widescreen 3D vs. 4:3 FMV/UI Mask & Stylized Art Isolation (`DEC-022`)

| Surface Type | 16:9 / 21:9 Policy | Rationale |
| :--- | :--- | :--- |
| **3D Gameplay Camera (`C_MTXPerspective`)** | Expand horizontal FOV symmetrically to target aspect (`16:9` / `21:9`) | Reveals wider stage geometry without vertical cropping |
| **2D HUD & Dialogue Safe Boxes** | Uniform scale (`scale_x == scale_y`) centered inside `[-pad_x, 640 + pad_x]` | Prevents stretched icons/text and respects portrait/film-sprocket margins |
| **`HVQM4` (`.h4m`) FMV Playback** | Hard-lock inside centered `4:3` pillarbox viewport + scissor/clear mask | Prevents distorted pre-rendered video and edge garbage on ultrawide monitors |
| **Stylized 3D / Bitmap Title Art** | Tag with `OverlayScope::StylizedArtSkip` | Keeps iconic title logos untouched while translating menus, prompts, and dialogues |

---

## 6. Day-1 Adoption Checklist for New Capcom/Clover-Class Ports

- [ ] Confirm `GXInit()` is **not** stubbed or intercepted; verify `__GXData` BP headers are populated natively.
- [ ] Verify `CMODE0`/`ZMODE`/`SU_SSIZE` + `VK_FRONT_FACE_COUNTER_CLOCKWISE` parity tests pass on both D3D11 and Vulkan 1.3.
- [ ] Confirm `OSReceiveMessage(OS_MESSAGE_BLOCK)` flushes pending DVD/CARD/Alarm callbacks without fiber starvation.
- [ ] Generate metadata-only `.text` symbol table from `bl`/prologue analysis and enforce `tools/ngc_audit.py --check-todos --check-launcher-static`.
- [ ] Isolate 3D camera widescreen from 4:3 `HVQM4` FMV masks and `StylizedArtSkip` art fonts.

# Viewtiful Joe (GVFJ08) — VjV12 Skill Evolution & Phase 5 Release Checklist
# 《红侠乔伊》VjV12 技能演进指南与第五阶段清洁室发布清单

> Zero-copyright bilingual engineering handbook. Distills reusable `ngc-winport-kit` and AGY + Cloud Gemini Wave workflow practices without proprietary assets or local user paths.

## 1. AGY + Cloud Gemini Wave Workflow Evolution / 云地协同波次工作流演进

1. **Atomic Batch Staging (`_staging_workXXXX` -> `workXXXX`)**:
   - Stage all batch inputs (`00_TASK.txt`, `01_SNAPSHOT.txt`) in `_staging_workXXXX` and atomically rename to `workXXXX` so Cloud Gemini never reads half-synced Drive folders.
   - Keep `<= 10` files and `<= 100 MB` per folder, and place shared interface snapshots once under `00_SHARED_REFS/`.
2. **Deliverables-First Upload Order & Honest Verification**:
   - Always upload `OUT_resultXXXX.zip` first and `00_DONE_REPORT.json` last.
   - Enforce `protected_files_touched: []` for additive waves so local integration remains conflict-free.
   - Mark local Windows MSVC `/std:c++20 /W4` and live GPU checks as `NOT_RUN` in cloud reports rather than claiming pass.
3. **Per-Wave Symbol Prefixing (`VjV10` / `VjV11` / `VjV12`)**:
   - Prefix all new public types, enums, and helpers per wave to eliminate MSVC C2011 ODR collisions when compiling 320+ tests into unified libraries.

## 2. MSVC Response-File Archiving (`@vj_all.rsp`) / 响应文件规避命令行上限

- Windows `cmd.exe` enforces an **8,191-character** command-line limit that breaks traditional `lib.exe` / `link.exe` invocations once object and test counts exceed 300+.
- Consolidate shared runtime, graphics, audio, and localization objects into a single static archive using an MSVC response file (`@vj_all.rsp`) generated during the build step, then link every C++20 unit test executable against `vj_all.lib`.
- Keep all public `.hpp` headers completely free of `<windows.h>`, enforce zero UTF-8 BOMs, and close `std::ifstream`/`std::ofstream` handles before `std::filesystem::remove()` in Windows tests.

## 3. Flipper GX & Dual-Backend Parity Lessons / GX 渲染与双后端对等经验

1. **`GXInit` Native Pass-Through (DEC-019)**:
   - Do not intercept `GXInit()` with a coarse HLE stub; allow native `__GXData` BP register header and mask initialization to execute so Capcom/Clover scissor, blend, and TEV defaults survive boot.
2. **`CMODE0` / `ZMODE` Strict Parity (DEC-020)**:
   - Honor `CMODE0` color/alpha write masks and `ZMODE` depth-compare/write bits identically across Vulkan 1.3 and Direct3D 11 so multi-pass cel-shaded outlines and shadows match pixel-for-pixel.
3. **Vulkan Semaphore Scope & D3D11 `efb_resolved_tex` Readback**:
   - Scope Vulkan swapchain acquire/present semaphores per swapchain image index and guard queue submission boundaries to prevent validation errors or present stalls during rapid resize/aspect toggles.
   - On Direct3D 11, resolve MSAA EFB targets into a dedicated `efb_resolved_tex` before staging-texture readback (`GXCopyTex` / MCP screenshots). An occluded window can yield valid EFB pixels and still block windowed presentation and performance parity.
4. **NTSC 59.94 Hz Pacing Calibration**:
   - The GameCube NTSC field period is `16.6833 ms`. The MCP gate applies `16.80/22.00/33.33 ms` p50/p95/p99 budgets to step wall time per completed live output. A valid Progressive Scan capture pairs sparse text on black with in-place glyph telemetry.

## 4. True In-Place Localization Without Black Boxes / 无黑框原位高清汉化 (DEC-045/047)

- Replace legacy opaque dark overlay boxes with true in-place rendering:
  - Intercept `OSGetFontTexel` for native Shift-JIS/UTF-8 glyph rasterization.
  - Use exact 64-bit content-hash matching on `/core/*mes.eff` CI4 TPL textures (`VjV11InplaceMesTexReplacer`) with a bounded LRU RGBA8 cache and unmapped-candidate ring buffer.
  - Query the full FST with the server's `filter` and `limit` parameters. GVFJ08 revision 0 contains 128 matching containers. MCP candidate counters are cumulative and report the first sampled phase and the largest observed count. The candidate hashes alone provide no container or translation attribution.
  - Enforce `overlay_text_count == 0` in live QA gates and strictly reject any `"0x..."` or `"sprite:0x..."` hex-key fallback strings.
  - Maintain glossary compliance (`蓝队长`, `希尔维娅`, `VFX`, `Mach Speed`, `Six Majin`, `Viewtiful`) and full-width CJK punctuation.

## 5. Phase 5 Clean-Room Release & Backport Checklist / 第五阶段清洁室发布清单

- [ ] **CI Local Verify** — At least 320 checks pass with zero failures and skips. The MSVC `/std:c++20 /W4` build emits zero warnings.
- [ ] **Zero-Copyright Audit (`ngc_audit.py`)** — Zero copyrighted binaries, unfinished markers, or hardcoded local drive paths.
- [ ] **Rule 1 Clean Template**: `config/game_settings.template.json` keeps `"iso_path": ""`.
- [ ] **Dual-Backend 6/6 Live Parity**: Vulkan 1.3 and Direct3D 11 both pass all 6 pillars (Boot/ProgScan L10n, Stage 1 Tutorials, x03 Forest Combat, V-Watch Slow/Mach/Zoom VFX, 16:9/21:9 Seam Parity, Audio Soft-Limiter Soak).
- [ ] **Dual-Backend 60 FPS Gate** — Both windowed hardware backends meet the NTSC 59.94 Hz budget with `overlay_text_count == 0`. DXGI presentation is observed and active, with a comparable p50 delta of at most `2.50 ms`.
- [ ] **Showcase Manifest (`media/showcase/MANIFEST.md`)**: Milestones `M1`–`M5` verified with zero copyrighted references.
- [ ] **Static Zero-Motion UI (DEC-004)**: Zero animations, timers, or easing transitions across launcher and desktop HUD strip (`F5`/`F9`/`F10`/`F11`/`F12`).
- [ ] **Template Backport Verification**: Generic modules pass `vj_v12_template_backport_verifier.py` with zero game IDs, game-specific terms, or non-architectural MEM1 addresses.
- [ ] **Final Release Gate Decision**: `vj_v12_final_release_assembler.py` reports `READY_FOR_FIRST_GIT_PUSH` with zero blockers.

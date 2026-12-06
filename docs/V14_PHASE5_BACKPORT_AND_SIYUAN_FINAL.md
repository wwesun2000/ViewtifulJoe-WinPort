# Viewtiful Joe WinPort (VjV14) — Phase 5 Clean-Room Backport & SiYuan Knowledge Index
# 《红侠乔伊》WinPort（VjV14）— 第五阶段洁净室回流与思源知识库终稿索引

> SiYuan draft / 思源入库草稿。发布时使用独立条目 `Viewtiful_Joe_WinPort_V14_Final`，保留历史项目条目。

---

## 1. Executive Project Summary / 项目里程碑总览

- **Architecture Baseline / 架构基线**：`DEC-051` + `DEC-053`（**Vulkan 1.3 为唯一主发布后端与放行门禁**；Direct3D 11 冻结为可选历史对照后端，不阻塞发布）。
- **Wave 9 reference results / 已验证基线**：
  - Wave 9 local CI: `324/324` passed (`failed=0`, `skipped=0`), MSVC x64 `/std:c++20 /W4` zero warnings.
  - Vulkan 1.3 60 FPS Gate: Windowed NTSC `59.94 Hz` pacing PASS (`p50 <= 17.05 ms`, `p95 <= 22.00 ms`, `p99 <= 33.33 ms`, `frame_drop_ratio <= 0.05`).
  - Clean-Room Template Backport: `12/12` generic C++20 modules PASS (`rejected_count == 0`, Rule 1 `iso_path == ""`).
  - Zero-Motion UI Rule (`DEC-004`): Strictly static Win32/Vulkan launcher and diagnostic HUD strip (zero animations, timers, easing, or transitions).

Wave 10 offline verification is recorded in `build/wave10_ci_codex.json`, `build/wave10_ngc_audit.json`, and `build/phase5_cleanroom_backport.json`. Stage 1 x03 arena clearance, live V-Watch activation, and the Vulkan M5 capture still require live evidence.

---

## 2. Phase 5 Clean-Room Modules for `ngc-winport-template` / 第五阶段通用模板回流清单（12 项）

Packaged deterministically via `tools/vj_v14_phase5_backport_bundle.py` into `build/phase5_cleanroom_backport.zip` (zero hardcoded game IDs, zero `0x80xxxxxx` MEM1 literals, zero `<windows.h>` in `.hpp`, zero local drive paths):

| # | Module Path (Repo-Relative) | Layer | Reusable Capability |
| ---: | :--- | :--- | :--- |
| 1 | `src/runtime/vj_v7_frame_pacer_sync.hpp` | Runtime | NTSC 59.94 Hz drift-compensating pacer interface |
| 2 | `src/runtime/vj_v7_frame_pacer_sync.cpp` | Runtime | EWMA overshoot clamp & phase-error compensation |
| 3 | `src/runtime/vj_v8_audio_ring_resiliency.hpp` | Runtime | Lock-safe AX ring buffer & soft-limiter diagnostics |
| 4 | `src/runtime/vj_v8_audio_ring_resiliency.cpp` | Runtime | Underrun/clipping telemetry & soft-limiter guard |
| 5 | `src/runtime/vj_v13_cleanroom_savestate_base.hpp` | Runtime | Game-agnostic multi-slot savestate base (`NgcGameProfile`) |
| 6 | `src/runtime/vj_v13_cleanroom_savestate_base.cpp` | Runtime | FNV-1a 64-bit checksummed ring-slot persistence & dry-run load |
| 7 | `src/launcher/vj_v13_cleanroom_launcher_settings.hpp` | Launcher | Static launcher settings model (`iso_path == ""`, Vulkan default) |
| 8 | `src/launcher/vj_v13_cleanroom_launcher_settings.cpp` | Launcher | Runtime-injected game-ID validation & JSON persistence |
| 9 | `src/gfx/vj_v8_shader_uniform_bridge.hpp` | Graphics | Aspect-decoupled 3D/2D shader uniform bridge |
| 10 | `src/gfx/vj_v8_shader_uniform_bridge.cpp` | Graphics | True widescreen (`16:9` / `21:9`) projection & HUD guard |
| 11 | `src/runtime/vj_v9_soak_telemetry_recorder.hpp` | Runtime | Long-run zero-crash soak telemetry recorder |
| 12 | `src/runtime/vj_v9_soak_telemetry_recorder.cpp` | Runtime | Structured JSON soak metrics & regression counters |

---

## 3. `ngc-winport-kit` Skill Evolution Checklist / 技能演进检查清单

Distilled operational lessons to merge into `ngc-winport-kit` for future GameCube/Wii static-recompilation ports:

- [ ] **DEC-050 Codex CLI Audit Loop / 本地独立审计闭环**：
  - Always pair cloud batch generation with a local static + CI audit pass (`tools/ci_local_verify.py` + `tools/ngc_audit.py --check-todos --check-launcher-static`) before promoting a wave to baseline.
  - Keep `protected_files_touched: []` across cloud waves; integrate new capabilities via additive modules and explicit wiring headers.
- [ ] **DEC-051 Vulkan 1.3 Primary Backend Economics / 单主后端工程经济学**：
  - Standardize on **Vulkan 1.3** as the sole primary rendering backend and release gate to eliminate dual-backend D3D11/DXGI occlusion maintenance drag.
  - Treat D3D11 as frozen/optional (`FROZEN_BY_DEC051`) unless a project explicitly mandates dual-API parity.
  - Enforce windowed FIFO 59.94 Hz frame-pacing budgets (`p50 <= 17.05 ms`, `p95 <= 22.00 ms`, `p99 <= 33.33 ms`) using wall-clock MCP single-output intervals.
- [ ] **True In-Place Font/Texture Localization / 真原位字库与纹理汉化**：
  - Prefer in-place CI4/I4/IA8 font-atlas and texture replacement verified via `l10n_diag` (`translated_font_texels > 0`, `overlay_count == 0`) over floating screen-space text overlays.
  - Keep all launcher/HUD surfaces strictly static (`DEC-004`: zero animations, timers, or transitions).
- [ ] **AX Audio Soft-Limiter Parity / 音频软限幅契约**：
  - Measure `audio_diag` **after** the active soft-limiter and **before** PCM quantization: require `ax_nonzero_samples > 0`, `clipped_samples == 0`, `0 < peak_abs <= 1.0`, and `soft_limiter_verified == true`.
- [ ] **Coordinate-Tracked Gameplay QA & Showcase Gates / 坐标闭环实机测试与素材验收**：
  - Read the configurable MEM1 profile (`--addr-profile`) with MCP `read_be_u32` and `read_be_range`. Heuristic steering can continue after coordinate reads fail. Arena clearance and V-Watch acquisition require observed state.
  - Verify M1-M5 Vulkan 1.3 `Verified` entries against their assets in `media/showcase/MANIFEST.md`. Missing optional raw captures provide no coverage.

---

## 4. Local Backport & Verification Commands / 本地回流与验证命令

```powershell
# 1. Verify and build deterministic Phase 5 clean-room backport bundle
python tools/vj_v14_phase5_backport_bundle.py --repo . --out-zip build/phase5_cleanroom_backport.zip --json-out build/phase5_cleanroom_backport.json --md-out build/phase5_cleanroom_backport.md

# 2. Run unit tests (no ISO required)
python -m unittest discover -s tests/vj -p test_vj_v14_phase5_backport_bundle.py -v
```

The bundler reads `build/wave9_live/backport/v12_backport_verify.json` by default and rechecks the 12 sources and the current template's empty `iso_path`. The ZIP contains the audited sources and an embedded manifest. The JSON and Markdown outputs include the ZIP SHA-256.

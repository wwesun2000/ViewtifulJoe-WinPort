# Viewtiful Joe VjV13 — Vulkan 1.3 Primary Release Readiness Playbook (DEC-051)
# 《红侠乔伊》VjV13 — Vulkan 1.3 主后端发布就绪检查手册（DEC-051）

## 1. DEC-051 Architecture Policy / 架构决策口径
- **Primary Release Backend / 唯一主发布后端**: **Vulkan 1.3**. Measure frame timing in a window. Capture the 16:9 and 21:9 gameplay matrix from the hardware Vulkan framebuffer.
- **Direct3D 11 Status / D3D11 状态**: `FROZEN_OPTIONAL (DEC-051)` — frozen and non-blocking. DXGI occlusion warnings or missing dual-backend PSNR parity do **not** block release.
- **Zero-Motion UI Rule (DEC-004) / 零动效规范**: All launcher and diagnostic HUD surfaces remain strictly static (zero animations, zero timers, zero transitions).

## 2. Active Release Gate Checklist (7/7 Required) / 发布门禁清单
Run all gates locally against the compiled Vulkan 1.3 host before unlocking `READY_FOR_FIRST_GIT_PUSH`:

1. **Local CI (`ci_verify`)**: `passed_count >= 320`, `failed_count == 0`, `skipped_count == 0`, MSVC x64 `/std:c++20 /W4` zero warnings.
2. **NGC Hygiene Audit (`ngc_audit`)**: `passed == true`, zero drive-path violations, zero unfinished source markers, zero launcher animation violations.
3. **Vulkan 1.3 60 FPS & Anti-Garble Gate (`tools/vj_v13_vulkan_60fps_gate.py`)**:
   - NTSC 59.94 Hz calibrated release budget: `p50 <= 17.05 ms` (advisory `strict_ntsc_p50_ms = 16.80 ms`), `p95 <= 22.00 ms`, `p99 <= 33.33 ms`, `frame_drop_ratio <= 0.05`.
   - Use at least 30 single-output samples per phase. Timing is the wall time spent in MCP step calls between completed live outputs. The phases cover the ProgScan prompt and the steady title menu.
   - Confirm the Chinese ProgScan context through `l10n_diag` with zero overlays and positive `translated_font_texels`. The report exposes this as `inplace_font_glyphs`. Check captured PNGs for non-black content and repeated tiles.
4. **Vulkan 1.3 6-Pillar Stage 1 & V-Watch Driver (`tools/vj_v13_vulkan_vwatch_driver.py`)**:
   - `16:9` and `21:9` Vulkan matrix runs pass all 6 pillars: Boot/ProgScan L10n, Stage 1 Tutorials, Forest Combat & `x03` Arena Clear (at least 280 guest frames), V-Watch VFX (`Slow`/`Mach`/`Zoom`), Widescreen Seam Integrity, and AX Audio Soft-Limiter (`ax_nonzero_samples > 0`, `clipped_samples == 0`, `0 < peak_abs <= 1.0`, `soft_limiter_verified == true`).
   - Confirm each VFX transition with a baseline, held input and release observation. Measure AX peak and clipping after the active limiter and before PCM conversion. Windows audio playback is outside the scope of the offscreen soak.
5. **Showcase Manifest (`media/showcase/MANIFEST.md`)**: Each of the five milestones needs an existing verified asset. D3D11 rows are historical and optional under DEC-051.
6. **Git Preflight (`git_preflight`)**: Zero forbidden files in the Git index or eligible for staging (`.iso`, `.gcm`, `.dol`, `.rel`, `.wad`, `.rvz`), `.gitignore` rules verified, and template `iso_path == ""` (Rule 1).
7. **Clean-Room Template Backport (`template_backport`)**: Clean-room savestate and launcher settings modules pass with `rejected_count == 0` (zero hardcoded game IDs, zero hardcoded MEM1 addresses, zero platform headers).

## 3. Local evidence and release assembly / 本机证据与发布汇总

Run from the repository root in PowerShell.

```powershell
cmd /c scripts\vj_build_windows.bat
python tools/ci_local_verify.py --repo . --check-sync --json-out build/wave9_ci_codex.json
New-Item -ItemType Directory -Force build/wave9_live | Out-Null
cmd /c "python tools/ngc_audit.py . --check-todos --check-launcher-static > build/wave9_live/ngc_audit.json"
python tools/vj_v12_template_backport_verifier.py --repo . --out-dir build/wave9_live/backport
$port = "build/full/Release/vj_port.exe"
$iso = "ViewtifulJoe_Revival.iso"
python tools/vj_v13_vulkan_60fps_gate.py --port-exe $port --iso $iso --backend vulkan --windowed --out-dir build/wave9_live/perf
python tools/vj_v13_vulkan_vwatch_driver.py --port-exe $port --iso $iso --backend vulkan --out-dir build/wave9_live/vwatch
python tools/vj_v13_ci4_hash_binder.py --harvest-json build/wave8_live/harvest_verified.json --out-dir build/wave9_live/binder
python tools/vj_v13_vulkan_release_assembler.py --repo-root . `
    --ci-verify build/wave9_ci_codex.json `
    --ngc-audit build/wave9_live/ngc_audit.json `
    --vulkan-60fps build/wave9_live/perf/v13_vulkan_60fps_report.json `
    --vulkan-vwatch build/wave9_live/vwatch/v13_vulkan_vwatch_report.json `
    --ci4-binding build/wave9_live/binder/v13_ci4_binding_report.json `
    --showcase-manifest media/showcase/MANIFEST.md `
    --template-backport build/wave9_live/backport/v12_backport_verify.json `
    --out-dir build/wave9_live/release
```

Run the windowed timing probe by itself to minimize GPU contention. The assembler runs Git preflight against the index and staging candidates, includes the CI4 coverage report for review, and returns exit code 1 when the release is locked. Mock reports also carry a locked release verdict. On an authorized push, verify the GitHub Actions Windows MSVC workflow separately.

## 4. Phase 5 SiYuan & `ngc-winport-template` Backport / 思源知识库与通用模板回流
1. **Backport Clean-Room Modules** (Phase 5): Copy `src/runtime/vj_v13_cleanroom_savestate_base.{hpp,cpp}` and `src/launcher/vj_v13_cleanroom_launcher_settings.{hpp,cpp}` (plus `tests/vj/test_v13_cleanroom_template_modules.cpp`) into `ngc-winport-template` and run its standalone CMake C++20 test suite.
2. **Update SiYuan Knowledge Base / 更新思源经验库**: Record DEC-051 (Vulkan 1.3 single-primary gate, Windows FIFO 59.94 Hz pacing evidence, AX soft-limiter `audio_diag` contract, and clean-room runtime-injected `NgcGameProfile` pattern) into the project's Phase 5 engineering log.

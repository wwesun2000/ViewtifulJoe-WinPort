# Viewtiful Joe WinPort — CI & Reproducible Release Engineering Guide

> **Workflow Authority**: `.github/workflows/windows-build-and-release.yml`  
> **Related Guides**: [Security & Clean-Room Policy](SECURITY_AND_CLEAN_ROOM_POLICY.md) · [Phase 5 Final Audit Checklist](PHASE5_FINAL_AUDIT_CHECKLIST.md) · [Release Distribution Guide](RELEASE_DISTRIBUTION_GUIDE.md)

This document codifies the end-to-end Continuous Integration, verification, and reproducible portable Windows x64 release pipeline for *Viewtiful Joe: Revival* (`GVFJ08`) WinPort.

## 1. Pipeline Triggers & Execution Environment

- **Runner**: `windows-2022` with Visual Studio 17 2022 (`x64`), Python `3.12`, and `30`-minute job timeout.
- **Triggers**:
  - `push` to `main` (continuous verification + 14-day artifact upload)
  - `push` of annotated version tags matching `v*` (full verification + automated GitHub Release publication)
  - `pull_request` targeting `main` (pre-merge quality gate)
  - `workflow_dispatch` (manual release rehearsal)
- **Permissions**: Least-privilege `contents: write` scoped solely for tag-triggered GitHub Releases (`persist-credentials: false` on checkout).

## 2. Stage-by-Stage Verification Gates

### Stage 1 — Clean-Room Hygiene, DEC-004 & Sync Audit
Before compiling any C++ target, CI runs:
1. `python tools/ngc_audit.py . --text-lo 0x80003100 --text-hi 0x801F6760 --check-todos --check-launcher-static`
   - Enforces zero copyrighted assets, zero unfinished placeholder stubs, valid `.text` HLE entry-point bounds (`0x80003100`..`0x801F6760`), zero hardcoded local drive paths, and `DEC-004` static launcher compliance.
2. `python tools/ci_local_verify.py --repo . --sync-only`
   - Confirms CMake target registration, CI unit-test manifest parity, and trilingual locale dictionary symmetry.

### Stage 2 — Deterministic MSVC x64 Release Build
- Configure: `cmake -S . -B build -G "Visual Studio 17 2022" -A x64`
- Build: `cmake --build build --config Release --parallel`
- Compiler policy: `/std:c++20 /utf-8 /W4 /bigobj` with **zero warnings and zero errors** across Runtime, GFX (Vulkan 1.3 + Direct3D 11), Audio, L10n, Decompiled Gameplay, Launcher, and MCP modules.

### Stage 3 — C++ Unit, CTest, Headless Smoke & MCP Regression Suite
1. **Template Smoke**: Executes `build/Release/ngc_template_smoke.exe`.
2. **Registered Unit Suite**: Runs every Release test executable in the curated `$unitTargets` manifest (covering Core Runtime, PPC/HLE, GX/Vulkan/D3D11, Audio DSP, L10n Kinsoku & Bubble Fitter, Decompiled Stage/Boss/Shop/VFX modules, Launcher panels, MCP engines, and Wave 2–4 E2E coordinators).
3. **CTest Aggregator**: Executes `ctest --test-dir build -C Release --output-on-failure`.
4. **Graphics & Runtime Headless Smoke**:
   - `vj_gfx_smoke.exe` (headless render-graph verification)
   - `vj_port.exe --smoke-test --headless` (full host bootstrap without a physical ISO)
   - `python tools/vj_mcp_regression.py --port-exe build/src/runtime/Release/vj_port.exe --out-dir build/mcp_regression`

### Stage 4 — Non-ISO Python Verification Suite
- Runs `python -m unittest discover -s tests/vj -p "test_*.py" -v` to validate localization patches, glossary lint rules, mock MCP stage progression (`4:3` / `16:9` / `21:9`), documentation link integrity, and packaging scripts without requiring any disc image.

## 3. Reproducible Portable ZIP Packaging & Checksums

The packaging stage constructs a clean staging tree (`dist_stage/`) containing strictly allow-listed deliverables:
- **Binaries**: `ngc_template_smoke.exe`, `vj_port.exe`, `vj_tests.exe`
- **Clean Config**: `config/game_settings.template.json` (verified `"iso_path": ""`)
- **Localization Assets**: `assets/locales/*` and `assets/l10n/*`
- **Documentation**: `README.md`, `README.zh-CN.md`, `docs/ARCHITECTURE.md`

### Mandatory Pre-Zip Packaging Gates
1. **Forbidden-Extension Sweep**: Scans `dist_stage/` recursively for `.iso`, `.gcm`, `.ciso`, `.gcz`, `.rvz`, `.dol`, `.rel`, `.elf`, `.eff`, `.bkr`, `.sbb`, `.tpl`, `.blk`, `.pcm`, `.h4m`, `.mt2`, `.dat`, `.bin`, `.sav`, `.gci` and aborts immediately on any match.
2. **Template `iso_path` Assertion**: Parses staged `config/game_settings.template.json` and fails if `iso_path` is non-empty.
3. **Archive Naming & Artifact Upload**: Produces `dist/ViewtifulJoe_WinPort_<tag>_win64.zip`, uploaded via `actions/upload-artifact@v4` (`retention-days: 14`).
4. **Local Release Packager & SHA-256 Verification**:
   - Package with checksums: `python tools/vj_release_packager.py --repo . --build-dir build/src/runtime/Release --out-dir dist --version v1.0.0`
   - Smoke-verify ZIP + `SHA256SUMS.txt`: `python tools/vj_ci_artifact_smoke.py --dist-dir dist`

## 4. Tag Release Publication Procedure

1. Complete every gate in [PHASE5_FINAL_AUDIT_CHECKLIST.md](PHASE5_FINAL_AUDIT_CHECKLIST.md) locally.
2. Create an annotated Git tag: `git tag -a v1.0.0 -m "Viewtiful Joe WinPort v1.0.0"` and push it to `origin`.
3. GitHub Actions detects `refs/tags/v*`, runs all four verification stages, and publishes `ViewtifulJoe_WinPort_v1.0.0_win64.zip` via `softprops/action-gh-release@v2` with auto-generated release notes and `fail_on_unmatched_files: true`.

# Phase 5: Final Pre-Release Audit Checklist (`v1.0.0`)

Use this step-by-step verification gate before tagging and publishing the portable Windows x64 `v1.0.0` release of *Viewtiful Joe: Revival* (`GVFJ08`) WinPort.

## 1. Repository Hygiene & Compliance Gate (`ngc_audit`)

- [ ] Run `python tools/ngc_audit.py . --check-todos --check-launcher-static` and confirm `"passed": true`.
- [ ] Confirm **0 copyrighted assets** (`.iso`, `.gcm`, `.dol`, `.rel`, `.eff`, `.bkr`, `.h4m`, `.bin`, `.dat`, BIOS dumps) exist in tracked files or staging directories.
- [ ] Confirm **0 non-entry HLE hooks** against `re_data/*symbols*.json`.
- [ ] Confirm **0 hardcoded local Windows drive paths** in `src/`, `tests/`, and `config/` (negative test literals explicitly annotated with `// ngc-audit: allow-drive-path` or `# ngc-audit: allow-drive-path`).
- [ ] Confirm **DEC-004 Zero-Motion Compliance**: zero `SetTimer`, `KillTimer`, `WM_TIMER`, `AnimateWindow`, `AlphaBlend`, or `timeSetEvent` calls in `src/launcher/`.

## 2. Build, CTest & Sync Verification (`ci_local_verify`)

- [ ] Run clean Release build under MSVC x64 (`/std:c++20 /utf-8 /W4 /bigobj`) with **0 warnings and 0 errors**.
- [ ] Execute `ctest --test-dir build -C Release --output-on-failure` and verify 100% pass across Runtime, GFX, L10n, Decompiled, Launcher, MCP, and Wave 3 E2E suites.
- [ ] Run `python tools/ci_local_verify.py --check-sync` (or equivalent local CI script) to verify CMake target registration, locale dictionary symmetry, and test coverage parity.
- [ ] Run `python tools/vj_locale_glossary_lint.py` and confirm **0 errors / 0 warnings** across all base locales and Wave 1–3 patches.
- [ ] Run `python tools/vj_doc_consistency_audit.py .` and confirm **0 broken relative links** and full CLI flag coverage across `README.md` and `README.zh-CN.md`.

## 3. Dual-Backend Parity & Showcase Verification (Vulkan 1.3 vs. Direct3D 11)

- [ ] Run `python -m unittest tests/vj/test_mcp_mock_stage_progression.py` (no physical ISO required) and confirm 4:3, 16:9, and 21:9 ortho/telemetry parity pass.
- [ ] On a local machine with a legally owned `GVFJ08` ISO, run `tools/vj_mcp_regression.py --iso <path> --stage1-vfx --backend vulkan --aspect 16:9` and `--backend d3d11 --aspect 16:9`, verifying identical progression and clean `DEC-022` `StylizedArtSkip` title rendering.
- [ ] Verify static launcher offscreen snapshot via `vj_port.exe --dump-launcher` matches expected 960x600 comic layout with zero visual clipping.
- [ ] Confirm all planned showcase captures documented in `media/showcase/MANIFEST.md` are recorded and linked cleanly before release announcement.

## 4. Portable Release Packaging & Smoke Gate

- [ ] Package release bundle via `python tools/vj_release_packager.py --repo . --build-dir build/src/runtime/Release --out-dir dist --version v1.0.0`.
- [ ] Verify packaged ZIP + `SHA256SUMS.txt` via `python tools/vj_ci_artifact_smoke.py --dist-dir dist` and confirm `"ok": true`, `iso_path == ""`, and symmetric locale counts.
- [ ] Dry-run template backport export via `python tools/vj_template_backport_exporter.py --repo . --out-dir build/template_stage --dry-run --rename-namespace ngc` and confirm 0 leaked `GVFJ08` anchors.

## 5. Knowledge Base Promotion & GitHub `v1.0.0` Tag Release

- [ ] Promote Phase 1–5 lessons learned (MSVC `/W4` guardrails, DEC-004 zero-motion launcher, DEC-022 stylized art skip, Wave 3 coordinator architecture) to the SiYuan / Google Drive Console Static Recompilation Knowledge Base.
- [ ] Finalize `docs/CHANGELOG_UNRELEASED.md` into `v1.0.0` and verify `docs/PHASE5_RELEASE_NOTES_v1.0.md` + `docs/PHASE5_RELEASE_NOTES_v1.0.zh-CN.md`.
- [ ] Push signed/annotated tag `git tag -a v1.0.0 -m "Viewtiful Joe WinPort v1.0.0"` and verify GitHub Actions workflow `.github/workflows/windows-build-and-release.yml` publishes the portable ZIP and `SHA256SUMS.txt`.

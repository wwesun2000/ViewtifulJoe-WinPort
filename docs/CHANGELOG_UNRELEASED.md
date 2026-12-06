# Changelog (Unreleased)

All notable architectural and feature milestones for **Viewtiful Joe: Revival (GVFJ08) — Native Windows x64 C++20 Port** are tracked chronologically below.

## [Unreleased] — Wave 2 Expansion & Phase 4–5 Readiness

### Added — Runtime Bridges & Native Pipelines (`work01` – `work12`)
- **PPC Execution & HLE Bridges**: Added `vj_ppc_exec_bridge` and `vj_hle_subsystem_bridge` connecting Dolphin SDK HLE modules (`OS`, `VI`, `DVD`, `PAD`, `GX`, `AX/AI/AR`, `CARD`) with clean-room C++20 interfaces.
- **64-Voice Audio & Post-Process Pipelines**: Added `vj_audio_pipeline` (VFX Slow/Mach pitch shift and phase-continuous `32 kHz -> 48 kHz` resampling) and `vj_gfx_postprocess_pipeline` (cel-shading outline clarity, VFX film-mask overlays, FXAA/MSAA controls).
- **HD Assets, Localization & Launcher Subpanels**: Added `vj_hd_assets_bridge`, `vj_l10n_pipeline`, and `DEC-004`-compliant static `vj_launcher_subpanels_bridge` (strictly zero timers/animations).
- **Save/MemCard, Mod Loader, TAS/Capture & Extended MCP**: Added atomic `.tmp`/`.bak` CRC32 save bridge (`vj_save_and_card_bridge`), clean-room `vj_mod_loader`, `vj_tas_and_capture_bridge`, extended `--mcp-stdio` dispatcher (`vj_mcp_extended_dispatcher`), and 6-stage end-to-end integration test (`test_wave2_full_pipeline_e2e`).

### Added — Phase 4 Clean-Room Decompiled Gameplay Models (`work13` – `work22`)
- **ABI Types, Math & GX Matrix Hooks**: Implemented `vj_decomp_abi_types`, `vj_decomp_math_mtx`, and `vj_decomp_gx_matrix_hooks` for 3D perspective widening (`4:3` / `16:9` / `21:9`) and 2D symmetric ortho isolation.
- **Title, Stage & VFX Combat State Machines**: Implemented `vj_decomp_title_fsm`, `vj_decomp_stage_fsm` (Episode 1–7 metadata, 21 film chapter gates, `D/C/B/A/V/Rainbow-V` grading, `V-Rated`/`Ultra V-Rated` unlocks), and `vj_decomp_vfx_combat_sim` (Slow/Mach/Zoom gauge, burnout penalty, Dodge-Dodge counter window).
- **V-Watch Shop, Camera Director, Comic Particles & Dispatch Registry**: Implemented `vj_decomp_shop_progression` (all 10 V-Watch items with transactional rollback), `vj_decomp_camera_director` (`50 deg -> 28 deg` Zoom-In FOV tightening and `16:9`/`21:9` world-clamp safeguards), `vj_decomp_effect_particles`, and `vj_decomp_dispatch_registry` (runtime Zero Non-Entry Hook Rule validator).

### Added — Trilingual Localization & Documentation (`work23` – `work30`)
- **+280 Trilingual Delta Entries**: Added `vj_patch_w2_enemies_bios.json` (96 keys), `vj_patch_w2_stage_recaps_tips.json` (96 keys), and `vj_patch_w2_launcher_a11y.json` (88 keys), plus `vj_comic_callout_localizer` respecting `DEC-022` `StylizedArtSkip`.
- **Showcase, FAQ & Engineering Docs**: Added bilingual showcase narration & `.srt` subtitle preview, bilingual player FAQ & troubleshooting guides, multi-region compatibility matrix, and localization style guide.

---

## Milestone History (Wave 1 Baseline: M1 – M5)

### Milestone 5 — Final Verification & Showcase Capture
- Completed end-to-end launcher -> boot -> true widescreen -> HD localization -> VFX gameplay verification flow and showcase media manifest (`media/showcase/MANIFEST.md`).

### Milestone 4 — Non-Invasive HD Comic Localization (`DEC-022`)
- Implemented external trilingual JSON dictionary loading (`zh_CN` / `en_US` / `ja_JP`), real-time Shift-JIS interception on progressive scan and menus, `OverlayScope::StylizedArtSkip` protection for 3D title art, and automated glossary/kinsoku linting.

### Milestone 3 — True Widescreen (3D/2D Separation) & VFX Film Masks (`DEC-005`)
- Achieved Vulkan 1.3 and Direct3D 11 GX feature parity across `4:3`, `16:9`, and `21:9` aspect ratios while keeping 2D HUD badges and `.h4m` FMVs isolated inside centered `4:3` safe boxes.

### Milestone 2 — Static Recompilation Boot, Title Screen & Static Launcher (`DEC-004`)
- Shipped native `960x600` High-DPI Win32+GDI zero-motion comic launcher (`--launcher`, `--dump-launcher`) with `.iso`/`.gcm` drag-and-drop detection (`GVFJ08` Sweet Mode) and verified `GVFJ08` title screen boot.

### Milestone 1 — Day-1 Skeleton, Dual Backends & Zero-Copyright CI (`DEC-001` – `DEC-010`)
- Established zero-copyright C++20 frontend repository structure, `ngc-winport-kit` adapter cards, Vulkan 1.3 + D3D11 headless smoke baseline, embedded `--mcp-stdio` debug server (`DEC-006`), and `tools/ngc_audit.py` compliance gates.

# Stage 1..7 Real-ISO Playthrough & `--mcp-stdio` Verification Runbook

> **Language**: English · [简体中文](PLAYTHROUGH_VERIFICATION_RUNBOOK.zh-CN.md)  
> **Source References**: [MCP Debugging Guide](DEV_MCP_DEBUGGING_GUIDE.md) · [GVFJ08 Runtime State Map](GVFJ08_RUNTIME_STATE_MAP.md) · [Showcase Script](SHOWCASE_SCRIPT.md)

This QA runbook provides a deterministic, step-by-step procedure for validating a legally owned *Viewtiful Joe: Revival* (`GVFJ08`, Rev 0) ISO across both **Vulkan 1.3** and **Direct3D 11** from the Static Comic Launcher through Episodes 1–7, Slow/Mach/Zoom combat, the Boss Gauntlet, and Credits using `--mcp-stdio` diagnostics.

## 1. Pre-Flight Setup & Dual-Backend Launch Commands

Ensure your clean `config/game_settings.template.json` keeps `"iso_path": ""` in Git, and pass your local disc path via CLI only:

```powershell
# 1. Static Launcher Offscreen Snapshot (DEC-004 Zero-Motion Check)
.\vj_port.exe --dump-launcher

# 2. Vulkan 1.3 Headless MCP Diagnostics Session (16:9 True Widescreen)
.\vj_port.exe --mcp-stdio --headless --backend vulkan --aspect 16:9 --iso path/to/your_gvfj08.iso

# 3. Direct3D 11 Headless MCP Diagnostics Session (Dual-Backend Parity Run)
.\vj_port.exe --mcp-stdio --headless --backend d3d11 --aspect 16:9 --iso path/to/your_gvfj08.iso
```

Handshake check: send JSON-RPC 2.0 `initialize` -> `ping` -> `tools/list` and verify all **22 tools** (`16` core + `6` extended) register cleanly.

## 2. Stage-by-Stage Verification Matrix (`Launcher -> Credits`)

| Checkpoint | MCP Input / Trigger | Verified Watchpoint & Expected Observation | Pass Criterion |
| :--- | :--- | :--- | :--- |
| **1. Static Launcher (`DEC-004`)** | `--dump-launcher` | Verify `960x600` comic UI snapshot, zero clipping, `GVFJ08` & Sweet Mode detection, trilingual instant switch | Zero Win32 timers/animations; crisp static layout |
| **2. Boot & Progressive Scan** | `vj_boot` -> `vj_step_frames(60)` -> `vj_inject_pad(A=0x0100, 4f)` -> step `125f` -> `A=0x0100` | `vj_read_be_range(0x8030C9A0, 16)`: `major=0`, `sub=0..3` (`0x8019ED38` -> `0x801A5390`), `data/card.dat` loads | Clean Shift-JIS prompt interception (`vj_l10n_diag`) |
| **3. Logo, Intro H4M & Title** | Step until `major=3` -> `vj_inject_pad(START=0x1000)` -> step to `major=5` (`0x05000000`) | `0x8030C9A0` transitions `1 -> 2 -> 3 -> 4 -> 5` (`0x8019F848`); `vj_gx_diag` confirms `4:3` pillarbox on `title.h4m` | `DEC-022` `StylizedArtSkip` preserves title art; zero stretch |
| **4. Difficulty Select** | `vj_inject_pad(A=0x0100)` on `NEW GAME` -> confirm `major=6` -> `A=0x0100` | `vj_read_be_u32(g_sys + 0xD4)` unlock mask (`0x01`/`0x02`); capture `difficulty.bmp` via `vj_save_screenshot_bmp` | Smooth transition from Title fiber (`0x8019E9F8`) to Stage 1 |
| **5. Episode 1–7 Progression** | Step & play across Episodes 1–7 (`/core/st000mes.eff` .. `/core/st064mes.eff`, `/bgm/stage00.bkr` .. `stage08.bkr`) | `vj_read_be_u32(g_sys + 0xB4)` frame counter advancing; `vj_gx_diag` `target_aspect ≈ 1.778`; `vj_audio_diag` `32000 Hz` | Zero crashes, zero stale `GXCopyTex` ghosting, clean `l10n_diag` |
| **6. Slow / Mach / Zoom VFX** | Inject `L` (`0x0040` Slow), `R` (`0x0020` Mach), `Z` (`0x0010` Zoom) + attack inputs | `vj_read_be_u32(g_sys + 0xAB8)` non-zero VFX bitmask; `g_sys + 0x1B8C` FOV responds to Zoom | Identical film-sprocket masks & audio pitch tracking on Vulkan & D3D11 |
| **7. Boss Gauntlet (Ep 6–7)** | Advance through Magnificent Five (`/core/st051mes.eff`..`st055mes.eff`) & Final Battle (`st060mes.eff`..`st064mes.eff`) | Monitor `vj_perf_telemetry` P95/P99 frame times & `vj_runtime_diag` Arena free bytes | Stable 60 fps pacing, zero memory leaks, clean multi-phase boss AI |
| **8. Credits & Replay Determinism** | Complete Episode 7 -> observe Credits & Result -> run `vj_tas_control` + `vj_savestate_verify` | Compare multi-region FNV-1a/CRC32 checkpoints before and after TAS playback | Zero GPR/MEM1/ARAM desync; identical Vulkan vs D3D11 progression |

## 3. Dual-Backend Parity & Evidence Sign-Off

1. **Pixel & Frame Hash Comparison**: Export screenshots at Progressive Scan, Title (`major=5`), Difficulty (`major=6`), Stage 1 Slow/Mach/Zoom, and Pause (`START=0x1000`) on both `--backend vulkan` and `--backend d3d11`.
2. **Aspect Ratio Matrix**: Repeat Stage 1 VFX & FMV checks under `--aspect 4:3`, `--aspect 16:9`, and `--aspect 21:9` confirming `4:3` FMV pillarbox isolation and unstretched 2D HUD (`PAR == 1.0`).
3. **Final Hygiene Confirmation**: Verify no temporary `.bmp` captures or local `.iso` paths remain tracked in Git before release tagging.

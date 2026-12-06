# GVFJ08 Runtime State Map & Phase 4 MCP Progression Guide

> **Target**: *Viewtiful Joe: Revival* (`GVFJ08`, Rev 0, NTSC-J)  
> **Companion Data**: `re_data/re_anchors_phase4_gameplay.json`  
> **Evidence Policy**: All addresses in **Verified** tables come directly from `re_data/re_anchors_batch01.json`, `re_data/dol_gameplay_fsm_disasm.txt`, and `re_data/fst_eff_dat_inventory.txt`. Any post-difficulty Stage 1–7 runtime transition not directly covered by the current disassembly slice is explicitly marked **Inferred**.

## 1. Global SDA & BSS Memory Anchors (Verified)

| Symbol / Role | Address | Notes |
| :--- | :--- | :--- |
| `r13` (SDA1 Base) | `0x80340440` | Small-data base for global pointers & flags |
| `r2` (SDA2 Base) | `0x80350440` | Read-only small-data base |
| `g_sys` Pointer | `0x80338F90` | `lwz r11, -29872(r13)` -> heap/BSS system struct |
| `g_sys_flags` | `0x80338F94` | `0x2000` skips card/prog prompt to title; `0x08000000` (masked `0x28000000`) triggers soft-reset (`0x800E2414`) |
| `g_gx_fifo_buf` / `g_gx_fifo_obj` | `0x80338FA4` / `0x80338FA8` | Initialized by `GXInit` (`0x801E69DC`) in `gx_vi_init` (`0x800E24AC`) |
| `g_card_work_ptr` | `0x80338EE0` | 108-byte card state struct cleared after `data/card.dat` unpack |
| `g_title_ctx` Pointer | `0x80339024` | Points to `0x8030C9A0` (664 bytes = `0x298`) |
| `g_title_ctx` BSS Base | `0x8030C9A0` | Title/Boot/Difficulty FSM context block |
| `port0_pad` (`held`/`trig`/`rel`/`rep`) | `0x8026F7B4`..`0x8026F7C0` | Updated every frame by `pad_poll_and_process` (`0x800F944C`) |

## 2. `g_sys` Key Struct Offsets (Verified)

Dereference `u32 g_sys = read_be_u32(0x80338F90)` first, then inspect relative offsets via MCP `read_be_range`:

| Offset | Type | Field | Observed In | Usage |
| :--- | :--- | :--- | :--- | :--- |
| `+0x00A4`..`+0x00B0` | `u32[4]` | `viewport_{x,y,w,h}` | `0x800E24AC`, `0x800E272C` | Passed to `GXSetViewport`/`GXSetScissor` every frame |
| `+0x00B4` | `u32` | `main_loop_frame_counter` | `0x800E1D58` | Monotonic frame tick counter (increments post-VSync) |
| `+0x00C4` / `+0x00C8` / `+0x00CC` | `u32[3]` | `xfb_{front,back,draw}_ptr` | `0x800E24AC` | Double-buffered XFB addresses (`0x80400000` base) |
| `+0x00D0` | `u32` | `last_vi_retrace_count` | `0x800E1D58` | Compared against `VIGetRetraceCount` (`0x801CEBF4`) |
| `+0x00D4` | `u32` | `difficulty_unlock_flags` | `0x8019FC1C` | Bit `0x02` = Ultra V-Rated/V-Rated; Bit `0x01` = V-Rated |
| `+0x0AB8` | `u32` | `vfx_active_bitmask` | `0x801AA990`..`0x801AAAD0` | Active VFX screen-effect bitmask (SLOW/MACH/ZOOM/Film) |
| `+0x0CC4` | `u8` | `display_fade_or_clear_state` | `0x800E24AC` | Cleared after initial `VISetBlack(0)` |
| `+0x1A3C` | `Mtx44` | `cached_3d_proj_mtx` | `0x80003E6C` | Cached 3D perspective matrix (`C_MTXPerspective`) |
| `+0x1B8C` | `f32` | `camera_fovy_deg` | `0x80003E6C`, `0x801A8D68` | Active 3D camera vertical FOV (degrees) |

## 3. Main Loop Pipeline (`0x800E1D58`, Verified)

1. **One-time Startup**: `0x801BBDC4` -> `0x800E1E0C` (`OSInit`, `VIInit`, memory arena `0x8000A6C8`) -> `0x800E53F0` -> `0x800E39B4(0, 0x800E20A8)` (root fiber registration).
2. **Per-Frame Loop (`0x800E1D88` -> `0x800E1E08`)**:
   - `0x800E272C`: Frame-begin viewport/scissor & cache invalidation (`GXInvalidateVtxCache` / `GXInvalidateTexAll`).
   - `0x800F944C`: Controller polling (`PADRead` -> `0x8026F7A0`).
   - `0x800E529C`: Disc/reset gate (skips tick if returning `0`).
   - `0x800E389C`: Cooperative fiber scheduler tick (executes active scene fiber such as `0x8019E9F8`).
   - `0x80122FC0`: Audio/sequence update.
   - `0x800E28E8`: Scene render commit.
   - `0x8000B480`: Async DVD/ARAM worker poll; if non-zero, runs `0x800E2960` and `0x800E21D4` (XFB present).
   - `0x800E1DBC`: Soft-reset flag test on `0x80338F94`; if triggered, cleans up via `0x800E2414` and restarts root fiber.
   - `0x800E1DD4`..`0x800E1E08`: Retrace pacing (`VIWaitForRetrace` until `retrace >= g_sys+0xD0 + 1`) and `g_sys+0xB4` increment.

## 4. End-to-End State Transition Map

| Phase | `g_title_ctx` (`0x8030C9A0`) | Handler / Anchor | Confidence | Progression Trigger & Observation |
| :--- | :--- | :--- | :--- | :--- |
| **0. Boot & Progressive Scan** | `major=0`, `sub=0..3` | `0x8019ED38` -> `0x801A5390` | **Verified** | `sub=1` runs Progressive Scan prompt (900-frame timeout at `+0x0C`); `A` (`0x0100`) confirms. `sub=2..3` loads `data/card.dat` (`0x8020D784`) into `0x811F8000`. |
| **1. `title00.dat` Kickoff** | `major=1`, `sub=0` | `0x8019EEA4` | **Verified** | Enqueues `data/title00.dat` (`0x802018C8`) async DVD transfer. |
| **2. `title00.dat` Wait** | `major=2`, `sub=0` | `0x8019EF4C` | **Verified** | Polls `dat_poll_complete` (`0x8000B674`) and unpacks title assets. |
| **3. Logo & Intro H4M** | `major=3`, `sub=0..1` | `0x8019EFF0` | **Verified** | Spawns logo sprite layers (`+0x40..+0x50`) and plays intro movie (`title.h4m`); `START` (`0x1000`) skips once DVD streaming is active. |
| **4. Title Menu Entrance** | `major=4`, `phase +0x3C ∈ {0,1,2,9,10}` | `0x8019F2D0` | **Verified** | Checks `port0_trig & 0x1000` (`START`) to fast-forward entrance and spawns menu panel (`+0x78`). |
| **5. Title Screen Interactive** | `major=5` (`0x05000000`) | `0x8019F848` | **Verified** | Cursor selects `NEW GAME` / `LOAD GAME` / `OPTION`; press `A` (`0x0100`) on `NEW GAME`. |
| **6. Difficulty Select** | `major=6`, `sub=0..6` | `0x8019FC1C` | **Verified** | Checks `g_sys+0xD4` unlock mask; renders `SWEET`/`KIDS`/`ADULT`/`@-RATED` via `0x8011BE50`. Press `A` (`0x0100`) to start Episode 1. |
| **7. Stage 1 Theater Intro** | Fiber handoff | `Inferred` | **Inferred** | Title fiber yields/hands off to Stage loader; watch FST reads for `/core/st000mes.eff` and `/bgm/stage00.bkr`. |
| **8. Live Combat & VFX** | Stage fiber active | `0x80003E6C`, `0x801AA990` | **Inferred** | 3D camera executes `C_MTXPerspective`; `g_sys+0xAB8` toggles non-zero on `L` (SLOW), `R` (MACH), `Z` (ZOOM). |
| **9. Pause / Shop / Result** | Overlay active | `Inferred` | **Inferred** | `START` (`0x1000`) enters Pause/Option; end-of-episode opens Power-Up Shop & Episode Result (observe `l10n_diag` & `gx_diag`). |

## 5. Phase 4 `--mcp-stdio` Automated Progression Roadmap

Use the upgraded MCP tools (`read_be_range`, `gx_diag`, `l10n_diag`, `audio_diag`) in `vj_port --mcp-stdio`:

1. **Boot & Title Verification**:
   - `boot` -> `read_be_range(address="0x80000000", length=32)` to verify `GVFJ08` MEM1 header.
   - Advance through Progressive Scan (`inject_pad` `A=0x0100`) and Intro (`START=0x1000`) until `read_be_range(address="0x8030C9A0", length=16)` reports `major_state == 0x05` (`0x05000000`).
2. **Difficulty Select -> Stage 1 Entry**:
   - Inject `A=0x0100` for 4 frames, release, step 30 frames, confirm `major_state == 0x06` (`0x8030C9A0`).
   - Capture `difficulty.bmp` via `screenshot`, verify `g_sys+0xD4` via `read_be_u32`, then inject `A=0x0100` to enter Stage 1 (Theater).
3. **Stage 1 Live Combat & VFX Verification (Inferred Watchpoints)**:
   - Step frames until `gx_diag` shows active 3D perspective frames (`fifo_writes` advancing) and `l10n_diag` reports active overlay strings.
   - Inject `L` (`0x0040`), `R` (`0x0020`), and `Z` (`0x0010`) individually, polling `read_be_u32(g_sys + 0xAB8)` and capturing screenshots to verify D3D11/Vulkan VFX parity.
   - Inject `START` (`0x1000`) to verify Pause menu `l10n_diag` + `audio_diag` stability.

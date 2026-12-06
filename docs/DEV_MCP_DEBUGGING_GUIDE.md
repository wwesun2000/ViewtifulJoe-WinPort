# Viewtiful Joe WinPort — Embedded `--mcp-stdio` Debugging & Regression Guide

[Architecture Guide](ARCHITECTURE.md) · [PPC Lifted ABI Spec](PPC_LIFTED_ABI_SPEC.md) · [GVFJ08 Runtime State Map](GVFJ08_RUNTIME_STATE_MAP.md) · [README](../README.md)

> **Transport**: JSON-RPC 2.0 over standard input/output (`--mcp-stdio`), supporting both `Content-Length` framed messages and newline-delimited JSON-RPC. Implemented in `src/mcp/vj_mcp_server.*` and unified across **22 tools** by `src/mcp/vj_mcp_unified_router.*`.

## 1. Launching the Embedded MCP Server

```powershell
.\vj_port.exe --mcp-stdio --headless --iso path/to/your_disc.iso
```

Handshake sequence:
1. Send `initialize` -> returns server metadata and protocol version.
2. Send `ping` -> returns `{}` liveness confirmation.
3. Send `tools/list` -> returns the complete 22-tool JSON Schema catalog.
4. Send `tools/call` (or invoke tool name directly) -> returns deterministic JSON payloads.

## 2. Complete 22-Tool MCP Surface (`VjMcpUnifiedRouter`)

### A. 16 Core `IMcpDebugTarget` Tools

| # | Tool Name | Mode | Purpose |
| :-: | :--- | :---: | :--- |
| 1 | `vj_boot` | Mutating | Mounts and boots the specified `.iso`/`.gcm` disc image |
| 2 | `vj_reset` | Mutating | Resets guest PPC/HLE/VI state to cold boot |
| 3 | `vj_step_frames` | Mutating | Steps deterministic guest execution by `count` frames (bounded by `max_insns_per_frame`) |
| 4 | `vj_inject_pad` | Mutating | Injects Port 0..3 GameCube buttons, analog sticks, and L/R triggers |
| 5 | `vj_framebuffer_info` | Read-Only | Returns active XFB dimensions, frame counter, `has_pixels`, and FNV-1a pixel hash |
| 6 | `vj_save_screenshot_bmp` | Read-Only | Exports current RGBA8 framebuffer to a 24-bit BMP file on disk |
| 7 | `vj_read_be_u32` | Read-Only | Reads one big-endian 32-bit word from MEM1 |
| 8 | `vj_write_be_u32` | Mutating | Writes one big-endian 32-bit word to MEM1 (bounds-checked) |
| 9 | `vj_read_regs` | Read-Only | Snapshots `PC`, `LR`, `CTR`, `XER`, `MSR`, `CR`, `r0..r31`, and TimeBase ticks |
| 10 | `vj_gx_diag` | Read-Only | Reports GX FIFO byte count, aspect ratio mode, `target_aspect`, and ortho bounds |
| 11 | `vj_iso_info` | Read-Only | Reports loaded GameID, title, revision, DOL entry point, and FST file count |
| 12 | `vj_list_fst` | Read-Only | Lists disc FST paths matching an optional substring filter and limit |
| 13 | `vj_read_be_range` | Read-Only | Reads up to 256 contiguous big-endian bytes from MEM1 |
| 14 | `vj_l10n_diag` | Read-Only | Reports active locale (`zh_CN`/`en_US`/`ja_JP`), dictionary entry count, and overlay count |
| 15 | `vj_audio_diag` | Read-Only | Reports AX sample rate (`32000 Hz`), active voices, mixed frames, and mute/volume |
| 16 | `vj_runtime_diag` | Read-Only | Reports OSThread list, Arena free bytes, pending DVD callbacks, and VFX flags |

### B. 6 Extended `VjMcpExtendedDispatcher` Tools

| # | Tool Name | Purpose |
| :-: | :--- | :--- |
| 17 | `vj_mem_watch` | Adds/removes/lists MEM1 read/write watchpoints & drains watchpoint hit events |
| 18 | `vj_mem_freeze` | Manages persistent per-frame U8/U16/U32 MEM1 value freezes for debugging |
| 19 | `vj_mem_diff` | Captures and diffs MEM1 byte/word snapshots across frames |
| 20 | `vj_perf_telemetry` | Exports 600-frame ring P50/P95/P99 frame times, PPC MIPS, GX draws, and DVD throughput |
| 21 | `vj_tas_control` | Starts/stops `.vjrec` TAS recording or seeks/plays deterministic frame sequences |
| 22 | `vj_savestate_verify` | Captures multi-region FNV-1a/CRC32 checkpoints and pinpoints GPR/MEM1/ARAM desyncs |

## 3. JSON-RPC 2.0 Examples

### Request: Step 30 Frames
```json
{"jsonrpc":"2.0","id":10,"method":"tools/call","params":{"name":"vj_step_frames","arguments":{"count":30,"max_insns_per_frame":250000}}}
```

### Request: Inject Slow (`L = 0x0040`) on Port 0
```json
{"jsonrpc":"2.0","id":11,"method":"tools/call","params":{"name":"vj_inject_pad","arguments":{"port":0,"buttons":64,"trigger_l":220}}}
```

### Request: Inspect Runtime Diagnostics
```json
{"jsonrpc":"2.0","id":12,"method":"tools/call","params":{"name":"vj_runtime_diag","arguments":{}}}
```

## 4. Headless Stage 1–7 Regression Workflow

1. **Boot & Progressive Scan**: Call `vj_boot`, step until `g_title_ctx` reaches Progressive Scan prompt, inject `A` (`0x0100`) to confirm.
2. **Title & Difficulty Select**: Step until `title_menu_phase` stabilizes, inject `START` (`0x1000`) -> select `Kids` / `Sweet Mode` -> confirm `A`.
3. **Stage 1–7 VFX Verification**: Hold `L` (`0x0040` Slow), `R` (`0x0020` Mach Speed), and `Z` (`0x0010` Zoom In) in turn; assert `vj_runtime_diag` reports non-zero `vfx_mode_flags` and `vj_audio_diag` pitch tracking responds cleanly.
4. **Widescreen & Golden Frame Check**: Call `vj_gx_diag` to assert `target_aspect` matches `16:9` (~`1.778`), capture `vj_framebuffer_info` FNV-1a/CRC32 stability across consecutive frames, and optionally export a BMP via `vj_save_screenshot_bmp`.
5. **Determinism Check**: Capture checkpoints before and after TAS replay via `vj_savestate_verify` to confirm zero MEM1/ARAM/GPR desync.

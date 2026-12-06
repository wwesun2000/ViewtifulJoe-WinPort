# Viewtiful Joe WinPort — Gekko PowerPC Lifted C++20 ABI Specification

[Architecture Guide](ARCHITECTURE.md) · [GVFJ08 Runtime State Map](GVFJ08_RUNTIME_STATE_MAP.md) · [MCP Debugging Guide](DEV_MCP_DEBUGGING_GUIDE.md) · [README](../README.md)

> **Scope**: Defines the clean-room C++20 calling convention, big-endian memory layout, Paired-Singles quantization rules, and Zero Non-Entry dispatch invariants shared between `src/runtime/vj_ppc_runtime.*`, `src/decompiled/vj_decomp_abi_types.hpp`, and `VjDecompDispatchRegistry`.

## 1. Big-Endian Guest Memory Map

| Region | Logical Base | Size | Endianness | Purpose & Guardrails |
| :--- | :--- | :--- | :---: | :--- |
| **MEM1 (Cached)** | `kGcRamBase` (`1u << 31`) | `24 MiB` (`0x01800000`) | Big-Endian | Main DOL `.text`/`.data`/`.bss`, `OSArena`, stacks, XFB double buffers, GX FIFO |
| **MEM1 (Uncached Alias)** | `kGcRamUncachedBase` (`3u << 30`) | `24 MiB` | Big-Endian | Uncached DMA / XFB / hardware-coherent alias to MEM1 |
| **ARAM (Auxiliary RAM)** | `0x00000000` (ARAM space) | `16 MiB` (`0x01000000`) | Big-Endian | DSP-ADPCM audio streams & ARQ async DMA (`0x0000..0x3FFF` OS/DSP reserved) |
| **Locked L1 Data Cache** | `0xE0000000` | `16 KiB` (`0x4000`) | Big-Endian | Scratchpad / GX display-list staging |
| **Write-Gather Pipe (WGP)** | `0xCC008000` | 32-byte burst | Big-Endian | Streaming vertex attributes into `VjGxFifo` |

Low MEM1 offsets below `0x00003100` hold Dolphin OS boot vectors and BI2 metadata and are protected against invalid guest writes.

## 2. Gekko PowerPC Register & SDA Conventions (`GVFJ08` Rev 0)

| Register | ABI Role | Verified `GVFJ08` Value / Convention |
| :--- | :--- | :--- |
| **`r1`** | Stack Pointer (`SP`) | 8-byte aligned (16-byte preferred), grows downward; back-chain word at `0(r1)` and saved `LR` at `4(r1)` |
| **`r2`** | Read-Only Small Data Area (`SDA2`) | `kGcRamBase \| 0x00350440` (`const` literals & float constants) |
| **`r13`** | Read-Write Small Data Area (`SDA1`) | `kGcRamBase \| 0x00340440` (global pointers: `g_sys` at `-0x74B0(r13)` -> `+0x00338F90`, `g_title_ctx` at `+0x00339024`) |
| **`r3..r10`** | Integer / Pointer Arguments & Return | Up to 8 register arguments; return value in `r3` (64-bit in `r3:r4`) |
| **`f1..f8`** | Floating-Point / Paired-Singles Args | IEEE-754 double in `ps0` + `ps1`; return value in `f1` |
| **`r14..r31`, `f14..f31`** | Non-Volatile (Callee-Saved) | Must be preserved across lifted C++20 handler invocations |
| **`LR` / `CTR` / `CR` / `XER`** | Link, Count, Condition, Fixed-Point Exc | `CR2..CR4` callee-saved; `CR0, CR1, CR5..CR7` volatile |

## 3. Endian-Safe Matrix & Struct Views (`src/decompiled/vj_decomp_abi_types.hpp`)

All guest memory accesses from little-endian x86-64 host C++20 code **must** convert big-endian words explicitly (never `reinterpret_cast` raw MEM1 pointers):

- **`BeMtx34`** (`48 bytes`, row-major `3x4` big-endian IEEE-754 `float`): matches Dolphin SDK `Mtx` used for model-view transforms (`C_MTXConcat`, `C_MTXTrans`, `C_MTXScale`).
- **`BeMtx44`** (`64 bytes`, row-major `4x4` big-endian IEEE-754 `float`): matches Dolphin SDK `Mtx44` used for projection matrices (`g_sys + 0x1A3C`, `C_MTXPerspective`, `C_MTXOrtho`).
- **`GSysView`**: bounds-checked wrapper over `g_sys` (`+0x00A4..+0x1B8C`, minimum span `0x1B90` bytes) exposing viewport, `main_loop_frame_counter` (`+0x00B4`), `difficulty_unlock_flags` (`+0x00D4`), `vfx_active_bitmask` (`+0x0AB8`), and `camera_fovy_deg` (`+0x1B8C`).
- **`GTitleCtxView`**: bounds-checked wrapper over `g_title_ctx` (`664 bytes` at `kGcRamBase | 0x0030C9A0`) exposing `major_state`, `sub_state`, `prog_scan_state`, and `title_menu_phase`.

## 4. Gekko Paired-Singles & `GQR0..7` Quantization Rules

Gekko extends PowerPC with dual single-precision registers `(ps0, ps1)` and 8 Graphics Quantization Registers (`GQR0..7`):

- **Bit layout of `GQRn`**:
  - Load scale: bits `21..16` (signed 6-bit exponent `LD_SCALE`, `[-32, +31]`, multiplier `2^(-LD_SCALE)`)
  - Load type: bits `18..16` -> `0=float`, `4=u8`, `5=u16`, `6=s8`, `7=s16`
  - Store scale: bits `13..8` (signed 6-bit exponent `ST_SCALE`, multiplier `2^(+ST_SCALE)`)
  - Store type: bits `2..0` (same type encoding as load)
- **Saturation & Rounding**: Integer quantized stores (`u8`/`u16`/`s8`/`s16`) must saturate cleanly to type bounds (`[0, 255]`, `[0, 65535]`, `[-128, 127]`, `[-32768, 32767]`) without UB on `NaN`/`Inf`.

## 5. Zero Non-Entry Dispatch Rule (`VjDecompDispatchRegistry`)

To preserve deterministic recompilation safety (`DEC-010`, `DEC-011`):
1. Every registered lifted handler address **must** fall within the verified `.text` section bounds and match a known function entry point from `re_data/vj_text_symbols.json`.
2. Mid-function hook addresses (non-entry offsets) are rejected unconditionally at registration time and blocked by `tools/ngc_audit.py`.
3. Non-`GVFJ08` Rev 0 editions (`GVFE08`, `GVFP08`, or unrecognized revisions) automatically disable static `.text` hooks and degrade safely to SDK signature matching plus generic GX projection overrides.

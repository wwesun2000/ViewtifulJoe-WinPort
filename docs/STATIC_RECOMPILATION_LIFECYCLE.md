# Viewtiful Joe Revival (GVFJ08) — Static Recompilation Lifecycle (DOL to C++20)

[Architecture Guide](ARCHITECTURE.md) · [Gekko PPC Lifted ABI Spec](PPC_LIFTED_ABI_SPEC.md) · [GVFJ08 Runtime State Map](GVFJ08_RUNTIME_STATE_MAP.md) · [README](../README.md)

> **Scope**: End-to-end engineering reference for statically lifting and validating GameCube `GVFJ08` (Rev 0, NTSC-J) executables into clean-room C++20 modules without bundling any copyrighted game assets or disassembly dumps (`DEC-002`, `DEC-010`, `DEC-011`).

## 1. End-to-End Pipeline Overview

```text
User-Provided ISO/GCM (Runtime Stream Only)
   │
   ▼
[Stage 1] DOL Section Mapping (.text / .data / .bss / SDA1 / SDA2)
   │
   ▼
[Stage 2] Function Entry Symbol Recovery (re_data/vj_text_symbols.json)
   │
   ▼
[Stage 3] Dolphin SDK Fingerprinting (OS / VI / PAD / DVD / CARD / GX / AX)
   │
   ▼
[Stage 4] Zero Non-Entry HLE Hook & Dispatch Registration (tools/ngc_audit.py)
   │
   ▼
[Stage 5] Clean-Room C++20 Lifting (Big-Endian Views + Paired-Singles ABI)
   │
   ▼
[Stage 6] Dual-Backend & --mcp-stdio Lockstep Validation (Vulkan 1.3 / D3D11)
```

## 2. Stage 1 — DOL Memory Layout & Verified SDA Anchors

At runtime, `IsoStreamReader` streams the GameCube disc header and `main.dol` directly into the 24 MiB big-endian `MEM1` buffer (`kGcRamBase = 0x80000000`). Low `MEM1` offsets below `0x00003100` hold Dolphin OS boot vectors and BI2 metadata and are write-protected against invalid guest writes.

Verified `GVFJ08` Rev 0 global anchors (see [`re_anchors_phase4_gameplay.json`](../re_data/re_anchors_phase4_gameplay.json)):

| Anchor | Verified Address | Role |
| :--- | :--- | :--- |
| `.text` Verified Span | `0x80003100`..`0x801F6760` | Executable PowerPC code range |
| `r13` (`SDA1` Base) | `0x80340440` | Read-write small-data base for global pointers and flags |
| `r2` (`SDA2` Base) | `0x80350440` | Read-only small-data base for floating-point/string constants |
| `g_sys` Pointer | `0x80338F90` | Points to runtime system struct (`+0x00A4..+0x1B8C`, min span `0x1B90`) |
| `g_sys_flags` | `0x80338F94` | `0x2000` fast-title skip; `0x08000000` (masked `0x28000000`) soft-reset |
| `g_gx_fifo_buf` / `g_gx_fifo_obj` | `0x80338FA4` / `0x80338FA8` | GX command FIFO ring buffer and descriptor |
| `g_card_work_ptr` | `0x80338EE0` | Memory card work struct cleared after `data/card.dat` unpack |
| `g_title_ctx` Pointer / BSS | `0x80339024` / `0x8030C9A0` | 664-byte Title/Boot/Difficulty FSM block |
| `port0_pad` (`held`/`trig`/`rel`/`rep`) | `0x8026F7B4`..`0x8026F7C0` | Per-frame controller state updated by `0x800F944C` |

## 3. Stage 2 — Function Entry Symbol Recovery

Static analysis recovers every valid `.text` function entry address into `re_data/vj_text_symbols.json` using:

1. Direct branch-and-link (`bl`) call-graph targets starting from the DOL entry point and main loop (`0x800E1D58`).
2. Prologue/epilogue boundary scanning (`stwu r1, -N(r1)` / `mflr r0` / `blr`) aligned to 4-byte PowerPC instruction boundaries.
3. Cooperative fiber entry registration (e.g., root fiber `0x800E20A8` registered via `0x800E39B4`, and title fiber `0x8019E9F8`).

Only verified function entry points are recorded as valid dispatch targets; mid-function basic-block offsets are excluded.

## 4. Stage 3 — Dolphin SDK Fingerprinting & Safe Region Degradation

Standard Dolphin SDK routines are identified by structural instruction patterns and cross-checked across regions:

- **Core OS / Video / Input**: `OSInit` (`0x801BD6B8`), `VIInit` (`0x801CD83C`), `VIWaitForRetrace` (`0x801CDCEC`), `VIGetRetraceCount` (`0x801CEBF4`), `pad_poll_and_process` (`0x800F944C`).
- **Graphics & Font**: `GXInit()` is **never** intercepted so game-side FIFO initialization remains intact; `OSGetFontTexel` callbacks are preserved for native glyph probing while `C_MTXPerspective` (`0x80003E6C`) feeds true `16:9` / `21:9` camera aspect injection.
- **Region Compatibility (`GVFE08` / `GVFP08`)**: Non-`GVFJ08` Rev 0 builds automatically disable static `.text` address hooks and fall back to SDK signature matching plus generic GX projection overrides (`src/runtime/vj_region_compat.hpp`).

## 5. Stage 4 — Zero Non-Entry HLE Hooks (`DEC-010`, `DEC-011`)

Every HLE `case 0x80xxxxxx:` dispatch in `src/runtime/` and every lifted handler registered with `VjDecompDispatchRegistry` must obey two strict invariants:

1. **Entry-Point Exclusivity**: The address must exist as a `.text` entry symbol in `re_data/vj_text_symbols.json`. Mid-function hooks are rejected at registration time and blocked in CI by [`tools/ngc_audit.py`](../tools/ngc_audit.py).
2. **Anchor Cross-Check**: Global pointers and `g_sys`/`g_title_ctx` offsets are verified continuously across `re_data/re_anchors_*.json`, `include/vj_game_adapter.hpp`, and `src/decompiled/vj_decomp_abi_types.hpp` to prevent silent drift.

## 6. Stage 5 — Clean-Room C++20 Lifting & ABI Discipline

Lifted gameplay, combat, and stage modules in `src/decompiled/` follow strict host/guest isolation rules defined in [PPC_LIFTED_ABI_SPEC.md](PPC_LIFTED_ABI_SPEC.md):

- **Explicit Big-Endian Views**: Host x86-64 code never `reinterpret_cast`s raw `MEM1` pointers; all accesses go through `BeMtx34`, `BeMtx44`, `GSysView` (`+0x00A4..+0x1B8C`), and `GTitleCtxView` (`0x8030C9A0`, 664 bytes).
- **Gekko Paired-Singles & `GQR0..7`**: Dual single-precision `(ps0, ps1)` lanes and quantized integer loads/stores (`u8`/`u16`/`s8`/`s16`) saturate cleanly without undefined behavior on `NaN`/`Inf`.
- **Main Loop Frame Order (`0x800E1D58`)**: Preserves exact per-frame ordering: viewport/scissor (`0x800E272C`) -> PAD poll (`0x800F944C`) -> disc/reset gate (`0x800E529C`) -> fiber tick (`0x800E389C`) -> audio tick (`0x80122FC0`) -> scene commit (`0x800E28E8`) -> DVD/ARAM poll (`0x8000B480`) -> post-render (`0x800E2960`) -> XFB present (`0x800E21D4`) -> retrace pace (`0x801CEBF4`).

## 7. Stage 6 — Lockstep Validation & CI Gates

Every lifted subsystem is verified through three complementary layers:

1. **Static Compliance**: `tools/ngc_audit.py --check-todos --check-launcher-static` verifies zero copyrighted assets, zero hardcoded local drive paths, zero non-entry hooks, and `DEC-004` static launcher compliance.
2. **Deterministic C++20 Unit Suites**: Standalone MSVC `/std:c++20 /W4 /utf-8` targets verify paired-singles math, GX 192B UBO parity between Vulkan 1.3 and D3D11, localization pagination, and clean-room FSM/combat models.
3. **`--mcp-stdio` Automated Progression**: Headless regression runners drive `boot` -> Progressive Scan (`0x801A5390`) -> Title Interactive (`0x8030C9A0 == 0x05000000`) -> Difficulty Select (`0x06000000`, checking `g_sys+0xD4`) -> Stage 1 live VFX (`g_sys+0xAB8`) and `4:3`/`16:9`/`21:9` ortho-bounds assertions.

# Viewtiful Joe WinPort — Wave 11 (VjV15) Zero-Copyright AOT Static Recompiler Architecture & Operations Guide
# 零版权本地 PPC→C++20 静态重编译架构与操作手册

## 1. Architecture Overview / 架构总览

Wave 11 (`VjV15`) introduces a **generic, zero-copyright GameCube Gekko PowerPC 750CL to C++20 Ahead-of-Time (AOT) Static Recompiler Toolchain**. The repository ships **zero** copyrighted `.iso`, `.gcm`, `.dol`, `.rel`, BIOS, or game machine-code artifacts. Instead, on the user's own machine, the local pipeline reads the user's legally dumped ISO strictly in memory, decodes `.text` functions into sharded MSVC `/std:c++20 /O2 /W4` translation units under gitignored `build/generated_aot/`, compiles `vj_aot_generated.lib`, and dispatches native C++20 functions in **O(1)** time directly from `VjAotDispatchRuntime` while always preserving **Dolphin HLE hook priority** (`GX*`, `VI*`, `OS*`, `DVD*`, `AX*`, and `PSVEC`/`PSMTX`/`C_QUAT` native math).

```mermaid
flowchart LR
    ISO["User Local Legal ISO (In-Memory Read Only)"] --> PIPE["vj_v15_aot_build_pipeline.py (DOL .text Extractor)"]
    SYM["re_data/vj_text_symbols.json (5,854 Entries)"] --> PIPE
    SDK["re_data/vj_sdk_matches.json (SDK boundaries and optional exclusions)"] --> PIPE
    PROF["VjV15PcHotspotProfiler (Top-N Hotspots JSON)"] --> PIPE
    PIPE --> DEC["vj_v15_ppc_isa_decoder.py (Gekko 750CL Decoder & CFG)"]
    DEC --> EMIT["vj_v15_ppc_to_cpp20_emitter.py (Sharded C++20 Emitter)"]
    EMIT --> GEN["build/generated_aot/ (Gitignored Shards + Registry)"]
    GEN --> LOCK["vj_v15_aot_lockstep_verifier.py (Bit-Exact Lockstep Gate)"]
    LOCK --> ALLOW["aot_verified_allowlist.json (Zero-Divergence Allowlist)"]
    ALLOW --> MSVC["MSVC 2022 /std:c++20 /O2 /MP (vj_aot_generated.lib)"]
    MSVC --> RT["VjAotDispatchRuntime (O(1) Flat Table + HLE Priority)"]
    RT --> INTERP["PpcInterpreter Fallback (Rare Opcodes / Denylist)"]
```

---

## 2. Performance & Compliance Comparison / 性能与合规边界对比

With `--include-unhooked-sdk`, the GVFJ08 revision 0 local Release build compiles 5,854 functions across 16 shards, including the 25 matched HVQM4 video decoder entries. The emitter lowers 511,075 of 511,384 static instructions. The interpreter handles the remaining 309. Runtime hook-slot checks give active hooks priority even when their entry PCs have compiled code.

### Hard Compliance Boundaries / 合规硬边界
1. **Zero Copyright Assets in Git**: No `.iso`, `.gcm`, `.dol`, `.rel`, or game-derived C++ files are ever committed. Both `vj_v15_ppc_to_cpp20_emitter.py` and `vj_v15_aot_build_pipeline.py` actively refuse output paths inside `src/`, `include/`, or `assets/`.
2. **In-Memory Extraction Only**: `parse_gc_iso_in_memory()` reads the disc header (`0x000`, `0x420`) and DOL `.text` sections directly into RAM and never writes a `.dol` file to disk.
3. **Zero Hardcoded Game Addresses in Native SDK HLE**: `src/runtime/vj_v15_sdk_native_math_mem.{hpp,cpp}` dispatches strictly by Dolphin SDK symbol name (`PSVEC*`, `PSMTX*`, `C_QUAT*`, `memmove`, `sinf`, etc.) resolved locally from `re_data/vj_sdk_matches.json`.

---

## 3. Component Inventory / Wave 11 (VjV15) 核心组件清单

1. **ISA Decoder & CFG Analyzer (`tools/vj_v15_ppc_isa_decoder.py`)**: Decodes Gekko PowerPC 750CL integer, memory, branch/CR/SPR, FP single/double, and Paired-Singles (`psq_*`, `ps_*`) instructions, builds `BasicBlock` CFGs, and tracks register liveness and unknown opcodes.
2. **Sharded C++20 AOT Emitter (`tools/vj_v15_ppc_to_cpp20_emitter.py`)**: Emits MSVC `/std:c++20 /O2 /W4` warning-free functions with dispatchable basic blocks, batched basic-block `insn_count`/`tb_ticks` accounting, C4146-safe unsigned arithmetic, and load-balanced shards + `aot_registry.cpp` + `aot_manifest.json`.
3. **O(1) AOT Dispatch Runtime (`src/runtime/vj_v15_aot_dispatch_runtime.{hpp,cpp}`)**: Flat `[0x80003100, 0x80200000)` direct-index dispatch table (`521,152` slots), HLE-first interception, recursion depth guard (`kMaxCallDepth = 256`), zero-target trap, telemetry, bounded interpreter slices, live instruction-byte validation, and inline `vj::runtime::aot` MEM1/GQR helpers.
4. **Bit-Exact Lockstep Equivalence Verifier (`tools/vj_v15_aot_lockstep_verifier.py`)**: Compares `PpcInterpreter` vs AOT machine snapshots (`0-bit` tolerance for GPR/CR/SPR/MEM1 CRC32, configurable ULP + NaN/signed-zero handling for FP/PS), generates C++20 lockstep test harnesses, and exports `aot_verified_allowlist.json` + `denylist_pcs`.
5. **Native Dolphin SDK Math/Vector/Quat/String HLE (`src/runtime/vj_v15_sdk_native_math_mem.{hpp,cpp}`)**: Name-dispatched native C++20 implementations for `PSVEC*`, `PSMTX*`/`C_MTX*`, `PSQUAT*`/`C_QUAT*`, MEM1 fast-path `memmove`/`memcmp`/`strlen`/`strcpy`/`strncpy`/`strcmp`/`strncmp`, and standard trig/math (`sinf`–`ceilf`).
6. **Local AOT Build Pipeline (`tools/vj_v15_aot_build_pipeline.py`)**: End-to-end driver supporting `--mode top-n`, `--mode all`, and `--mode allowlist`, generating `aot_shards.rsp`, `build_aot_lib.bat` (auto-detecting VS 2022 via `vswhere.exe`), and JSON/Markdown build reports.
7. **Zero-Overhead Hotspot Profiler (`src/runtime/vj_v15_pc_hotspot_profiler.{hpp,cpp}`)**: Disabled by default (`0` heap allocation); when enabled, aggregates PC hits into function entries and exports Top-N hotspots JSON directly consumed by `--mode top-n`.

---

## 4. Step-by-Step Local Build & Verification Workflow / 本地分步构建与验收流程

> Replace `<path/to/your/game.iso>` with the local path to your own legally dumped GameCube disc image. Never place ISO files or generated AOT sources inside `src/`.

### Step 1 — Run Offline Unit Tests & Self-Tests / 运行离线单测与自测
```bash
python -m unittest discover -s tests/vj -p "test_*v15*.py" -v
python tools/vj_v15_ppc_isa_decoder.py --mock-self-test
python tools/vj_v15_ppc_to_cpp20_emitter.py --mock-self-test
python tools/vj_v15_aot_lockstep_verifier.py --mock-self-test
python tools/vj_v15_aot_build_pipeline.py --mock-self-test
```

### Step 2 — (Optional) Capture Hotspot Profile / 采集热点函数剖析数据
Enable `VjV15PcHotspotProfiler` during a representative Stage 1 3D run and export `build/aot_hotspots.json`:
- `profiler.load_symbol_entries_from_json("re_data/vj_text_symbols.json");`
- `profiler.set_enabled(true);`
- `profiler.write_json_file("build/aot_hotspots.json", 200);`

### Step 3 — Generate Sharded C++20 into `build/generated_aot/` / 生成分片 C++20 源码
**Fast Profile-Guided Mode (Top-200 Hotspots):**
```bash
python tools/vj_v15_aot_build_pipeline.py \
  --iso "<path/to/your/game.iso>" \
  --symbols re_data/vj_text_symbols.json \
  --sdk-matches re_data/vj_sdk_matches.json \
  --mode top-n --hotspots build/aot_hotspots.json --top-n 200 \
  --shards 16 --out-dir build/generated_aot --dry-run
```

**Full local build including SDK matches**
```bash
python tools/vj_v15_aot_build_pipeline.py \
  --iso "<path/to/your/game.iso>" \
  --symbols re_data/vj_text_symbols.json \
  --include-unhooked-sdk \
  --mode all --shards 16 --out-dir build/generated_aot --dry-run
```

### Step 4 — Compile `vj_aot_generated.lib` with MSVC 2022 `/std:c++20 /O2 /MP` / 编译静态库
```bat
build\generated_aot\build_aot_lib.bat
```
The pipeline also accepts `--compile`. The local Release build uses the generated library when enabled.

```bat
cmake -S . -B build/local -DVJ_ENABLE_LOCAL_AOT=ON
cmake --build build/local --config Release --target vj_port
```

`VJ_AOT_LIB` selects a different library path. For the batch build, set the environment variables of the same names. Set `VJ_DISABLE_AOT=1` before launching the linked executable for an interpreter comparison. The default build uses the interpreter and requires no generated files.

### Step 5 ? Check selected entries against the interpreter

Generate a harness with `--generate-harness build/generated_aot/aot_lockstep_harness.cpp --entries <entry-pc> ...`. Link it against the local AOT-enabled runtime and registry. Run it with three arguments, the output allowlist path, output report path and original ISO path. The harness loads the DOL in memory and requires both engines to reach the return sentinel within the same instruction budget. A case needs native execution to pass. Use `--mode allowlist --allowlist <path>` to emit only verified entries. The pipeline also excludes functions listed in `denylist_pcs` in the build or generated directory.

### Step 6 — Regression Validation / 回归验收
1. Compile and run the 3 C++20 unit test binaries under MSVC 2022 `/std:c++20 /W4 /WX`:
   - `tests/vj/test_v15_aot_dispatch_runtime.cpp`
   - `tests/vj/test_v15_sdk_native_math_mem.cpp`
   - `tests/vj/test_v15_pc_hotspot_profiler.cpp`
2. Run `git status` and confirm `build/generated_aot/` is untracked/ignored and zero protected core files were modified.

# Credits, Clean-Room Attribution & Open-Source Acknowledgements

## 1. Zero-Copyright & Clean-Room Compliance Notice (`DEC-002`)

This project is an **independent, clean-room native Windows x64 C++20 static recompilation frontend** for *Viewtiful Joe: Revival* (`GVFJ08`).

- **Zero Copyrighted Assets**: This repository contains **no** Nintendo or Capcom copyrighted game code, `.iso` / `.gcm` disc images, `.dol` / `.rel` binaries, `.eff` / `.bkr` / `.h4m` game archives, BIOS/IPL firmware, or disassembled instruction dumps.
- **User-Supplied Legal Media**: Running the game requires a user-supplied, legally dumped copy of their own Nintendo GameCube disc image, mounted locally via `--iso` or the static launcher (all disc images and local reverse-engineering scratch folders are strictly excluded by `.gitignore`).
- **Trademark Notice**: *Viewtiful Joe* is a trademark of Capcom Co., Ltd. Nintendo GameCube is a trademark of Nintendo Co., Ltd. This project is not affiliated with, endorsed by, or sponsored by Capcom or Nintendo.

## 2. Internal Reuse Foundation (`REUSE_MATRIX.md`)

Portions of the generic Layer A/B Windows platform scaffold (minimal Vulkan 1.3 loader, offline SPIR-V shader build pipeline, Win32+GDI High-DPI rasterizer, bounded rotating logger, JSON config persistence, and CJK kinsoku text-wrapping utilities) are derived from our own **`ngc-winport-kit` / `ngc-winport-template`** framework (originally validated on the `P.N.03` native Windows port baseline) and adapted cleanly to `GVFJ08` via `include/ngc_game_adapter.hpp`.

## 3. External Open-Source Architecture References (`DEC-007` & `DEC-009`)

Per `DEC-007` and `AGENTS.md`, the following open-source projects were consulted **strictly as high-level architectural and methodology references** when solving specific platform engineering challenges. No source code was copied verbatim, and no incompatible copyleft dependencies are linked into this repository:

| Project | License / Role | Architectural Inspiration Referenced |
| :--- | :--- | :--- |
| **`drhelius/Geargrafx`** | Open-source reference | Embedded `--headless` / `--mcp-stdio` self-debugging server pattern (`DEC-006`) |
| **`morluto/rea` (REA MCP)** | MIT (optional offline tool) | On-demand static reverse-engineering MCP workflow (`DEC-009`; evidence isolated outside repo) |
| **`aharonahdoot/GXRuntime`** | Architecture reference only | GameCube GX graphics state-machine & TEV/matrix pipeline design concepts |
| **`BlackLineInteractive/NWiiRecomp`** | Architecture reference only | Static PowerPC-to-C++20 lifting workflow and ABI structuring patterns |
| **`encounter/aurora`** | Architecture reference only | Modern graphics backend abstraction concepts for GX rendering |
| **`ExpansionPak/GCRecompiler`** | Architecture reference only | GameCube DOL/REL static analysis and memory-map conventions |

## 4. Build Toolchain & Standard Libraries

- **Compiler & Language**: Standard C++20 (MSVC `/std:c++20 /utf-8 /W4 /bigobj` on Windows x64; validated cross-compiler cleanly with `g++ -std=c++20 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror`).
- **System Libraries Only**: Built solely against standard Windows SDK libraries (`user32`, `gdi32`, `d3d11`, `dxgi`, `xinput`, `winmm`, `wasapi`/audio APIs) and our standalone minimal Vulkan 1.3 header — zero heavy third-party binary SDK dependencies required to compile.
- **Verification Tooling**: Python 3 standard library (`unittest`, `json`, `zipfile`, `unicodedata`, `re`) for automated symbol audits, locale glossary linting, and CI verification.

# Phase 5 Skill Evolution Pack: `ngc-winport-kit` Cross-Project Workflow & Pitfall Ledger

[简体中文](WINPORT_KIT_LESSONS_FOR_PHASE5.zh-CN.md) · [SiYuan KB Draft](SIYUAN_KB_DRAFT_GVFJ08.md) · [Template Backport Checklist](TEMPLATE_BACKPORT_CHECKLIST.md) · [Decisions Ledger](../DECISIONS.md) · [Agent Rules](../AGENTS.md)

> **Purpose**: Distill concrete, battle-tested engineering lessons from *Viewtiful Joe: Revival* (`GVFJ08`) Waves 1–5 so `ngc-winport-kit` and `ngc-winport-template` v1.1 can scale cleanly to future GameCube/Wii static recompilation ports with zero rework.

## 1. MSVC Scaling Past the Windows 8191-Character Command-Line Limit

As decompiled translation units and modular runtime libraries grow beyond ~100 `.cpp`/`.obj` files, direct `cl.exe` / `link.exe` invocations hit Windows `cmd.exe`'s 8191-character command-line ceiling and trigger `LNK1181` or truncated object lists.

### Proven Solution for `ngc-winport-template`
1. **Static Library Partitioning (`.lib`)**: Group subsystems into domain-scoped static archives (`vj_runtime.lib`, `vj_gfx.lib`, `vj_l10n.lib`, `vj_decompiled.lib`, `vj_launcher.lib`, `vj_mcp.lib`) so final executable links consume a small fixed list of archives instead of hundreds of loose `.obj` paths.
2. **Response Files (`@vj_all.rsp`)**: Emit compiler flags (`/std:c++20 /utf-8 /W4 /bigobj`) and object lists into UTF-8 response files passed via `@vj_all.rsp` to `lib.exe` and `link.exe`.
3. **Three-Way Manifest Sync**: Enforce `tools/ci_local_verify.py --check-sync` so `tests/vj/CMakeLists.txt`, `scripts/vj_build_windows.bat`, and `.github/workflows/windows-build-and-release.yml` never drift out of sync.

---

## 2. Single-Model Heavyweight Continuous Cloud Batching (Gemini 4 Neon)

Wave 1–5 demonstrated that splitting related subsystems across excessive micro-batches or persistent multi-agent Swarms creates merge conflicts, stale context, and quota overhead (`DEC-028` through `DEC-031`).

### Recommended Cloud-Local Orchestration Contract
- **Batch Sizing**: Pack up to `10` reference files (`<= 100 MB` total) per `workXX` folder with an explicit `00_TASK.txt` manifest, exact repo-relative `EXPECTED OUTPUT`, and zero artificial splitting of tightly coupled `.hpp`/`.cpp`/unit-test triplets.
- **Continuous Non-Stop Execution**: Dispatch contiguous heavyweight waves (e.g., 4–5 batches per run) under a single strong model (`Gemini 4 Neon`) writing real `.zip` deliverables (`OUT_resultXX.zip`) before uploading the `00_DONE_REPORT.json` completion sentinel (`status: "DONE"`, zero `.gdoc` shortcuts).
- **Self-Contained Compilation Rule**: Each cloud batch may `#include` only its attached reference headers and standard C++20 headers—never assuming sibling batches exist—so local integration merges cleanly in a single pass.

---

## 3. `DEC-004` Zero-Motion Static Win32 Launcher Discipline

Desktop game port launchers do not benefit from synthetic Win32 timer animations, fade-in loops, or alpha-blended splash transitions, which introduce flicker, high-DPI scaling bugs, and flaky headless captures.

### Hard Guardrails for Future Ports
- **Pure Static Win32 + Double-Buffered GDI**: Render at 1:1 physical pixels via `GetDpiForWindow` / `WM_DPICHANGED` with static four-state palette feedback (`Normal`, `Hover`, `Focused`, `Pressed`), full keyboard navigation (`Tab`/Arrows/`Home`/`End`), and drag-and-drop ISO probing.
- **Forbidden APIs in `src/launcher/`**: Strictly ban `SetTimer`, `KillTimer`, `WM_TIMER`, `AnimateWindow`, `AlphaBlend`, and `timeSetEvent`, and forbid `#include <windows.h>` inside public launcher `.hpp` headers.
- **Automated Gate**: Enforce `python tools/ngc_audit.py . --check-todos --check-launcher-static` in local CI and GitHub Actions.

---

## 4. MSVC `/W4` & Windows Runtime Pitfall Ledger

The following recurring defects were eliminated across Waves 1–5 and must remain permanent lint checks in `ngc-winport-kit`:

| Pitfall Category | Failure Mode | Mandatory Clean-Room Fix |
| :--- | :--- | :--- |
| **`VjSiPadController::poll_all()` Bitmask** | Treating the 4-bit active-port bitmask as a scalar count causes wrong multi-controller counts | Always convert via `std::popcount` from `<bit>` when counting connected/polled ports |
| **MSVC C4996 Unsafe CRT Calls** | `std::sscanf`, `std::strcpy`, `std::sprintf`, and `fopen` fail `/W4 /WX` builds | Use `std::from_chars`, `std::strtoul`, `std::snprintf`, and `std::ifstream` |
| **Windows File-Handle Locking** | Calling `std::filesystem::remove()` while an `std::ifstream`/`std::ofstream` is still open fails on NTFS | Scope file streams inside `{ ... }` blocks or call `.close()` explicitly before `std::filesystem::remove(path, ec)` |
| **Win32 Macro & Keyword Collisions** | Struct/function names `exception_code`, `min`, `max`, `near`, `far`, `interface` break under Win32 headers; HLSL keywords `pass`, `in`, `out`, `sample` fail shader compilation | Avoid all reserved identifiers; wrap `std::min`/`std::max` as `(std::min)`/`(std::max)` or explicit template args; guard `alignas(64)` structs with `#ifdef _MSC_VER #pragma warning(push) #pragma warning(disable:4324)` |
| **HLE `GXInit()` Anti-Pattern (`DEC-019`)** | Stubbing out `GXInit()` leaves `__GXData` BP/CP/XF command IDs zeroed and breaks `CMODE0`/`ZMODE` | Never HLE-intercept `GXInit()`; execute native PPC `GXInit()` and observe at Write-Gather Pipe (`0xCC008000`) |
| **Fiber Starvation (`OSReceiveMessage`)** | Blocking on empty message queues in single-threaded HLE deadlocks async DVD/CARD loads | Drain pending DVD/CARD/OSAlarm callbacks with a bounded spin (`spin=256`) inside the blocking wait branch |

---

## 5. Trilingual Localization & `% <alpha>` Printf Safety Traps

- **Printf Specifier Trap**: Never write `%` followed by whitespace and an ASCII letter (e.g., percentage signs before `to` or `for`) in English locale strings, because printf-format safety scanners flag `% <alpha>` as an invalid format conversion specifier. Always spell out `percent` in English prose.
- **Zero Duplicate Keys & UTF-8 No BOM**: Every delta patch must be validated against the full base `assets/locales/zh_CN.json` for zero key collisions, zero BOM, fullwidth CJK punctuation, and `<= 160` display columns per `<04>` page.
- **Idempotent Post-Merge Patch Tests**: Write Python localization patch tests using idempotent assertions (`if key in base_entries: assert existing_txt == val["zh_CN"]`) so tests pass both before and after dictionary merges.
- **Strict Backport Isolation**: Keep `include/vj_game_adapter.hpp`, `src/decompiled/`, `re_data/`, `assets/locales/`, and Capcom `.dat`/`.eff`/`.bkr` parsers strictly excluded when exporting Layer A/B generic modules to `ngc-winport-template` (see [Template Backport Checklist](TEMPLATE_BACKPORT_CHECKLIST.md)).

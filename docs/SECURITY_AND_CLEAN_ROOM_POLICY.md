# Viewtiful Joe WinPort — Security, Clean-Room IP & Privacy Policy

> **Scope**: Mandatory engineering policy governing the public repository, automated CI gates, portable Windows x64 releases, crash diagnostics, and template backport exports.  
> **Primary Enforcement**: `tools/ngc_audit.py` · `.github/workflows/windows-build-and-release.yml` · [Phase 5 Final Audit Checklist](PHASE5_FINAL_AUDIT_CHECKLIST.md)

## 1. Zero-Copyright Clean-Room Repository Isolation

This repository is strictly a clean-room native Windows x64 static-recompilation runtime, graphics/audio compatibility layer, and localization toolkit. **No copyrighted third-party game binaries, media, or disassembly dumps may ever be committed or packaged.**

### 1.1 Forbidden Asset Extensions
The CI packaging gate (`.github/workflows/windows-build-and-release.yml`) and `tools/ngc_audit.py` reject any staged or tracked file carrying prohibited extensions, including:
- Disc images and executables: `.iso`, `.gcm`, `.ciso`, `.gcz`, `.rvz`, `.dol`, `.rel`, `.elf`
- Game archives, audio banks, textures, and FMVs: `.eff`, `.bkr`, `.sbb`, `.tpl`, `.blk`, `.pcm`, `.h4m`, `.mt2`, `.dat`, `.bin`
- Raw saves and proprietary dumps: `.sav`, `.gci`, BIOS dumps, or verbatim PowerPC disassembly listings

### 1.2 Legal User-Supplied Disc Contract
- End users must supply their own legally owned `GVFJ08` (NTSC-J Revival), `GVFE08` (NTSC-U), or `GVFP08` (PAL) disc image at runtime.
- Clean-room FST planners and symbol tables reference only public structural metadata (relative paths, byte sizes, and verified function entry offsets within `.text` bounds `0x80003100`..`0x801F6760`), never embedded copyrighted payloads.

## 2. Configuration Hygiene & `iso_path == ""` Guarantee

- **`config/game_settings.template.json` Invariant**: The tracked template configuration and every packaged portable ZIP must enforce `"iso_path": ""`. CI explicitly parses the staged template JSON and aborts the release if `iso_path` is non-empty.
- **User Local State Isolation**: Runtime user settings are written exclusively to local `config/game_settings.json`, virtual memory cards to `saves/` (with CRC32 and `.bak` rollback), and diagnostic traces to `logs/`. None of these runtime directories are committed to Git.
- **No Hardcoded Local Drive Paths**: Source files (`src/`, `tests/`, `config/`) must never contain developer machine paths or bare Windows drive-letter literals. Synthetic negative-test path literals in unit tests must carry an explicit line-end audit annotation (`// ngc-audit: allow-drive-path` in C++ or `# ngc-audit: allow-drive-path` in Python).

## 3. Static-Only Launcher Security & DEC-004 Compliance

- **Zero Motion & Zero Hidden Timers (`DEC-004`)**: All launcher panels, painters, and configuration UI code under `src/launcher/` must remain strictly static and event-driven. Periodic Win32 timer or animation APIs are prohibited and enforced by `tools/ngc_audit.py --check-launcher-static`.
- **Minimal PE Import Surface**: Release executables (`vj_port.exe`, `ngc_template_smoke.exe`) undergo PE import inspection prior to release to confirm no unintended network sockets, telemetry SDKs, shell-execution backdoors, or unsigned third-party DLL dependencies are pulled into the portable bundle.
- **Safe C++20 API Discipline**: Legacy unbounded C string/file APIs are prohibited across the codebase (`/std:c++20 /utf-8 /W4`), replaced by bounds-checked C++20 equivalents (`std::from_chars`, `std::strtoul`, `std::snprintf`, `std::ifstream`).

## 4. PII Crash-Dump & Diagnostic Log Scrubbing

Crash dumps, minidump summaries, and diagnostic JSON logs written to `logs/` are sanitized before persistence (`test_crash_minidump_sanitizer.exe` / `test_crash_dump_handler.exe`):
1. **Path Redaction**: Host usernames, Windows profile directories, and absolute local ISO paths are stripped and replaced with canonical tokens (e.g., `<USER_HOME>`, `<ISO_PATH>`).
2. **Environment Scrubbing**: Process environment variables, machine hostnames, and network adapter identifiers are never serialized into crash reports.
3. **Offline-First Posture**: The runtime and launcher perform zero outbound HTTP/telemetry transmissions; users share sanitized crash logs manually only if they choose to file an issue.

## 5. Template Backport Isolation

Before exporting generic NGC framework improvements via `tools/vj_template_backport_exporter.py --dry-run --rename-namespace ngc`, the exporter verifies **zero leaked `GVFJ08` anchors**, game-specific strings, or localization keys cross into the reusable template layer.

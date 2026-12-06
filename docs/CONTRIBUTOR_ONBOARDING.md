# Viewtiful Joe: Revival (`GVFJ08`) WinPort — Open-Source Contributor Onboarding

> **Companion References**: [Developer Architecture Guide](DEVELOPER_GUIDE.md) · [开发者深度架构指南](DEVELOPER_GUIDE.zh-CN.md) · [Phase 5 Final Audit Checklist](PHASE5_FINAL_AUDIT_CHECKLIST.md) · [Build Troubleshooting](BUILD_TROUBLESHOOTING.md)

Welcome to the *Viewtiful Joe: Revival* (`GVFJ08`) native Windows x64 C++20 static recompilation frontend. Every pull request is gated by automated zero-copyright hygiene, MSVC `/W4` zero-warning builds, and cross-manifest build synchronization.

## 1. Clean-Room & Zero-Copyright PR Rules (`DEC-002`)

Before committing or opening a pull request, verify every file against our hard compliance rules:

1. **Zero Proprietary Assets**: Never commit or attach `.iso`, `.gcm`, `.dol`, `.rel`, `.eff`, `.bkr`, `.sbb`, `.tpl`, `.blk`, `.pcm`, `.h4m`, `.mt2`, `.dat`, BIOS images, or disassembly dumps. Users mount their own legally dumped disc image at runtime.
2. **Clean Settings Template**: Keep `iso_path` strictly equal to `""` inside `config/game_settings.template.json`. Never commit personal local filesystem paths.
3. **Entry-Point-Only HLE Dispatch (`DEC-010`)**: Never invent `0x80xxxxxx` virtual addresses. Every HLE `case 0x80xxxxxx:` dispatch must match a verified symbol entry in `re_data/vj_text_symbols.json`, and `GXInit()` must never be stubbed out.
4. **DEC-004 Static Launcher Rule**: Any code under `src/launcher/` or launcher theme JSON must remain strictly static (`motion_enabled: false`) with zero calls to `SetTimer`, `KillTimer`, `WM_TIMER`, `AnimateWindow`, `AlphaBlend`, or `timeSetEvent`.
5. **Localization & Documentation Hygiene**: Keep all JSON files UTF-8 without BOM, preserve symmetric `zh_CN` / `en_US` / `ja_JP` keys, avoid accidental `% <letter>` printf collisions in English prose (write `percent`), keep `<04>` pages within `160` display columns, and ensure all Markdown relative links resolve to existing repository files with zero placeholder markers.

## 2. MSVC `/std:c++20 /utf-8 /W4 /bigobj` Pitfall Checklist

All C++20 code must compile with **zero warnings and zero errors** under MSVC x64 (`/W4`) and GCC/Clang:

| Pitfall / Warning | Mandatory Clean-Room Replacement |
| :--- | :--- |
| `C4996` unsafe C stdio (`sscanf`, `strcpy`, `sprintf`, `fopen`) | Use `std::from_chars`, `std::strtoul`, `std::snprintf`, and `std::ifstream` / `std::ofstream` |
| Win32 macro collisions (`min`, `max`, `near`, `far`, `interface`, `exception_code`) | Define `NOMINMAX` + `WIN32_LEAN_AND_MEAN`, wrap `(std::min)` / `(std::max)`, and never name members `exception_code` |
| `C2011` struct/enum redefinition across included headers | Inspect included dependency headers first and give new structs distinct module-prefixed names |
| `C4324` structure padded due to `alignas(64)` | Wrap `alignas(64)` structs with `#ifdef _MSC_VER` `#pragma warning(push)` / `disable:4324` / `pop` `#endif` |
| Windows file-lock failure on `std::filesystem::remove()` | Always call `.close()` (or end scope) on `std::ifstream` / `std::ofstream` before removing temporary files |
| HLSL reserved keyword errors (`pass`, `in`, `out`, `sample`) | Never name HLSL shader variables or parameters `pass`, `in`, `out`, or `sample` |
| Drive-letter audit false positives in negative unit tests | Append `// ngc-audit: allow-drive-path` (C++) or `# ngc-audit: allow-drive-path` (Python) on that exact test line |

## 3. Keeping CMake, Direct `cl.exe` Batch Scripts & GitHub CI Synchronized

When adding a new `.cpp` module under `src/` or a new C++ unit test under `tests/vj/test_*.cpp`, all three build manifests must stay aligned:

1. `tests/vj/CMakeLists.txt`
2. `scripts/vj_build_windows.bat`
3. `.github/workflows/windows-build-and-release.yml`

Use the automated manifest synchronizer ([vj_sync_build_manifests.py](../tools/vj_sync_build_manifests.py)) instead of hand-editing three files:

```bash
# Audit drift (returns exit code 0 when aligned, 1 on drift)
python tools/vj_sync_build_manifests.py --repo . --check

# Apply idempotent synchronization across CMakeLists.txt, .bat, and CI YAML
python tools/vj_sync_build_manifests.py --repo . --apply
```

## 4. Mandatory Pre-PR Local Verification Sequence

Run these four checks from the repository root before pushing:

```bash
python tools/ngc_audit.py . --check-todos --check-launcher-static
python tools/vj_sync_build_manifests.py --repo . --check
python tools/ci_local_verify.py --check-sync
python -m unittest discover -s tests/vj -p "test_*.py" -v
```

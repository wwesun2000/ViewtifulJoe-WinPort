# Viewtiful Joe: Revival (`GVFJ08`) WinPort — Build & CI Troubleshooting Guide

> **Companion References**: [Contributor Onboarding](CONTRIBUTOR_ONBOARDING.md) · [Developer Architecture Guide](DEVELOPER_GUIDE.md) · [Phase 5 Final Audit Checklist](PHASE5_FINAL_AUDIT_CHECKLIST.md)

This guide covers the most common local Windows build, GPU backend selection, file-locking, and CI verification issues and their verified resolutions.

## 1. Visual Studio Build Tools & MSVC Environment Setup

### Symptom: `cl.exe` not found or CMake cannot detect the MSVC x64 toolchain
- **Cause**: Running CMake or `scripts/vj_build_windows.bat` from a plain terminal without initializing the Visual Studio x64 developer environment.
- **Resolution**:
  1. Install **Visual Studio 2022 Community** or **Visual Studio 2022 Build Tools** with the **Desktop development with C++** workload and Windows 10/11 SDK.
  2. Launch **x64 Native Tools Command Prompt for VS 2022** (or invoke `vcvars64.bat` before running `cmake` / `scripts/vj_build_windows.bat`).
  3. Confirm `cl` prints `for x64` (not `for x86`) and pass `/std:c++20 /utf-8 /W4 /bigobj`.

### Symptom: `fatal error C1128: number of sections exceeded object file format limit`
- **Cause**: Large translation units compiled without `/bigobj`.
- **Resolution**: Ensure `/bigobj` is enabled in CMake (`target_compile_options`) and `scripts/vj_build_windows.bat`.

## 2. Vulkan SDK vs. Direct3D 11 Backend Fallback

### Symptom: Vulkan headers (`vulkan/vulkan.h`) missing during local configure
- **Cause**: `VULKAN_SDK` is not installed or not exported in the shell environment.
- **Resolution**:
  - Install the LunarG **Vulkan SDK 1.3+** for Windows and reopen your developer shell so `VULKAN_SDK` is populated.
  - Note that precompiled SPIR-V bytecode lives in `include/ngc_vulkan_shaders.hpp` and can be verified offline without the Vulkan SDK via `python tools/vj_shader_offline_compiler.py`.

### Symptom: Older GPU or headless runner lacks Vulkan 1.3 ICD support at runtime
- **Cause**: Driver does not expose Vulkan 1.3 or runs on software-only CI runners.
- **Resolution**:
  - Switch cleanly to the pixel-parity **Direct3D 11** backend via CLI (`vj_port.exe --backend d3d11`) or the static launcher (`btn_backend_d3d11`).
  - For headless CI smoke tests, run `vj_port.exe --smoke-test --headless`.

## 3. Windows File-Locking & Temporary Test File Cleanup

### Symptom: `std::filesystem::remove()` fails with `ERROR_SHARING_VIOLATION` (Win32 error 32)
- **Cause**: Unlike POSIX systems, Windows refuses to delete or rename an open file while a `std::ifstream` or `std::ofstream` handle is still alive in the current scope.
- **Resolution**:
  1. Explicitly call `ofs.close();` / `ifs.close();` (or wrap file I/O in an inner `{ ... }` block) before calling `std::filesystem::remove(path, ec)` or `std::filesystem::rename()`.
  2. For atomic save/config writes, flush and close the `.tmp` file completely before renaming it over the target file.

## 4. CI Smoke & Compliance Gate Diagnosis

### Symptom: `tools/ngc_audit.py` fails on a hardcoded drive path or forbidden extension
- **Diagnosis**: Run `python tools/ngc_audit.py . --check-todos --check-launcher-static` ([ngc_audit.py](../tools/ngc_audit.py)) and inspect the reported file and line number.
- **Resolution**:
  - Remove any accidental `.iso`, `.dol`, `.bin`, or `.sav` files from tracked paths or staging directories.
  - If a unit test intentionally contains a synthetic Windows drive-letter string to verify rejection logic, append `// ngc-audit: allow-drive-path` (C++) or `# ngc-audit: allow-drive-path` (Python) on that exact line.

### Symptom: `tools/ci_local_verify.py --check-sync` reports manifest target drift
- **Diagnosis**: A new C++ unit test was added to `tests/vj/` without updating all three build manifests (`tests/vj/CMakeLists.txt`, `scripts/vj_build_windows.bat`, `.github/workflows/windows-build-and-release.yml`).
- **Resolution**: Run `python tools/vj_sync_build_manifests.py --repo . --apply` and re-run `python tools/ci_local_verify.py --check-sync` ([ci_local_verify.py](../tools/ci_local_verify.py)) to confirm `"aligned": true`.

### Symptom: `tools/validate_locales.py` or `tools/vj_locale_glossary_lint.py` fails after editing translations
- **Diagnosis**: Common causes include a UTF-8 BOM, asymmetric keys across `zh_CN` / `en_US` / `ja_JP`, `<04>` page overflow (`> 160` display columns), half-width punctuation next to CJK characters, or English prose containing `% <letter>` (such as `% f`) that mimics a printf specifier.
- **Resolution**: Save all locale JSON files as UTF-8 without BOM, replace `% <letter>` prose with `percent`, split long dialogues with `<04>`, and re-run `python -m unittest discover -s tests/vj -p "test_*.py" -v`.

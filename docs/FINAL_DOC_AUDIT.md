# Final Documentation & Release Checklist Audit (`docs/FINAL_DOC_AUDIT.md`)

> **Scope**: Cross-audit of `README.md`, `README.zh-CN.md`, `docs/ARCHITECTURE.md`, `docs/USER_GUIDE.md`, `docs/USER_GUIDE.zh-CN.md`, `docs/SHOWCASE_SCRIPT.md`, and `media/showcase/MANIFEST.md` against the verified Wave 4 codebase & CI configuration.

---

## 1. Metric Reconciliation Table (Before vs. After Final Sync)

| Metric / Contract | Previous Docs Value | Verified Wave 4 Truth | Sync Status |
| :--- | :--- | :--- | :---: |
| **Core C++20 Unit Test Targets** | `17` (stale count in README/ARCHITECTURE) | **`19`** core targets aligned across `tests/vj/CMakeLists.txt`, `scripts/vj_build_windows.bat`, and `.github/workflows/windows-build-and-release.yml` (+ 3 smoke binaries & 2 optional upcoming probes) | Synced |
| **Embedded `--mcp-stdio` Tools** | `15` | **`16`** (`15` existing + read-only `runtime_diag` in `src/mcp/vj_mcp_server.*`) | Synced |
| **Trilingual Locale Entries** | `173` | **`269`** base symmetric entries (`zh_CN` / `en_US` / `ja_JP`), **`365`** merged with `assets/locales/vj_locales_stage4_7_patch.json` | Synced |
| **Static Audit CLI Flags** | `--check-todos` only | `--check-todos` + **`--check-launcher-static`** (DEC-004 zero-motion gate) + Phase 4 anchor verification | Synced |
| **Local CI Mirror CLI Flags** | `--repo`, `--build-dir` | Added **`--check-sync`** / **`--sync-only`** three-way manifest alignment check | Synced |
| **MCP Regression CLI Flags** | `--port-exe`, `--iso`, `--out-dir` | Added **`--stage1-vfx`**, **`--backend vulkan\|d3d11`**, **`--aspect 4:3\|16:9\|21:9`** | Synced |
| **Static Launcher Capabilities** | Fixed `960x600` StretchBlt | Native `GetDpiForWindow` / `WM_DPICHANGED` 1:1 physical-pixel rendering, `Tab`/Arrow/`Home`/`End` focus nav, pure-static `WM_MOUSEWHEEL` pagination | Synced |
| **Showcase Capture Tooling** | Manual screenshots | Added zero-dependency `tools/vj_showcase_capture.py` (pure-Python `zlib`+`struct` BMP→PNG & comparison composer) + `tests/vj/test_showcase_capture.py` | Synced |

---

## 2. Compliance & Hygiene Audit Checklist

| Gate | Requirement | Result |
| :--- | :--- | :---: |
| **Zero-Copyright Assets (`DEC-002`)** | No `.iso`/`.gcm`/`.dol`/`.eff`/`.bkr`/`.sbb`/`.tpl`/`.h4m`/`.dat`/BIOS/disassembly tracked or referenced as downloadable | **PASS** |
| **Zero Hardcoded Local Drive Paths** | Zero literal Windows drive paths in docs, `src/`, `tests/`, `config/` | **PASS** |
| **Zero Unfinished Markers** | Zero unfinished placeholder markers across audited documentation | **PASS** |
| **Zero Unverified `0x80xxxxxx` Addresses** | Only verified GVFJ08 Rev 0 `.text` bounds (`0x80003100..0x801F6760`) and `0x80000000` MEM1 base referenced | **PASS** |
| **Bilingual Parity (`EN` ↔ `zh-CN`)** | `README.md` ↔ `README.zh-CN.md` and `USER_GUIDE.md` ↔ `USER_GUIDE.zh-CN.md` match section-for-section and metric-for-metric | **PASS** |

---

## 3. Notes on Showcase Script & Manifest Alignment

- `docs/SHOWCASE_SCRIPT.md` and `media/showcase/MANIFEST.md` reflect the original Milestone 1–4 captured visual assets (`173`-entry milestone narration and `15`-tool / `17`-target baseline voiceover). Before recording the final Milestone 5 showcase video (`SC-M5-01`), optionally update voiceover lines in Segments 4–6 of `docs/SHOWCASE_SCRIPT.md` to cite `365` merged trilingual entries, `16` MCP tools, and `19` core C++20 verification targets, and run `tools/vj_showcase_capture.py --update-manifest` after capturing fresh Stage 1 VFX frames.

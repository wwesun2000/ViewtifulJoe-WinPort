# Multi-Region Compatibility Matrix (`GVFJ08` / `GVFE08` / `GVFP08`)

> **Source of Truth**: `src/runtime/vj_region_compat.hpp`  
> **Compliance**: Zero copyrighted disc data bundled. All region detection runs locally on the user's legally dumped uncompressed `.iso` / `.gcm` (GameCube DVD magic `0xC2339F3D` at offset `0x1C`).

## 1. Disc Fingerprint & Runtime Feature Parity Matrix

| Attribute / Feature | `GVFJ08` Rev 0 (NTSC-J *Revival*) | `GVFE08` Rev 0 / Rev 1 (NTSC-U) | `GVFP08` (PAL50) | `GVFP08` (PAL60) | Alternate / Unknown Disc |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **BI2 Region Code** | `0` (NTSC-J) | `1` (NTSC-U) | `2` (PAL) | `2` (PAL) | Auto-probed from BI2 |
| **Video Standard** | `Ntsc60` (`VI_NTSC`, `0`) | `Ntsc60` (`VI_NTSC`, `0`) | `Pal50` (`VI_PAL`, `1`) | `Pal60` (`VI_EURGB60`, `5`) | Derived from BI2 |
| **Target Refresh Rate** | `59.94 Hz` (`60 / 1.001`) | `59.94 Hz` (`60 / 1.001`) | `50.00 Hz` | `59.94 Hz` (`60 / 1.001`) | Matched to standard |
| **VI Frame Duration** | `16,683 us` | `16,683 us` | `20,000 us` | `16,683 us` | Matched to standard |
| **VI Lines / Active XFB** | `525` lines / `480` px | `525` lines / `480` px | `625` lines / `528` px | `525` lines / `480` px | Matched to standard |
| **AX Subframes per VI** | `~3.337` (5ms @ 32 kHz) | `~3.337` (5ms @ 32 kHz) | `4.000` (640 samples) | `~3.337` (5ms @ 32 kHz) | Matched to standard |
| **Sweet Mode Support** | **Supported** | Not present | Not present | Not present | Disabled |
| **`.text` Span Integrity** | Verified (`0x1F3660` bytes) | Safe fallback | Safe fallback | Safe fallback | Safe fallback |
| **Anchor Binding Strategy** | `VerifiedStaticAndSignature` | `SdkSignatureAndGenericProjection` | `SdkSignatureAndGenericProjection` | `SdkSignatureAndGenericProjection` | `SdkSignatureAndGenericProjection` |
| **Static `.text` Hooks** | Enabled (after span check) | **Disabled (Safe Mode)** | **Disabled (Safe Mode)** | **Disabled (Safe Mode)** | **Disabled (Safe Mode)** |
| **SDK Signature Matching** | Enabled | Enabled | Enabled | Enabled | Enabled |
| **3D Widescreen (`16:9`/`21:9`)** | Full (`MTX44` + camera clamp) | Full (generic projection override) | Full (generic projection override) | Full (generic projection override) | Generic projection override |
| **4:3 FMV Pillarbox Mask** | Preserved (`preserve_fmv_43_pillarbox`) | Preserved | Preserved | Preserved | Preserved |
| **Default Locale** | `ja_JP` (switchable to `zh_CN`/`en_US`) | `en_US` (switchable to `zh_CN`/`ja_JP`) | `en_US` (switchable to `zh_CN`/`ja_JP`) | `en_US` (switchable to `zh_CN`/`ja_JP`) | `en_US` |

## 2. Safe Degradation Policy

To uphold the **NGC Zero Non-Entry Hook Rule** and prevent memory corruption on unverified revisions:
1. Static verified anchors are activated **only** when `game_id == "GVFJ08"`, `revision == 0`, `bi2_region == 0`, and `.text` span matches `kGvfj08Rev0ExpectedTextSpan` (`0x1F3660` bytes).
2. All other editions (`GVFE08`, `GVFP08`, or unknown revisions) automatically set `allow_static_text_hooks = false` and rely exclusively on Dolphin SDK signature matching plus generic GX projection overrides.
3. For `GVFP08` (PAL), `prefer_pal60 = true` defaults to `PAL60` (`59.94 Hz`, `480` XFB) for smooth 60 Hz pacing on modern PC monitors while preserving full `PAL50` (`50.00 Hz`, `528` XFB, exact `4.0` AX audio subframes per VI) support when requested.

## 3. Graphics Backend & Platform Parity

| Subsystem | Vulkan 1.3 Backend | Direct3D 11 Backend | Headless CI (`--headless`) |
| :--- | :---: | :---: | :---: |
| **3D True Widescreen (`4:3` / `16:9` / `21:9`)** | Supported | Supported | Supported |
| **MSAA (4x) & FXAA Post-Process** | Supported | Supported | Software / Mock verified |
| **Non-Invasive HD Comic L10n Overlay** | Supported | Supported | Batch verified |
| **64-Voice Dolphin AX Audio + VFX Pitch** | Supported | Supported | Deterministic subframe verified |
| **Embedded `--mcp-stdio` Self-Debug** | Supported | Supported | Primary CI driver |

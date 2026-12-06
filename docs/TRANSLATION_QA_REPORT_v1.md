# Viewtiful Joe WinPort (`GVFJ08`) — Translation Quality Assurance Report (v1.0)

> **Scope**: Trilingual localization QA covering base dictionaries (`assets/locales/*.json`), Wave 1–3 delta patches (`assets/locales/patches/vj_patch_w3_*.json`), and comic SFX overlays (`assets/l10n/vj_comic_sfx_overlays.json`).  
> **Automated Gate**: `python tools/vj_locale_glossary_lint.py`

## 1. `<04>` Pagination & 160-Column Width Verification

- **GameCube Control Tag**: All multi-page dialogue and system prompts use `<04>` as the canonical page delimiter (`page_tag: "04"`).
- **Double-Byte Safe Slicing**: Raw Shift-JIS byte streams are split by `VjL10nPipeline::slice_raw_shift_jis_pages()` without splitting inside 2-byte lead/trail sequences.
- **Display Column Budget**: Every `<04>` segment across `zh_CN`, `en_US`, and `ja_JP` is measured with CJK/fullwidth = `2` columns and ASCII = `1` column, strictly capped at **<= 160 display columns** to prevent clipping inside the 4:3/16:9 safe box.

## 2. CJK Kinsoku (禁则处理) & Punctuation Hygiene

- **Fullwidth CJK Punctuation**: Half-width ASCII punctuation (`,`, `?`, `!`, `;`, `:`) immediately adjacent to CJK characters is rejected by `HALFWIDTH_CJK_PUNCT` in `vj_locale_glossary_lint.py`.
- **Whitelisted Arcade/Ratio Tokens**: Only canonical arcade callouts (`VIEWTIFUL!`, `AWESOME!`, `COOL!`, `AMAZING!`, `GOOD!`, `K.O.!`), aspect ratios (`4:3`, `16:9`, `21:9`), and `<04>` tags may carry ASCII punctuation near CJK text.
- **Line-Break Rules (`wrap_text_kinsoku`)**:
  - `cp_no_line_start`: `，。！？、；：）》」』】` never start a wrapped line.
  - `cp_no_line_end`: `（《「『【` never dangle at the end of a wrapped line.
  - ASCII words and identifiers (`VFX`, `Mach Speed`, `Six Majin`) stay intact across line wraps.

## 3. `DEC-022` `StylizedArtSkip` Exclusion Audit

To preserve Capcom's original cel-shaded 3D/bitmap title art and logo typography, `OverlayScope::StylizedArtSkip` is enforced by default across `VjL10nPipeline`, `ComicCalloutLocalizer`, and `VjLiveOverlayCoordinator`:

- **Protected Art Entries**: `VIEWTIFUL JOE`, `CAPCOM`, `CAPCOM LOGO`, `NEW GAME`, `LOAD GAME`, `OPTION`, `OPTIONS`, `VIEW MOVIE`, `PRESS START`, `TITLE_LOGO`, `KIDS`, `ADULT`, `SWEET`, `SWEET MODE`, `V-RATED`, `@-RATED`, `ULTRA V-RATED`.
- **Verification**: Automated unit tests (`test_live_overlay_coordinator.cpp`, `test_wave3_full_coordinators_e2e.cpp`) confirm 0 overlay emissions for all `StylizedArtSkip` titles while maintaining full localization coverage for `StoryDialogue`, `FunctionalMenu`, and `SystemPrompt`.

## 4. `ComicPaletteToken` Color Fidelity Matrix

Every localized string maps to one of five foreground tokens rendered with `OutlineBlack` (`0x101014FF`) comic ink outline and `ShadowDark` (`0x000000D9`) drop shadow:

| `vj::l10n::ComicPaletteToken` | RGBA Hex | `vj::gfx::ComicPaletteToken` Atlas Mapping | Usage Verified |
| :--- | :--- | :--- | :--- |
| `DialogueWhite` | `0xFFFDF8FF` | `SystemWhite` | Story dialogue, credits, neutral labels |
| `HeroRed` | `0xE62117FF` | `DangerCrimson` | Boss intros, critical warnings, finishers |
| `VfxGold` | `0xFFD21EFF` | `MenuGold` | Rainbow-V/V rank, V-Watch highlights, VFX callouts |
| `AlertYellow` | `0xFFE94AFF` | `HeroYellowRed` | Taunts, combo bonuses, guard breaks, prompts |
| `SystemCyan` | `0x4CE8FFFF` | `VfxCyanBlue` | Tactical tips, memory card & audio/display options |

## 5. Wave 3 Patch QA Summary

| Patch File | Entries | Prefix Namespace | Encoding | Lint Status |
| :--- | :--- | :--- | :--- | :--- |
| `assets/locales/patches/vj_patch_w3_menus_options_card.json` | 96 | `W3_MENU_` / `W3_OPT_` / `W3_CARD_` / `W3_SYS_` | UTF-8 (No BOM) | 0 Errors / 0 Warnings |
| `assets/locales/patches/vj_patch_w3_boss_callout_reels.json` | 96 | `W3_BOSS_` | UTF-8 (No BOM) | 0 Errors / 0 Warnings |
| `assets/locales/patches/vj_patch_w3_sweet_mode_secrets.json` | 96 | `W3_SWEET_` / `W3_UNLOCK_` / `W3_CREDITS_` | UTF-8 (No BOM) | 0 Errors / 0 Warnings |
| `assets/l10n/vj_comic_sfx_overlays.json` | 32 | `SFX_` | UTF-8 (No BOM) | 0 Errors / 0 Warnings |

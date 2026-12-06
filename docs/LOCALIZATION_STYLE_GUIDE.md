# Trilingual Comic Localization Style Guide (`zh_CN` / `en_US` / `ja_JP`)

> **Source of Truth**: `src/l10n/vj_l10n.hpp` · `tools/vj_locale_glossary_lint.py`  
> **Scope**: Governs base locale dictionaries (`assets/locales/*.json`), Wave 2 delta patches (`assets/locales/patches/*.json`), and comic callout tables (`src/l10n/vj_comic_callout_localizer.*`).

## 1. File Encoding & Schema Rules

- **Encoding**: Strictly **UTF-8 without BOM** (`0xEF 0xBB 0xBF` is rejected by `vj_locale_glossary_lint.py` with error `UTF8_BOM`).
- **Delta Patch Header**: Every patch file must declare `schema_version: 1`, a unique `patch_id`, `game_id: "GVFJ08"`, and an `entries` object where each key provides `zh_CN`, `en_US`, `ja_JP`, `palette`, `page_tag: "04"`, and `scope`.
- **Zero Duplicate Keys**: New delta patches must never duplicate existing keys from `assets/locales/zh_CN.json` or collide with sibling patch files.

## 2. Canonical Glossary Rules

All entries are statically audited by `tools/vj_locale_glossary_lint.py`. Forbidden variants trigger `GLOSSARY_MISMATCH`:

| Canonical Term | Languages | Forbidden Variants | Notes |
| :--- | :--- | :--- | :--- |
| **`VFX`** | `zh_CN`, `en_US`, `ja_JP` | `vfx`, `Vfx`, `V.F.X.` | Always uppercase |
| **`Viewtiful`** | `zh_CN`, `en_US`, `ja_JP` | `Viewtifull`, `Veautiful`, `Beautifull` | Preserve iconic pun spelling |
| **`Mach Speed`** | `zh_CN`, `en_US` | `mach speed`, `MACH speed`, `Mach speed` | Title Case in prose (`MACH SPEED` allowed in all-caps HUD tags) |
| **`蓝队长`** | `zh_CN` | `蓝船长`, `蓝色队长` | Canonical Chinese name for Captain Blue |
| **`希尔维娅`** | `zh_CN` | `西尔维亚`, `席尔薇娅`, `希尔薇亚` | Canonical Chinese name for Silvia |
| **`Captain Blue`** | `en_US` | `Capt. Blue` | Always spell out full title |
| **`Six Majin`** | `en_US` | `6 Majin` | Always spell out `Six` |

## 3. Comic Palette Tokens (`ComicPaletteToken`)

Every entry must choose one of the five calibrated comic foreground tokens (all rendered with `OutlineBlack` `0x101014FF` comic ink stroke and `ShadowDark` `0x000000D9` drop shadow):

| Token Name | RGBA Hex | Intended Semantic Usage |
| :--- | :--- | :--- |
| **`DialogueWhite`** | `0xFFFDF8FF` | Warm comic-paper white — story dialogue, biographies, standard labels |
| **`HeroRed`** | `0xE62117FF` | Joe's signature crimson — boss names, critical warnings, finishers, counter hits |
| **`VfxGold`** | `0xFFD21EFF` | VFX highlight gold — Rainbow-V/V rank, shop highlights, collectibles, quotes |
| **`AlertYellow`** | `0xFFE94AFF` | Action callout yellow — combo bonuses, guard breaks, trainer toggles, secrets |
| **`SystemCyan`** | `0x4CE8FFFF` | System/HUD cyan — tactical tips, save/memory card prompts, accessibility labels |

## 4. `DEC-022` Overlay Scope & `StylizedArtSkip` Policy

| Scope | Behavior | Typical Keys |
| :--- | :--- | :--- |
| **`StoryDialogue`** | Rendered in bottom/top safe box | `DLG_*`, `STORY_*`, `CUTSCENE_*`, bios, recaps, tactical tips |
| **`FunctionalMenu`** | Rendered with comic ink styling | Shop items, pause/options, combat callouts, launcher labels |
| **`SystemPrompt`** | Rendered in centered prompt box | `SYS_*`, `DISC_*`, `MEMCARD_*`, progressive scan |
| **`StylizedArtSkip`** | **Skipped by default** so original 3D/bitmap art stays intact | `VIEWTIFUL JOE`, `CAPCOM`, `NEW GAME`, `LOAD GAME`, `PRESS START`, `TITLE_LOGO`, difficulty art logos |

## 5. CJK Punctuation, Kinsoku Line-Wrapping & `<04>` Pagination

1. **Fullwidth CJK Punctuation**: In `zh_CN` and `ja_JP`, never place half-width ASCII `,`, `?`, `!`, `;`, `:` directly adjacent to CJK characters (flagged as `HALFWIDTH_CJK_PUNCT`). Whitelisted exceptions are aspect ratios (`4:3`, `16:9`, `21:9`), `<04>` page tags, and arcade callouts (`VIEWTIFUL!`, `AWESOME!`, `COOL!`, `AMAZING!`, `GOOD!`, `K.O.!`).
2. **160-Column `<04>` Page Limit**: Text is split on the GameCube page-break control tag `<04>`. Each page segment is measured with CJK/fullwidth = `2` columns and ASCII = `1` column, and **must not exceed `160` display columns** (`PAGE_OVERFLOW`).
3. **Kinsoku (禁则处理) Wrapping**: `wrap_text_kinsoku()` prevents line-start orphans (`cp_no_line_start`: `，。！？、；：）》」』】`) and dangling opening brackets at line ends (`cp_no_line_end`: `（《「『【`), while keeping ASCII words intact across wraps.
4. **Automated Validation**: Run `python tools/vj_locale_glossary_lint.py` before every commit; CI blocks merges on any `ERROR`-level issue.

# Viewtiful Joe WinPort — Modding, `mod.json` Schema & HD Texture Pack Guide

[简体中文](MODDING_AND_HD_PACKS.zh-CN.md) · [User Guide](USER_GUIDE.md) · [Architecture Guide](ARCHITECTURE.md) · [Localization Style Guide](LOCALIZATION_STYLE_GUIDE.md) · [README](../README.md)

> **Zero-Copyright Distribution Rule**: Community mods, HD texture packs, and localization patches distributed for Viewtiful Joe WinPort must contain **100% original or clean-room fan-created assets**. Never distribute original `.iso`, `.gcm`, `.dol`, `.rel`, `.eff`, `.bkr`, `.sbb`, `.tpl`, `.dat`, `.h4m`, or BIOS binaries. All overrides mount non-invasively at runtime over the user's own legally dumped disc image.

## 1. Directory Layout & Load Order

Place unpacked community mods under `mods/<mod_folder>/mod.json` and HD texture packs under `assets/hd_textures/<pack_folder>/pack.json`:

```text
mods/
  cel_ui_recolor/
    mod.json
    assets/
      ...
assets/
  hd_textures/
    community_cel_4k/
      pack.json
      textures/
        tex1_512x512_a1b2c3d4e5f60718_6.png
  locales/
    patches/
      vj_patch_community_example.json
```

`VjModLoader::scan_mods_directory()` discovers every `mod.json`, filters out disabled entries or mismatched GameIDs, and sorts accepted mods deterministically by **`priority`** (higher priority applies later and overrides lower-priority mods).

## 2. `mod.json` Manifest Schema (`src/runtime/vj_mod_loader.hpp`)

| Field | Type | Required | Description |
| :--- | :--- | :---: | :--- |
| `id` | `string` | Yes | Unique machine-readable mod identifier (e.g., `"cel_ui_recolor"`). |
| `name` | `string` | Yes | Human-readable display title shown in the static launcher. |
| `version` | `string` | No | Semantic version string (defaults to `"1.0.0"`). |
| `author` | `string` | No | Author or team attribution. |
| `supported_game_ids` | `string[]` | Yes | Allowed 6-char GameCube GameIDs: `GVFJ08`, `GVFE08`, `GVFP08`, `GVJJ08`, `GVJE08`, `GVJP08`. |
| `priority` | `int32` | No | Load order weight (default `0`; higher overrides lower). |
| `enabled` | `bool` | No | Set `false` to skip loading without deleting files (default `true`). |
| `assets_subdir` | `string` | No | Relative directory mirrored onto the virtual FST overlay (e.g., `"assets"`). |
| `explicit_overrides` | `object[]` | No | Explicit FST path mappings (`virtual_fst_path`, `relative_file_path`, optional `decompress_lzs`). |
| `rel_patches` | `object[]` | No | Clean-room module patch descriptors (`relative_rel_path`, `expected_module_id`, `load_vaddr`). |

### Example `mod.json`

```json
{
  "id": "vj_community_ui_polish",
  "name": "Community Comic UI Polish",
  "version": "1.2.0",
  "author": "Movieland Fan Team",
  "supported_game_ids": ["GVFJ08", "GVFE08", "GVFP08"],
  "priority": 100,
  "enabled": true,
  "assets_subdir": "assets",
  "explicit_overrides": [
    {
      "virtual_fst_path": "/ui/hud_banner.bin",
      "relative_file_path": "overrides/hud_banner.bin",
      "decompress_lzs": false
    }
  ],
  "rel_patches": []
}
```

### Path-Traversal Security Guard

`VjModLoader::is_safe_relative_path()` strictly rejects:
- Any parent-directory traversal (`..`)
- Leading slashes (`/` or `\`)
- Windows drive prefixes (e.g., drive letters with `:`)
- Embedded NUL bytes (`\0`)

## 3. Dolphin-Compatible HD Texture Packs (`src/gfx/vj_hd_texture_pack.hpp`)

HD replacements are indexed by deterministic 64-bit content fingerprints of the GameCube texture payload (and TLUT palette when applicable) using Dolphin's standard naming convention:

- **Direct-color textures** (`I4`, `I8`, `IA4`, `IA8`, `RGB565`, `RGB5A3`, `RGBA8`, `CMPR`):
  `tex1_<W>x<H>_<tex_hash_16hex>_<gx_fmt_hex>[_mip<N>].(png|dds)`
- **Palette-indexed textures** (`C4`, `C8`, `C14X2` with TLUT):
  `tex1_<W>x<H>_<tex_hash_16hex>_<tlut_hash_16hex>_<gx_fmt_hex>[_mip<N>].(png|dds)`

### Bounded VRAM LRU Cache

`VjHdTextureCache` enforces a configurable memory budget (default `512 MiB`, adjustable `64..4096 MiB` in launcher settings). Oversized textures are rejected cleanly without crashing, and least-recently-used surfaces evict automatically when the budget is full.

### Recommended `pack.json`

```json
{
  "schema_version": 1,
  "pack_id": "vj_community_cel_4k",
  "name": "Viewtiful Joe Community Cel 4K",
  "target_game_ids": ["GVFJ08", "GVFE08", "GVFP08"],
  "sha256": {
    "textures/tex1_512x512_a1b2c3d4e5f60718_6.png": "<64-char-lowercase-sha256>"
  }
}
```

## 4. Trilingual Localization Fan-Patch Layering

Community translation patches drop directly into `assets/locales/patches/*.json` and must follow `docs/LOCALIZATION_STYLE_GUIDE.md`:
- Strict **UTF-8 without BOM**
- `schema_version: 1`, unique `patch_id`, `game_id: "GVFJ08"`
- Symmetric `zh_CN`, `en_US`, and `ja_JP` strings with `palette`, `page_tag: "04"`, and `scope` (`StoryDialogue`, `FunctionalMenu`, `SystemPrompt`, `StylizedArtSkip`)
- Every `<04>` page segment `<= 160` display columns (CJK = 2 cols, ASCII = 1 col) and fullwidth CJK punctuation
- Fallback resolution order at runtime: **Primary Locale Fan Patches (highest priority first) -> Base Primary Locale -> `en_US` -> `ja_JP` -> Raw Text**

## 5. Pre-Release Compliance Checklist

1. Confirm zero `.iso`, `.gcm`, `.dol`, `.rel`, `.tpl`, `.eff`, `.bkr`, `.dat`, or `.h4m` files exist inside your mod or HD pack folder.
2. Verify all relative paths in `mod.json` and `pack.json` contain zero `..` segments or local drive letters.
3. Run the repository validators before publishing:
   - `python tools/vj_locale_glossary_lint.py` (for localization patches)
   - `python tools/ngc_audit.py --check-todos --check-launcher-static` (for repository hygiene)

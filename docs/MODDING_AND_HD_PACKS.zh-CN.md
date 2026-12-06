# 《红侠乔》WinPort — Mod 扩展、`mod.json` 规范与高清纹理包制作指南

[English](MODDING_AND_HD_PACKS.md) · [用户手册](USER_GUIDE.zh-CN.md) · [架构设计](ARCHITECTURE.md) · [本地化风格规范](LOCALIZATION_STYLE_GUIDE.md) · [README](../README.md)

> **零版权分发红线**：面向《红侠乔》WinPort 分发的任何社区 Mod、高清纹理包与三语汉化补丁均须为 **100% 原创或净室制作内容**。严禁打包或分发任何原版 `.iso`、`.gcm`、`.dol`、`.rel`、`.eff`、`.bkr`、`.sbb`、`.tpl`、`.dat`、`.h4m` 或 BIOS 文件。所有扩展包均在运行时以非侵入方式挂载至玩家合法自备镜像之上。

## 1. 目录结构与加载优先级

社区 Mod 放置于 `mods/<mod名称>/mod.json`，高清纹理包放置于 `assets/hd_textures/<包名称>/pack.json`：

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

`VjModLoader::scan_mods_directory()` 会自动扫描所有 `mod.json`，过滤已禁用或区域编号不匹配的扩展包，并按 **`priority` 优先级** 确定性排序（数值越高越晚应用，覆盖低优先级 Mod）。

## 2. `mod.json` 清单字段规范（`src/runtime/vj_mod_loader.hpp`）

| 字段 | 类型 | 必填 | 说明 |
| :--- | :--- | :---: | :--- |
| `id` | `string` | 是 | 全局唯一 Mod 标识（如 `"cel_ui_recolor"`）。 |
| `name` | `string` | 是 | 静态启动器界面显示的 Mod 名称。 |
| `version` | `string` | 否 | 语义化版本号（默认 `"1.0.0"`）。 |
| `author` | `string` | 否 | 作者或汉化/制作组署名。 |
| `supported_game_ids` | `string[]` | 是 | 支持的 6 位 NGC 游戏编号：`GVFJ08`、`GVFE08`、`GVFP08`、`GVJJ08`、`GVJE08`、`GVJP08`。 |
| `priority` | `int32` | 否 | 覆盖优先级权重（默认 `0`，数值越高优先级越高）。 |
| `enabled` | `bool` | 否 | 设为 `false` 可在不删除目录的情况下禁用（默认 `true`）。 |
| `assets_subdir` | `string` | 否 | 整体映射到虚拟 FST 叠层的相对子目录（如 `"assets"`）。 |
| `explicit_overrides` | `object[]` | 否 | 精确单文件覆写列表（含 `virtual_fst_path`、`relative_file_path`、可选 `decompress_lzs`）。 |
| `rel_patches` | `object[]` | 否 | 净室 `.rel` 模块补丁描述（含 `relative_rel_path`、`expected_module_id`、`load_vaddr`）。 |

### 路径穿越安全防御

`VjModLoader::is_safe_relative_path()` 严格拦截以下危险路径：
- 包含 `..` 的上级目录穿越
- 以 `/` 或 `\` 开头的绝对根路径
- 包含 Windows 盘符前缀的本地绝对路径
- 包含空字节（`\0`）的异常字符串

## 3. Dolphin 规范高清纹理包（`src/gfx/vj_hd_texture_pack.hpp`）

高清替换纹理按 GameCube 原始纹理数据（及索引色 TLUT 调色板）的 64 位内容指纹进行匹配，完全兼容 Dolphin 命名规范：

- **直色纹理**（`I4`/`I8`/`IA4`/`IA8`/`RGB565`/`RGB5A3`/`RGBA8`/`CMPR`）：
  `tex1_<宽>x<高>_<16位十六进制纹理哈希>_<GX格式十六进制>[_mip<层级>].(png|dds)`
- **调色板索引纹理**（`C4`/`C8`/`C14X2`）：
  `tex1_<宽>x<高>_<16位纹理哈希>_<16位TLUT哈希>_<GX格式十六进制>[_mip<层级>].(png|dds)`

### 显存 LRU 有界缓存

`VjHdTextureCache` 强制执行显存预算上限（默认 `512 MiB`，可在启动器中调整 `64..4096 MiB`）。超出预算时自动按 LRU 策略淘汰最久未用纹理，防止显存溢出。

## 4. 三语本地化社区补丁叠加规则

社区汉化或三语润色补丁放置于 `assets/locales/patches/*.json`，须遵循 `docs/LOCALIZATION_STYLE_GUIDE.md`：
- 严格 **UTF-8 无 BOM** 编码
- 声明 `schema_version: 1`、唯一 `patch_id` 与 `game_id: "GVFJ08"`
- 每条词条严格对称提供 `zh_CN`、`en_US`、`ja_JP` 文本，以及 `palette`、`page_tag: "04"`、`scope`
- 每个 `<04>` 分页段落 `<= 160` 显示列（全角/CJK 计 2 列，ASCII 计 1 列），中文与日文须使用全角标点并遵循标准译名（`红侠乔`、`希尔维娅`、`蓝队长`、`VFX`、`Six Majin`）
- 运行时回退链：**当前语言高优先级补丁 -> 当前语言基准词库 -> `en_US` -> `ja_JP` -> 原始文本**

## 5. 发布前合规自检清单

1. 确认扩展包内无任何 `.iso`/`.gcm`/`.dol`/`.rel`/`.tpl`/`.eff`/`.bkr`/`.dat`/`.h4m` 受版权保护文件。
2. 确认 `mod.json` 与 `pack.json` 中无任何 `..` 路径穿越或本机绝对盘符路径。
3. 运行仓库自带校验脚本：
   - `python tools/vj_locale_glossary_lint.py`（三语词库与标点校验）
   - `python tools/ngc_audit.py --check-todos --check-launcher-static`（仓库合规与零动效审计）

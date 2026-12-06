# Viewtiful Joe WinPort (`GVFJ08`) — Trilingual Glossary Reference (`en_US` / `zh_CN` / `ja_JP`)

> **Authority**: Aligned with `docs/LOCALIZATION_STYLE_GUIDE.md`, `tools/vj_locale_glossary_lint.py`, and `src/l10n/vj_l10n.hpp`.  
> **Scope**: Canonical reference for all base locale dictionaries, Wave 1–3 delta patches, comic SFX overlays, and launcher UI strings.

## 1. Main Characters & Cast

| English (`en_US`) | Simplified Chinese (`zh_CN`) | Japanese (`ja_JP`) | Forbidden Variants / Lint Notes |
| :--- | :--- | :--- | :--- |
| Viewtiful Joe / Joe | 红侠乔 / 乔 | ビューティフル ジョー / ジョー | Never misspell `Viewtiful` (`Viewtifull`, `Veautiful`) |
| Silvia | 希尔维娅 | シルヴィア | Never use `西尔维亚`, `席尔薇娅`, or `希尔薇亚` |
| Captain Blue | 蓝队长 | キャプテン・ブルー | Never abbreviate `Capt. Blue` in `en_US`; never use `蓝船长` or `蓝色队长` in `zh_CN` |
| Alastor | 魔剑阿拉斯托尔 | アラストル | Keep consistent across unlock bios and boss dialogue |
| Six Majin | Six Majin（六魔人） | Six Majin（六魔人） | Never write `6 Majin` in `en_US` |
| Jadow | Jadow | ジャドー | Retain stylized villain organization name |

## 2. Six Majin & Major Bosses

| English (`en_US`) | Simplified Chinese (`zh_CN`) | Japanese (`ja_JP`) | Signature Combat Theme |
| :--- | :--- | :--- | :--- |
| Charles III | 查尔斯三世 | チャールズ3世 | Bat Gentleman / Aerial Dive & Stalactites |
| Hulk Davidson | 浩克·戴维森 | ハルク・デビッドソン | Flaming Rhino / Axe Sweep & Missiles |
| Gran Bruce | 格兰·布鲁斯 | グラン・ブルース | Deep-Sea Shark / Sea Mines & Jaws |
| Another Joe | 另一位乔 | アナザージョー | Shadow Rival / Decoy Clones & Blitz |
| Fire Leo | 烈焰狮子王 | ファイヤーレオ | Magma Beast / Flame Shield & Meteors |
| King Blue | 蓝王 | キング・ブルー | Thunder Sovereign / Homing Lightning |

## 3. VFX Powers & Core Combat Terms

| English (`en_US`) | Simplified Chinese (`zh_CN`) | Japanese (`ja_JP`) | Lint / Formatting Rule |
| :--- | :--- | :--- | :--- |
| VFX | VFX | VFX | Strictly uppercase `VFX` in all three languages |
| Slow | 慢动作 | スロー | Activated via GameCube `L` button (`0x0040`) |
| Mach Speed | Mach Speed / 极速 | マッハスピード | Title Case `Mach Speed` in prose; `MACH SPEED` allowed in all-caps HUD tags |
| Zoom In | 特写 / 特写镜头 | ズームイン | Activated via GameCube `Z` button (`0x0010`) |
| Burnout | 能量过载 | バーンアウト | Triggered when VFX gauge depletes to zero |
| Henshin-a-Go-Go, Baby! | Henshin-a-Go-Go, Baby！ | ヘンシン・ア・ゴー・ゴー、ベイビー！ | Preserve iconic catchphrase with fullwidth `！` in CJK |

## 4. V-Watch Shop Upgrades & Consumables

| English (`en_US`) | Simplified Chinese (`zh_CN`) | Japanese (`ja_JP`) | Category |
| :--- | :--- | :--- | :--- |
| V-Watch Shop | V-Watch 商店 | Vウォッチショップ | Inter-Episode Menu |
| V-Points | V 点数 | Vポイント | Currency |
| Sliding | 滑铲 | スライディング | Ability |
| Air Joe | 空中连击（Air Joe） | エアジョー | Ability |
| Red Hot One Hundred | 炽热百烈拳 | レッドホットワンハンドレッド | Ability |
| Viewtiful Forever | 永恒红侠 | ビューティフルフォーエバー | Ability |
| Ukemi | 受身 | ウケミ | Ability |
| Take 2 | Take 2 | テイク2 | Extra Life / Retry Perk |
| Life Up | 生命上限提升 | ライフアップ | Stat Upgrade |
| VFX Turbo Charger | VFX 涡轮充能器 | VFXターボチャージャー | Stat Upgrade |
| Shocking Pink | 粉红冲击炸弹 | ショッキングピンク | Consumable |
| Voomerang | 回旋镖（Voomerang） | ブーメラン | Consumable |

## 5. Difficulty Tiers & Clear Ranks

| English (`en_US`) | Simplified Chinese (`zh_CN`) | Japanese (`ja_JP`) | Notes |
| :--- | :--- | :--- | :--- |
| Sweet Mode | Sweet Mode（复活版专属） | Sweet Mode | `GVFJ08` Revival exclusive mode (`StylizedArtSkip` on title art) |
| Kids | Kids（休闲） | Kids | Default accessible difficulty |
| Adult | Adult（标准） | Adult | Standard arcade challenge |
| V-Rated | V-Rated（高难） | V-Rated | Unlocked via `g_sys+0x00D4` bit `0x01` |
| Ultra V-Rated | Ultra V-Rated（终极） | Ultra V-Rated | Unlocked via `g_sys+0x00D4` bit `0x02` (no skull warnings) |
| Rainbow-V | Rainbow-V（彩虹 V） | レインボーV | Triple-V clear across Time, Defense, and V-Points |

## 6. Launcher & System UI Terms

| English (`en_US`) | Simplified Chinese (`zh_CN`) | Japanese (`ja_JP`) | Palette Token |
| :--- | :--- | :--- | :--- |
| Pause Menu | 暂停菜单 | ポーズメニュー | `HeroRed` |
| Memory Card Slot A | 记忆卡插槽 A | メモリーカード スロットA | `SystemCyan` |
| Dolby Pro Logic II | Dolby Pro Logic II | ドルビープロロジックII | `VfxGold` |
| Aspect Ratio (`4:3` / `16:9` / `21:9`) | 画幅比例（`4:3` / `16:9` / `21:9`） | アスペクト比（`4:3` / `16:9` / `21:9`） | `VfxGold` |
| Progressive Scan | 逐行扫描 | プログレッシブモード | `SystemCyan` |

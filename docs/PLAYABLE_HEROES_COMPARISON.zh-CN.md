# 《红侠乔：复活版》（`GVFJ08`）— 四大可玩角色机制对比手册（红侠乔、希尔维娅、魔剑阿拉斯托尔、蓝队长）

> **语言**：[English](PLAYABLE_HEROES_COMPARISON.md) · 简体中文  
> **净室参考源码**：[英雄变体头文件](../src/decompiled/vj_decomp_hero_variants.hpp) · [三语术语权威对照表](GLOSSARY_TRILINGUAL_REFERENCE.md)

本手册基于 `vj::decompiled::VjDecompHeroVariants`（`HeroVarId`）净室模型，全面对比全部四名可玩角色的解锁前置条件、专属副 **VFX** 能力、攻防倍率、`GVFJ08` 复活版 **Sweet Mode** 增益效果，以及 **V-Watch 商店** 招式差异。

## 1. 角色解锁条件与专属 VFX 能力总览

角色解锁位通过 `VjDecompHeroVariants::is_hero_unlocked(hero, g_sys_unlock_flags)`（`g_sys+0x00D4`）进行确定性判定：

| 角色（`HeroVarId`） | 三语权威译名（`en_US` / `zh_CN` / `ja_JP`） | 解锁条件（`HeroVarUnlockRequirement`） | 副 VFX 能力（`HeroVarSecondaryVfx`） | 核心特性与战斗定位 |
| :--- | :--- | :--- | :--- | :--- |
| **红侠乔** | Viewtiful Joe / 红侠乔 / ビューティフル ジョー | `DefaultUnlocked`（第 1 章默认可用） | `MachSpeed`（**Mach Speed / 极速**残影连打与点火） | 均衡全能基准角色，完整适配全部 V-Watch 经典招式 |
| **希尔维娅** | Silvia / 希尔维娅 / シルヴィア | `ClearAdult`（通关 `Adult` 难度解锁） | **`Replay`**（`replay_echo_hits = 3`，3 倍重播连击） | 高风险爆发玻璃大炮（常态承受 `2.00x` 受伤倍率） |
| **魔剑阿拉斯托尔** | Alastor / 魔剑阿拉斯托尔 / アラストル | `ClearVRated`（通关 `V-Rated` 难度解锁） | `MachSpeed` | `has_vortex_and_air_dive = true` — 魔剑旋风（Vortex）与空中俯冲斩 |
| **蓝队长** | Captain Blue / 蓝队长 / キャプテン・ブルー | `ClearUltraVRated`（通关 `Ultra V-Rated` 难度解锁） | `MachSpeed` | `has_lightning_boost = true` — 雷电攻击范围强化与空中滞空悬停 |

## 2. 战斗数值倍率与 VFX 经济对比（`HeroVarProfile`）

| 对比属性 | 红侠乔 | 希尔维娅 | 魔剑阿拉斯托尔 | 蓝队长 |
| :--- | :--- | :--- | :--- | :--- |
| **近战输出特性（`melee_damage_mult`）** | `1.00x` 标准基准 | 依赖 `Replay` 三段重播瞬间爆发 | 高频魔剑连段（`Vortex` 多段判定） | 中远距雷电派生与大范围冲击波 |
| **受击伤害倍率（`incoming_damage_mult`）** | `1.00x` 标准 | **`2.00x` 玻璃大炮**（无 Sweet Mode 时双倍扣心） | `1.00x` 标准 | `1.00x` 标准 |
| **攻击距离（`attack_range_mult`）** | `1.00x` 近身拳脚 | 花球近战 + 远程射击派生 | 大范围剑弧 + 俯冲突进 | 雷电范围显著扩展（`has_lightning_boost`） |
| **副 VFX 实战价值** | **极速**可驱动涡轮、剥离烈焰狮子王火焰环并加速跑图 | **`Replay`** 让每次命中触发 `3` 倍回响（`replay_echo_triggered = true`），对硬直 Boss 杀伤惊人 | **极速**衔接 `Vortex` 与俯冲维持全程制空压制 | **极速**配合滞空悬停轻松规避绝大多数地面判定 |
| **推荐玩法定位** | 全章节最稳健的 **彩虹 V** 开荒与速通基准 | 熟练背板后的极限速杀 Boss 路线 | 华丽空战连段与高速清图 | 远距控场与安全无伤高难攻坚 |

## 3. 四大角色专属能力深度解析

### 3.1 红侠乔 — `Mach Speed / 极速`
- 作为关卡机关设计的标准模板角色，完美兼容 **极速**涡轮点火、**慢动作**重压机关与 **特写**聚光灯解谜，并可解锁完整 **V-Watch 商店** 技能树（**滑铲**、**空中连击（Air Joe）**、**炽热百烈拳**、**永恒红侠**、**受身**、**粉红冲击炸弹**、**回旋镖（Voomerang）**）。

### 3.2 希尔维娅 — `Replay`（3 倍重播回响）
- 以 **`Replay`**（`HeroVarSecondaryVfx::Replay`）替代 **极速**。在命中瞬间开启 `secondary_vfx_active` 时，`evaluate_combat_exchange()` 触发 `replay_echo_hits = 3`（`replay_echo_triggered = true`），同步放大单次伤害与华丽 **V 点数** 结算。
- **生存管理**：由于常态承受 `2.00x` 伤害，实战中需优先购入 **受身（Ukemi）** 与 **生命上限提升（Life Up）**，并依靠 **慢动作** 闪避反击维持无伤防御评价。

### 3.3 魔剑阿拉斯托尔 — `Vortex` 旋风与空中俯冲
- 保留 **极速** 并独占魔剑派生（`has_vortex_and_air_dive = true`）。
- `Vortex` 可在敌群中打出持续多段切割，空中俯冲斩则能把二段跳高度直接转化为破防起手技。

### 3.4 蓝队长 — `Lightning` 雷电强化与空中悬停
- 作为通关 `Ultra V-Rated` 的终极奖励角色（`ClearUltraVRated`），拥有 `has_lightning_boost = true` 雷电攻击范围增益与滞空悬停机动性。
- 悬停能力不仅能简化平台跳跃路线，还可让蓝队长稳稳滞留在浩克·戴维森横扫斧与格兰·布鲁斯水下冲刺的地面判定之外。

## 4. `GVFJ08` 复活版 `Sweet Mode` 增益联动（`HeroVarSweetModeState`）

在日版复活版（`GVFJ08`）中启用 `Sweet Mode`（`configure_sweet_mode(true, true, 3)`）后，全部四名角色均会获得统一生存与续航强化：
- **三层护盾吸收**：开局自带 `3` 层护盾充能（`shield_charges_remaining = 3`），受击时直接抵消伤害（`sweet_shield_absorbed = true`）。
- **受击伤害减半**：护盾耗尽后，心格伤害按 `0.50x` 缩放（`heart_damage_scale = 0.50f`），可将希尔维娅的 `2.00x` 玻璃大炮弱点精准中和回 `1.00x` 标准承伤。
- **宽松 VFX 经济**：回充速度提升至 `1.60x`（`vfx_recharge_boost = 1.60f`）且消耗降至 `0.70x`（`vfx_drain_reduction = 0.70f`），大幅降低连续使用 `Replay` 或 **极速** 触发 **能量过载（Burnout）** 的风险。

## 5. V-Watch 商店招式与构筑差异

- **通用核心升级**：四名角色共享 **生命上限提升**、**VFX 涡轮充能器**、**Take 2**、**受身**、**滑铲** 与 **永恒红侠** 的基础成长曲线。
- **角色构筑侧重**：
  - **红侠乔**：完整发挥 **炽热百烈拳**、**回旋镖（Voomerang）** 与 **粉红冲击炸弹** 的全能联动。
  - **希尔维娅**：以花球/枪击派生衔接 `Replay` 爆发，优先拉满 **VFX 涡轮充能器** 与 **生命上限提升**。
  - **魔剑阿拉斯托尔**：将 `Vortex` 与俯冲取消融入 **空中连击（Air Joe）** 与 **炽热百烈拳** 窗口。
  - **蓝队长**：借助雷电范围与悬停取消，在中距离安全触发多目标 **特写** 终结连段。

# 《红侠乔：复活版》（`GVFJ08`）— 彩虹 V 速通与高难挑战机制手册

> **语言**：[English](SPEEDRUNNER_AND_CHALLENGE_GUIDE.md) · 简体中文  
> **净室参考源码**：[六魔人 Boss 攻略与机制指南](BOSS_STRATEGY_AND_MECHANICS_GUIDE.md) · [关卡状态机头文件](../src/decompiled/vj_decomp_stage_fsm.hpp) · [VFX 经济系统头文件](../src/decompiled/vj_decomp_vfx_economy.hpp)

本手册系统梳理 Viewtiful Joe WinPort 净室模拟层中的 **彩虹 V（Rainbow-V）** 评分公式、**VFX** 能量经济与 **能量过载（Burnout）** 惩罚、**慢动作 + 特写（Slow + Zoom In）** 爆发叠伤、闪避反击时机窗口，以及 `GVFJ08` 复活版专属 **Sweet Mode** 与 **Ultra V-Rated** 终极难度的机制对比。

## 1. 彩虹 V（Rainbow-V）关卡结算公式（`StageFsm`）

战役全部 7 个章节（`Episode 1` 至 `Episode 7`，`kTotalEpisodes = 7`）均通过 `evaluate_episode_clear()` 读取 `StageClearMetrics`（`clear_time_seconds`、`damage_taken`、`v_points`、`continues_used`），在三个独立维度上评定 `D`（`0`）至 `V`（`4`）等级，最终汇总为 `Rainbow-V`（`5`）：

| 评分维度 | 净室评估函数 | `V` 评价达成标准 | 速通与高难优化策略 |
| :--- | :--- | :--- | :--- |
| **通关时间（Time）** | `evaluate_time_rank(clear_time_seconds, par_time_seconds)` | 实际通关耗时不超过章节标准时间 `par_time_seconds` | 跑图全程衔接 **Mach Speed / 极速**，跳过非强制杂兵战，Boss 战尽量压缩在 1 至 2 轮硬直内击破 |
| **防御表现（Defense）** | `evaluate_defense_rank(damage_taken, continues_used)` | 全程零受伤（`damage_taken == 0`）且零续关（`continues_used == 0`） | 善用 **慢动作** 闪避反击，严禁打空 VFX 槽触发 **能量过载** 变回人类形态 |
| **华丽点数（V-Points）** | `evaluate_v_points_rank(v_points, par_v_points)` | 通过高倍率连击达到或超过章节目标 `par_v_points` | 聚怪后以 **慢动作 + 特写** 终结技收割，稳定触发 `Viewtiful` 最高结算倍率 |
| **彩虹 V（Rainbow-V）** | `StageClearEvaluation::overall_rank` | **时间、防御、V 点数三项同时获得 `V` 评价** | 解锁最高 `bonus_v_points_awarded` 额外奖励，加速 **V-Watch 商店** 毕业 |

### 章节结构与胶片门检查点
- 每个章节最多包含 `5` 个场景（`kMaxScenesPerEpisode = 5`），状态依次流转：`EpisodeIntro -> ActiveScene -> FilmGateTransition -> BossEncounter -> EpisodeResult -> InterEpisodeShop`。
- 穿过胶片门（`trigger_film_gate()` / `complete_film_gate_transition()`）即完成确定性场景切换；速通路线建议在进门前预留满额 VFX 能量，确保 Boss 房开场即可直接打出第一轮爆发。

## 2. VFX 能量经济、能量过载与华丽倍率（`VjDecompVfxEconomy`）

净室 VFX 经济模型（`VfxEconConfig`）精确控制能量上限（`max_gauge = 100.0`）、叠加消耗惩罚、**能量过载**恢复门槛以及指数级连击倍率结算：

| 核心参数 | 默认数值 | 机制影响 |
| :--- | :--- | :--- |
| **慢动作消耗（`L` 键）** | `14.0` 点/秒 | 核心防御、闪避与弹道反弹手段 |
| **Mach Speed / 极速消耗（`R` 键）** | `12.0` 点/秒 | 持续跑图与高频点火输出的最优选择 |
| **特写消耗（`Z` 键）** | `10.0` 点/秒 | 单开消耗最低，强化近战击飞与回旋踢判定 |
| **多 VFX 叠加惩罚** | `1.25x`（`combo_stack_penalty`） | 同时开启 `2` 种及以上 VFX 时生效（例如 **慢动作 + 特写** 合计消耗 `(14 + 10) * 1.25 = 30.0` 点/秒） |
| **常态回充速率** | `18.0` 点/秒 | 处于变身状态且松开全部 VFX 按键时立即回充 |
| **能量过载（Burnout）惩罚** | `11.0` 点/秒，恢复阈值 `50` 百分比（`0.50`） | 能量归 `0.0` 时强制解除变身（`henshin_active = false`），需回充至 `50.0` 以上方可重新变身 |
| **V-Film 胶片拾取** | `+25.0` 点（`v_film_refill_amount`） | 立刻回复能量；若达到 `50.0` 恢复线则立即解除 **能量过载** |

### 华丽连击阶梯结算（`cash_out_combo`）
- 通过 `register_combo_hit(base_v_points, vfx_enhanced)` 累积的连击段数按 `None -> Good -> Cool -> Awesome -> Viewtiful` 逐级跃升。
- 实战中应先将杂兵打入眩晕并聚拢，再以 **慢动作 + 特写** 一举收割，使全部击杀得分共享 `VfxEconStylishRank::Viewtiful` 最高倍率。

## 3. 慢动作 + 特写叠伤与闪避反击窗口

### 慢动作 + 特写爆发节奏
1. **低耗起手**：在 Boss 起手预警阶段仅开启 **慢动作**（`14.0` 点/秒），精准触发闪避或反弹弹道（查尔斯三世钟乳石、浩克·戴维森火箭弹、格兰·布鲁斯水雷）。
2. **硬直满倍爆发**：待目标进入 `Vulnerable`、`Stunned` 或 `CockpitExposed` 状态后，立刻叠加 **特写**（`Z`）倾泻高倍率伤害；由于叠加消耗高达 `30.0` 点/秒，建议在剩余约 `15.0` 点能量时主动收手回充，严防 **能量过载**。
3. **烈焰狮子王破甲循环**：面对烈焰狮子王的 `5` 层火焰护甲环（`ArmorProtected`），交替使用 **极速** 连打与 **慢动作** 完美闪避逐层剥离护甲，归零进入硬直后再全力倾泻 **慢动作 + 特写**。

### 闪避反击判定要点
- **高低位骷髅预警**：在 `Sweet`、`Kids`、`Adult` 与 `V-Rated` 难度下，敌方攻击会给出高位（下蹲闪避）或低位（跳跃闪避）骷髅提示。按住 **慢动作** 可显著放宽操作窗口且不扣减防御评价。
- **零延迟反击追击**：成功闪避会使敌人进入眩晕眩目状态，立即衔接 **特写** 上勾拳或 **炽热百烈拳**，可瞬间扩散冲击波并把周围敌人全部纳入同一条华丽连击链。

## 4. 复活版 `Sweet Mode` 与 `Ultra V-Rated` 难度对比

日版复活版（`GVFJ08`）在标准难度阶梯外额外提供 `Sweet Mode`，高难解锁位记录于 `g_sys+0x00D4`（`kDifficultyFlagVRated = 0x01`、`kDifficultyFlagUltraVRated = 0x02`）：

| 对比维度 | `Sweet`（`GVFJ08` 复活版专属） | `Kids` / `Adult` | `V-Rated`（高难，`0x01`） | `Ultra V-Rated`（终极，`0x02`） |
| :--- | :--- | :--- | :--- | :--- |
| **解锁条件** | `GVFJ08` 默认直接可选 | 默认基础难度 | 通关 `Adult`（`g_sys+0x00D4` 位 `0x01`） | 通关 `V-Rated`（`g_sys+0x00D4` 位 `0x02`） |
| **骷髅攻击预警** | 开启（`skull_hint_shown = true`） | 开启 | 开启（起手预警显著缩短） | **完全关闭（`skull_hint_shown = false`）**，需凭动作前摇与音效预判 |
| **受击伤害倍率** | 减免（`0.50x` 伤害缩放 + 护盾充能） | 标准基准 | 敌方与 Boss 攻击力显著提升 | 极高受击惩罚，单次失误即危及无伤防御评价 |
| **VFX 能量经济** | 回充加速（`1.60x`）且消耗降低（`0.70x`） | 标准 `VfxEconConfig` | 标准消耗，Boss 硬直窗口收窄 | 能量管理容错极低，触发 **能量过载** 极易被秒 |
| **速通与挑战定位** | 新手熟悉路线与机制的最佳练图模式 | 标准 `Adult` 彩虹 V 竞速基准 | 胶片宝箱开始出现骷髅陷阱 | 终极熟练度试炼，要求背板全部 Boss 帧数窗口 |

## 5. 高效速通实战要点

1. **V-Watch 商店优先级**：优先购买 **滑铲（Sliding）** 与 **空中连击（Air Joe）** 优化位移衔接，随后购入 **VFX 涡轮充能器** 与 **炽热百烈拳** 压缩 Boss 击杀轮次。
2. **Boss 轮次压缩**：结合 [BOSS_STRATEGY_AND_MECHANICS_GUIDE.md](BOSS_STRATEGY_AND_MECHANICS_GUIDE.md) 背熟各 Boss 破防触发条件，确保第 6 章六魔人连战（Magnificent Five）全程无伤且不拖入二轮慢速循环。
3. **零过载底线**：除非确认当前连段可直接终结目标，否则将 `20.0` 点 VFX 能量视为强制停手线；战斗中顺手拾取单个 `V-Film`（`+25.0`）即可在不解除变身的前提下无缝续航整段 Boss 爆发期。

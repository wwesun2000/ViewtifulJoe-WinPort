# 《红侠乔伊：重燃》（`GVFJ08`）— Six Majin 首领机制与洁净室仿真参考手册

> **语言切换**：[English](BOSS_STRATEGY_AND_MECHANICS_GUIDE.md) · 简体中文  
> **洁净室源码参考**：[第一幕首领 AI 头文件](../src/decompiled/vj_decomp_boss_ai_act1.hpp) · [第二幕首领 AI 头文件](../src/decompiled/vj_decomp_boss_ai_act2.hpp) · [三语术语总表](GLOSSARY_TRILINGUAL_REFERENCE.md)

本手册系统梳理了《红侠乔伊：重燃》原生 Windows 移植版洁净室仿真层（`vj::decompiled::VjBossAiAct1Model` 与 `vj::decompiled::VjBossAiAct2Model`）中六大首领的战斗阶段、VFX 反击窗口、难度缩放规律与 `Rainbow-V`（彩虹 V）通关评级条件。

## 1. VFX 能力倍率与难度缩放

所有首领仿真状态机均以 `60 Hz` 确定性步进，响应玩家的 VFX 输入（慢动作对应 GameCube `L` 键、`Mach Speed` 极速对应 `R` 键、特写镜头对应 `Z` 键）：

| 机制 / 参数 | 洁净室模型行为 | 实战战术价值 |
| :--- | :--- | :--- |
| **慢动作（`L` 键）** | 减速敌方弹道、钟乳石、导弹与水雷，开启 `counter_strike` 弹反判定窗口 | 第一幕首领与烈焰狮子王突进招式的核心破防起手 |
| **Mach Speed / 极速（`R` 键）** | 提升连击攻速并触发残影火焰多段打击 | 剥离烈焰狮子王的 5 层火焰护环并在首领眩晕时迅速倾泻伤害 |
| **特写镜头（`Z` 键）** | 收窄镜头视场并与慢动作在 `compute_vfx_damage_multiplier()` 中叠加倍率 | 在 `Vulnerable`、`Stunned` 或 `CockpitExposed` 窗口期打出最高爆发 |
| **难度进攻性（`Sweet` ～ `Ultra V-Rated`）** | 由 `BossAct1Difficulty` / `BossAct2Difficulty` 控制 | 高难度缩短起手前摇帧数；`Ultra V-Rated` 隐藏骷髅预警提示（`skull_hint_shown = false`） |

## 2. 第一幕首领战（`VjBossAiAct1Model`）

定义于 [vj_decomp_boss_ai_act1.hpp](../src/decompiled/vj_decomp_boss_ai_act1.hpp)，包含六个确定性阶段（`Idle`、`Telegraph`、`Attack`、`Vulnerable`、`Stunned`、`Defeated`）：

### 2.1 查尔斯三世（第 2 话 — 蝙蝠绅士）
- **招牌招式**：`CharlesBatDive`（空中俯冲突袭）与 `CharlesCeilingHang`（倒挂天花板震落钟乳石）。
- **破防窗口**：在查尔斯三世倒挂并震落钟乳石时开启慢动作（`is_slow_counter_vulnerable`），击飞钟乳石或极限闪避反击俯冲即可将其打入 `Stunned` 眩晕态。
- **输出节奏**：眩晕期间叠加慢动作与特写镜头连续重击，可单轮削减整条血槽。

### 2.2 浩克·戴维森（第 3 话 — 烈焰犀牛）
- **招牌招式**：`HulkAxeSweep`（巨斧横扫）、`HulkWallCharge`（撞墙冲锋）与 `HulkRocketBarrage`（火箭齐射）。
- **破防窗口**：诱导 `HulkWallCharge` 使其撞击场地边缘陷入眩晕，或在 `HulkRocketBarrage` 发射时开启慢动作将导弹弹反回去（`counter_strike = true`）。
- **输出节奏**：切勿与巨斧横扫硬拼，待导弹反震或撞墙眩晕后立刻开启慢动作加特写连段。

### 2.3 格兰·布鲁斯（第 3 / 4 话 — 深海巨鲨）
- **招牌招式**：`BruceUnderwaterDash`（水下高速突进）与 `BruceSeaMineDrop`（水雷投放）。
- **破防窗口**：在格兰·布鲁斯布设水雷时启动慢动作并将水雷击飞引爆（`counter_strike = true`），即可打断突进并触发眩晕。
- **输出节奏**：突进期间保持空中机动避开撕咬弧线，水雷震晕后立即集中爆发输出。

## 3. 第二幕多阶段首领战（`VjBossAiAct2Model`）

定义于 [vj_decomp_boss_ai_act2.hpp](../src/decompiled/vj_decomp_boss_ai_act2.hpp)，支持分身识别、护环剥离与驾驶舱护盾破除（`Idle`、`Telegraph`、`Attack`、`ArmorProtected`、`CockpitExposed`、`Stunned`、`Defeated`）：

### 3.1 另一位乔（第 4 话 — 暗影宿敌）
- **核心机制**：最多召唤 `4` 个幻影分身槽位（`kBossAct2CloneSlotCount = 4`），其中仅 `real_clone_slot` 为真身，并可触发六连炮锁定（`six_cannon_locked = true`）。
- **应对策略**：通过 `is_real_clone_slot(target_clone_slot)` 锁定真身后出手，避免攻击假身白耗 VFX 能量；利用慢动作规避六连炮并反击真身。

### 3.2 烈焰狮子王（第 5 话 — 熔岩巨兽）
- **核心机制**：周身环绕 `5` 道火焰护环（`kBossAct2FireLeoMaxRings = 5`，处于 `ArmorProtected` 护甲态），并周期性释放熔岩爆发（`magma_burst_active = true`）。
- **应对策略**：火焰护环存在时直接攻击伤害极低；需借助 `Mach Speed` 极速或慢动作极限闪避（`perfect_dodge = true`）逐一剥离 `5` 道护环，待 `flame_rings_remaining == 0` 打入眩晕后再用慢动作加特写收割。

### 3.3 蓝王（第 7 话 — 雷霆霸主）
- **核心机制**：分阶段战斗（`encounter_stage` 由阶段 `1` 切换至阶段 `2`），拥有追踪雷电护盾（`lightning_barrier_up = true`）与可破坏的驾驶舱护罩（`cockpit_shield_hp`）。
- **应对策略**：利用慢动作穿过雷电护盾并集中击碎 `cockpit_shield_hp`，迫使驾驶舱暴露（`CockpitExposed`、`cockpit_vulnerable = true`），在暴露窗口倾泻满额慢动作与特写连招。

## 4. `Rainbow-V`（彩虹 V）通关评级阈值

第 1 至第 7 话的通关评级（`D` / `C` / `B` / `A` / `V` / `Rainbow-V`）围绕三项独立指标综合评定：

| 评定维度 | 达成 `V` 级标准 | 实战优化建议 |
| :--- | :--- | :--- |
| **V 点数（Viewtiful）** | 以慢动作加特写串联多名敌人终结技，拉高连击倍率 | 尽量聚怪后再收尾，避免单杀打断连击倍率 |
| **防御（Defense）** | 全程零受击（低难度允许极少量擦伤） | 善用慢动作极限闪避反击（`perfect_dodge`），避免 VFX 能量过载 |
| **时间（Time）** | 在各话基准通关时限内结束战斗 | 跑图阶段善用 `Mach Speed` 加速，首领战争取一至两轮眩晕收尾 |
| **Rainbow-V（彩虹 V）** | **三项维度全部达成 `V` 级**（V 点数 + 防御 + 时间） | 获取最高额外 V 点数奖励，加速 V-Watch 商店升级 |

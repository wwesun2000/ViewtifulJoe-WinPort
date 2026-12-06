# 《红侠乔》WinPort — 手柄映射、自定义键位与日/美/欧三区差异手册

[English](CONTROLS_AND_REGION_COMPAT.md) · [多区兼容性矩阵](COMPATIBILITY_MATRIX.md) · [用户手册](USER_GUIDE.zh-CN.md) · [README](../README.md)

> **权威代码依据**：`src/runtime/vj_input_mapper.hpp`、`src/launcher/vj_controller_remap_model.hpp` 与 `src/runtime/vj_region_compat.hpp`。

## 1. GameCube 手柄 -> XInput 与键盘按键对照表

所有主机输入均映射为标准的 12 字节 Dolphin `PADStatus` 结构（`GcPadStatus`），原生支持热插拔 XInput 手柄、WinMM 通用手柄回退与全键盘游玩。

| GameCube 按键 | 位掩码 | 游戏内功能 | XInput 默认（`StandardGc`） | 键盘默认（`WASD-JKL`） |
| :--- | :---: | :--- | :--- | :--- |
| **`L`** | `0x0040` | **VFX 慢动作（Slow）** | 左扳机（`LT`） | `Q` / 左 `Shift` |
| **`R`** | `0x0020` | **VFX 极速（Mach Speed）** | 右扳机（`RT`） | `E` / 右 `Shift` |
| **`Z`** | `0x0010` | **VFX 特写（Zoom In）** | 右肩键（`RB`） | `O` / `U` |
| **`A`** | `0x0100` | 跳跃 / 二段跳 / 确认 | `A` | `Space` / `K` |
| **`B`** | `0x0200` | 闪避 / 粉红炸弹 / 取消 | `B` | `L` |
| **`X`** | `0x0400` | 踢击（含空中连击 Air Joe） | `X` | `I` |
| **`Y`** | `0x0800` | 拳击（含炽热百烈拳） | `Y` | `J` |
| **`START`** | `0x1000` | 暂停菜单 / 跳过过场 | `Start`（可选 `Guide`） | `Enter` |
| **主摇杆** | 模拟量 | 移动 / 上下高低位闪避 | 左摇杆 | `W` / `A` / `S` / `D` |
| **C 摇杆** | 模拟量 | 镜头微调 | 右摇杆 | 方向键 |
| **十字键** | `0x0001..0x0008` | 菜单导航 / 快捷切换 | 十字键 | 方向键 |

### 内置三套手柄预设（`ControllerRemapModel`）

1. **`TypeA_Classic`（经典 GameCube 布局）**：原汁原味还原 NGC 手柄操作（`LT` 慢动作、`RT` 极速、`RB` 特写）。
2. **`TypeB_Swapped`（肩键 VFX 布局）**：将慢动作与极速移至 `LB`/`RB` 数字肩键，触发零键程延迟。
3. **`TypeC_Modern`（现代动作布局）**：更贴近现代动作游戏的面键习惯，同时保留肩键/扳机快速切换 VFX。

## 2. 摇杆死区、扳机曲线与震动设置

- **摇杆死区与八角钳位**：默认圆形内死区 `0.15`（`15%`，可调 `0.00..0.50`）、外死区 `0.95`，支持圆形（`Radial`）与轴向（`Axial`）两种模式，并模拟 GameCube 原生八角摇杆边界钳位。
- **VFX 扳机触发阈值**：支持自定义模拟扳机触发点（默认 `0.18..0.35`）与全压阈值（`0.92`），确保慢动作与极速在各类手柄上响应干脆利落。
- **震动反馈**：完整桥接 Dolphin `PadMotorCommand`（`Stop` / `Rumble` / `StopHard`），并按启动器 `vibration_strength`（`0.0..1.0`）缩放强度。
- **键位冲突检测**：保存前自动运行 `ControllerRemapModel::detect_conflicts()`，防止两个不同动作被误绑到同一按键。

## 3. 日 / 美 / 欧三区差异总览（`GVFJ08` vs `GVFE08` vs `GVFP08`）

| 特性 / 指标 | `GVFJ08`（日版 *Revival*） | `GVFE08`（美版 NTSC-U） | `GVFP08`（欧版 PAL50） | `GVFP08`（欧版 PAL60） |
| :--- | :--- | :--- | :--- | :--- |
| **BI2 区域码** | `0`（日本 NTSC-J） | `1`（北美 NTSC-U） | `2`（欧洲 PAL） | `2`（欧洲 PAL） |
| **Sweet Mode 难度** | **专属支持**（复活版新增轻松模式） | 无 | 无 | 无 |
| **视频制式与帧率** | `VI_NTSC`（`59.94 Hz`） | `VI_NTSC`（`59.94 Hz`） | `VI_PAL`（`50.00 Hz`） | `VI_EURGB60`（`59.94 Hz`） |
| **单帧步调周期** | `16,683 us`（`525` 行） | `16,683 us`（`525` 行） | `20,000 us`（`625` 行） | `16,683 us`（`525` 行） |
| **有效 XFB 高度** | `480 px` | `480 px` | `528 px` | `480 px` |
| **每帧 AX 音频子帧** | `~3.337`（32 kHz / 5ms） | `~3.337`（32 kHz / 5ms） | **精确 `4.000`**（`640` 采样/帧） | `~3.337`（32 kHz / 5ms） |
| **锚点绑定策略** | 经校验静态锚点 + SDK 签名 | 安全降级（纯 SDK 签名 + 通用投影） | 安全降级（纯 SDK 签名 + 通用投影） | 安全降级（纯 SDK 签名 + 通用投影） |
| **虚拟记忆卡隔离路径** | `saves/GVFJ08/card_a.raw` | `saves/GVFE08/card_a.raw` | `saves/GVFP08/card_a.raw` | `saves/GVFP08/card_a.raw` |

### 玩法与音频同步说明

- **Sweet Mode（`GVFJ08` 复活版专属）**：启动器自动识别光盘头并点亮 Sweet Mode 徽章；难度解锁标志位 `g_sys + 0x00D4`（`V-Rated` 位 `0x01`、`Ultra V-Rated` 位 `0x02`）与 Sweet/Kids/Adult 完全兼容。
- **欧版 PAL50 与 PAL60 音频步调**：默认开启 `prefer_pal60 = true` 以 `59.94 Hz` 流畅运行；若切换 `PAL50`，系统会自动将 VI 周期切换为 `20,000 us` 并将 Dolphin AX 混音器对齐至每帧精确 `4.0` 个 5ms 子帧（`640` 采样），彻底避免音频变调或缓冲区欠载。
- **跨区存档安全隔离**：三个版本的虚拟记忆卡自动隔离保存在各自 GameID 子目录中，切换不同区域镜像时绝不互相覆盖。

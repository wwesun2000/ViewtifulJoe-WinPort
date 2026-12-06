# 《红侠乔伊：重燃》Windows 原生移植版 — 玩家使用指南

[English](USER_GUIDE.md) · [架构设计文档](ARCHITECTURE.md) · [中文主页](../README.zh-CN.md)

## 1. 零版权声明与多区镜像准备

本程序为任天堂 GameCube《红侠乔伊：重燃（Viewtiful Joe: Revival）》的**纯前端原生 Windows x64 C++20 静态重编译工程**，不包含任何游戏本体、光盘镜像、BIOS 固件或原版反编译指令。游玩前请自行准备合法提取的未压缩 GameCube 光盘镜像（`.iso` 或 `.gcm`，文件偏移 `0x1C` 处包含魔数 `0xC2339F3D`）：

| 光盘编号 | 区域与版本 | 视频制式与时序节奏 | Sweet Mode | 运行时锚点策略 |
| :--- | :--- | :--- | :---: | :--- |
| **`GVFJ08` (Rev 0)** | 日版《红侠乔伊：重燃》(NTSC-J) | `NTSC60`（`59.94 Hz`，`16683 us`，`480` XFB） | **支持** | 已验证静态锚点 + SDK 签名 |
| **`GVFE08` (Rev 0 / Rev 1)** | 美版 (NTSC-U) | `NTSC60`（`59.94 Hz`，`16683 us`，`480` XFB） | 无 | 安全降级模式（SDK 签名 + 通用 GX 投影） |
| **`GVFP08` (PAL)** | 欧版 (PAL50 / PAL60) | `PAL50`（`50.00 Hz`，`20000 us`，`528` XFB）或 `PAL60`（`59.94 Hz`，`480` XFB） | 无 | 安全降级模式（SDK 签名 + 通用 GX 投影） |
| **其他修订 / 未知镜像** | 未验证 Revision 或 `.text` 跨度 | 依据 BI2 区域自动匹配 | 禁用 | 安全降级模式（自动剥离全部静态钩子） |

> **甜蜜模式（Sweet Mode，`GVFJ08`）**：启动器会自动检测光盘头并点亮 Sweet Mode 徽章。挂载 `GVFJ08` 日版重燃镜像后，进入难度选择界面即可直接体验 Sweet Mode（以及 Kids / Adult，存档通关后解锁 V-Rated / Ultra V-Rated）。

将合法提取的 `.iso` 或 `.gcm` 放置在任意本地目录（已被 `.gitignore` 屏蔽），通过启动器浏览/拖放或命令行 `--iso` 挂载即可。

## 2. 高 DPI 零动效静态启动器（`--launcher`）

运行以下指令打开 `960x600` 原生漫画风静态启动器（支持 `GetDpiForWindow` 与 `WM_DPICHANGED` 1:1 物理像素锐利绘制，严守 `DEC-004` 零计时器、零渐隐、零缓动）：

```powershell
.\vj_port.exe --launcher
```

- **拖放镜像探测**：直接将 `.iso` / `.gcm` 拖放到启动器窗口（`WM_DROPFILES`），即时识别 Game ID、区域与 Sweet Mode。
- **键盘导航与无障碍支持**：使用 `Tab` / `Shift+Tab`、上下左右方向键、`Home` / `End` 切换静态高对比焦点框，`Enter` / `Space` 激活；主音量滑块支持左右方向键、`+`/`-` 或鼠标滚轮按 5% 精确步进；长提示或状态文本支持**鼠标滚轮**与 `PageUp`/`PageDown` 纯静态离散翻页。
- **快捷键**：`Ctrl+S` 保存至 `config/game_settings.json`（自动完成相对路径与 Linux/Proton `Z:/` 路径归一化）；`F5` 重新探测当前镜像；`Esc` 取消并退出。
- **三语即时切换**：一键在简体中文（`zh_CN`）、日语（`ja_JP`）、英语（`en_US`）之间切换，同步刷新窗口标题、控件标签、操作提示与 `locale_overlay_path`。

### 命令行与无头启动

```powershell
# 直接以 Vulkan 1.3 + 16:9 真宽屏运行
.\vj_port.exe --iso path/to/your_disc.iso --backend vulkan --aspect 16:9

# 老旧显卡强制回退 Direct3D 11 后端
.\vj_port.exe --iso path/to/your_disc.iso --backend d3d11 --aspect 16:9

# 离线导出 960x600 24-bit BMP 启动器静态预览图
.\vj_port.exe --dump-launcher build/launcher_preview.bmp

# 无头模式步进 30 帧进行自检
.\vj_port.exe --headless --iso path/to/your_disc.iso --aspect 16:9 --frames 30
```

## 3. 三种画面比例（4:3 / 16:9 / 21:9）：3D 真宽屏 vs 4:3 FMV/UI 遮罩

| 比例模式 | 3D 镜头视锥（`MTX44`） | 2D HUD 与高清汉化安全框 | `.h4m` 过场影片 |
| :--- | :--- | :--- | :--- |
| **`4:3`（原比例）** | 原生 `4:3`（`0 .. 640`） | 居中 `4:3` 等比安全框（`scale_x == scale_y`） | 原生满屏 `4:3` |
| **`16:9`（真宽屏）** | 横向视野自然扩展（`-106.67 .. 746.67`） | 居中 `4:3` 等比安全框，文字图标零拉伸 | 居中 `4:3` + 两侧胶片/黑边遮罩 |
| **`21:9`（超宽屏）** | 超宽横向视野（`-240.00 .. 880.00`） | 居中 `4:3` 等比安全框 + 肖像/齿孔安全区避让 | 居中 `4:3` + 两侧胶片/黑边遮罩 |

标题画面的 3D/风格化艺术字体受 `OverlayScope::StylizedArtSkip` 保护原貌保留；菜单、商店、系统提示与剧情对白由外置三语高清覆层渲染（合入 Stage 4–7 补丁包后共 `365` 条对称词条）。

## 4. 操作映射与 VFX 超能力（`Slow` / `Mach Speed` / `Zoom`）

### 手柄映射（XInput 优先，自动回退 WinMM）

输入桥接层（`vj_input_mapper`）优先轮询 XInput（`1.4`/`1.3`/`9.1.0`），在传统/HID 手柄上自动回退 WinMM（`joyGetPosEx`）。

| 游戏动作 | 原版 GC 按键 | `Standard GC`（默认） | `Bumper VFX` 预设 | `Classic Action` 预设 | 说明 |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **VFX Slow（慢动作）** | `L` 扳机 | `LT` | `LB` | `LT` | 保留 0–255 模拟压感，压感 `>= 170` 同步触发数字 `L` 位 |
| **VFX Mach Speed（加速）** | `R` 扳机 | `RT` | `RB` | `RT` | 保留 0–255 模拟压感，压感 `>= 170` 同步触发数字 `R` 位 |
| **VFX Zoom（特写）** | `Z` | `RB` | `RT` | `LB` | 用于特写连招与 Red Hot Kick |
| **跳跃 / 确认** | `A` | `A` | `A` | `A` | — |
| **闪避 / 取消** | `B` | `B` | `B` | `B` | — |
| **踢击 / 拳击** | `X` / `Y` | `X` / `Y` | `X` / `Y` | `X` / `Y` | — |
| **暂停 / 开始** | `Start` | `Start` | `Start` | `Start` | 支持在配置中自定义 Guide 键映射 |

双摇杆内置平滑径向死区重映射（`left_stick_deadzone` / `right_stick_deadzone`，默认 `0.15`），`PADControlMotor` 震动指令自动映射为平滑衰减包络。

### 键鼠默认方案（`Keyboard-WASD-JKL`）

| 游戏动作 | 键盘按键 | 游戏动作 | 键盘按键 |
| :--- | :--- | :--- | :--- |
| **角色移动（主摇杆）** | `W` / `A` / `S` / `D` | **VFX Slow（`L`）** | `Shift` |
| **十字键** | 方向键 | **VFX Mach Speed（`R`）** | `L` 或 `E` |
| **拳击（`Y`）** | `J` | **踢击（`X`）** | `K` |
| **跳跃（`A`）** | `Space`（空格） | **闪避（`B`）** | `U` 或 `Q` |
| **VFX Zoom（`Z`）** | `I` 或 `O` | **开始 / 暂停** | `Enter`（回车） |

## 5. 音频、存档与实战排障 FAQ

- **音频系统**：64 路 Dolphin AX DSP 混音，支持无爆音 DSP-ADPCM 循环、VFX Slow（`0.5x`）/ Mach Speed（`2.0x`）变调与跨子帧相位连续的 `32 kHz -> 48 kHz` 重采样。
- **存档与日志**：虚拟记忆卡保存在同级 `saves/` 目录（可配 `save_dir`）；滚动日志保存在 `logs/`（单文件 `4 MB`、总上限 `16 MB`）。
- **实战排障**：
  - **Vulkan 1.3 初始化失败或核显闪退**：在启动器将渲染后端切换为 **Direct3D 11** 或命令行加 `--backend d3d11`；核显可将 **内部分辨率** 调至 `1x`（原生 480p）或 `2x`。
  - **配置文件损坏或数值越界**：启动时会自动将损坏 JSON 或越界参数恢复/夹紧至安全默认值；在启动器点击 **恢复默认** 即可重写洁净配置并保留当前 ISO 路径。
  - **无法识别镜像文件**：请确认镜像为未压缩的 `.iso` / `.gcm`（偏移 `0x1C` 为 `0xC2339F3D`），压缩格式（`.rvz`/`.gcz`/`.ciso`）需在本地先还原为标准 `.iso`。
  - **老旧手柄扳机老化导致 Slow/Mach 难触发**：可在启动器切换为 **Bumper VFX** 预设（改用 `LB` / `RB` 肩键），或在配置中调低 `trigger_threshold`。
  - **高负载下音频轻微断续**：确认开启 **锁定 60 FPS**（`limit_fps_60: true`），并查看 `logs/` 中的 WinMM 环形缓冲欠载统计。

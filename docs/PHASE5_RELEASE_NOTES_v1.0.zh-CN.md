# 《红侠乔伊：重燃》Windows 原生移植版 — v1.0 正式发布说明

[English Release Notes](PHASE5_RELEASE_NOTES_v1.0.md) · [玩家使用指南](USER_GUIDE.zh-CN.md) · [实战排障 FAQ](FAQ_AND_TROUBLESHOOTING.zh-CN.md) · [多区兼容性矩阵](COMPATIBILITY_MATRIX.md)

我们正式发布 **《红侠乔伊：重燃（Viewtiful Joe: Revival, GVFJ08）》原生 Windows x64 C++20 静态重编译前端 v1.0**！本项目坚持零版权纯前端架构，集成 Vulkan 1.3 与 Direct3D 11 双后端、真 16:9 / 21:9 宽屏与 VFX 胶片遮罩、高 DPI 零动效漫画启动器及非侵入式三语高清漫画汉化。

> **零版权合规声明（`DEC-002`）**：本发行包与代码仓库**不包含**任何任天堂或 Capcom 版权二进制文件、`.iso`/`.gcm`/`.dol`/`.rel`/`.eff`/`.bkr`/`.h4m` 游戏资源、BIOS 固件或原版反编译指令。游玩前请自行准备合法提取的未压缩 GameCube 光盘镜像并在本地挂载运行。

---

## v1.0 核心特性一览

### 1. 多区光盘指纹识别与安全降级（`vj_region_compat`）
- **`GVFJ08`（日版《红侠乔伊：重燃》，Rev 0，NTSC-J）**：主推完整验证版本（`NTSC60`，`59.94 Hz`，`480` XFB），支持 `.text` 跨度校验、SDK 签名与专属 **Sweet Mode（甜蜜模式）**。
- **`GVFE08`（美版，NTSC-U，Rev 0 / Rev 1）**：运行于 `NTSC60`（`59.94 Hz`），自动启用**安全降级模式**（SDK 签名匹配 + 通用 GX 投影改写，绝不注入未验证静态钩子）。
- **`GVFP08`（欧版，PAL）**：完整支持 `PAL50`（`50.00 Hz`，`528` XFB，精确 `4.0` AX 音频子帧/VI）与 `PAL60`（`59.94 Hz`，`480` XFB）安全降级运行。

### 2. Vulkan 1.3 与 Direct3D 11 双图形后端对等
- **Vulkan 1.3**（现代显卡首选）与 **Direct3D 11**（老旧显卡与录屏覆盖层无缝回退）在 GX FIFO/BP/XF 管线与渲染效果上保持像素级功能对等。
- 支持 **1x–6x 内部分辨率缩放**（最高 4K 影院级清晰度）、**4x MSAA** / **FXAA** 抗锯齿及卡通渲染（Cel-Shading）黑边描边增强，并配备零依赖像素级双后端对比工具（`tools/vj_golden_pixel_diff.py`）。

### 3. 3D/2D 真宽屏（`4:3` / `16:9` / `21:9`）与 VFX 胶片遮罩（`DEC-022`）
- **真宽屏视野分离**：3D 摄像机视锥按目标比例横向自然延展，而 2D HUD 徽标、高清漫画汉化覆层与 `.h4m`（`HVQM4`）过场影片严格锁定于居中 `4:3` 安全框内，彻底告别横向拉伸与穿帮。
- **原汁原味 VFX 特摄演出**：完整呈现 **Slow**、**Mach Speed** 与 **Zoom-In** 胶片遮罩、2.5D 动态摄像机边缘安全钳位、高清无级缩放漫画粒子，以及支持 VFX 变调与 `32 kHz -> 48 kHz` 相位连续重采样的 64 路 Dolphin AX 音频混音。

### 4. 高 DPI 零动效静态漫画启动器（`DEC-004`）
- 原生 Win32 + GDI `960x600` 漫画分格启动器（`--launcher` / `--dump-launcher`），支持 `GetDpiForWindow` / `WM_DPICHANGED` 1:1 物理像素锐利绘制，**严守零计时器、零渐隐、零微动效规范**。
- 支持拖放 `.iso`/`.gcm` 镜像（`WM_DROPFILES`）即时识别 `GVFJ08` 与 Sweet Mode 徽章。
- 完整键盘无障碍导航（`Tab` / 方向键 / `Home` / `End` / `PageUp` / `PageDown` / 滚轮）、简中/英语/日语三语瞬切及 `Ctrl+S` / `F5` / `Esc` 快捷键，配置自动归一化并兼容 Linux/Proton `Z:/` 路径。

### 5. 非侵入式三语高清漫画汉化（Hydrogen 专项）
- 外置 UTF-8 无 BOM 三语 JSON 词库（`zh_CN` / `en_US` / `ja_JP`），严格匹配原版漫画配色（`DialogueWhite` / `HeroRed` / `VfxGold` / `AlertYellow` / `SystemCyan`）与粗黑描边。
- **`DEC-022` `StylizedArtSkip` 策略**：原汁原味保留标题与难度选择界面的经典 3D 艺术字，同时实时拦截并高清渲染菜单、V-Watch 商店、逐行扫描引导、剧情对白与战斗呼号（`vj_comic_callout_localizer`）。
- Wave 2 在 365 条合入基线之上新增 **+280 条**零冲突三语词条，覆盖敌役与 Six Majin 生物图鉴、Episode 1~7 海报简介、导演剪辑战斗小贴士、点唱机曲目及高分屏无障碍/键位/金手指面板标签。

### 6. 手柄操控、原子存档与工程自检
- **多后端操控**：优先轮询 XInput（`1.4`/`1.3`/`9.1.0`）并自动回退 WinMM，提供 `Standard GC` / `Bumper VFX` / `Classic Action` 预设、双摇杆径向死区、震动衰减及全键鼠映射。
- **原子安全存档**：虚拟记忆卡写入采用 `.tmp` 暂存与 `.bak` 自动备份轮转，附带 IEEE 802.3 CRC32 校验与损坏自动恢复。
- **内嵌 `--mcp-stdio` 与合规发布链**：内嵌 JSON-RPC 2.0 调试服务器、构建清单三方同步器（`tools/vj_sync_build_manifests.py`）与 `SHA256SUMS.txt` 零版权打包门禁（`tools/vj_release_packager.py`）。

---

## 快速上手（挂载用户自有合法 ISO）

1. 下载便携发布包 `ViewtifulJoe_WinPort_v1.0.0_win64.zip` 并对照 `SHA256SUMS.txt` 校验文件完整性。
2. 解压至本地目录，将你自己**合法提取的未压缩** GameCube `.iso` 或 `.gcm` 放在本地任意文件夹（请勿放入公开代码仓库）。
3. 运行 `vj_port.exe --launcher`，直接拖放光盘镜像至启动器窗口，按需选择图形后端（`Vulkan 1.3` 或 `Direct3D 11`）、画面比例（`4:3` / `16:9` / `21:9`）与界面语言，按 `Ctrl+S` 保存或直接点击启动。
4. 命令行直接启动示例：
   ```powershell
   .\vj_port.exe --iso path/to/your_disc.iso --backend vulkan --aspect 16:9
   ```

*Henshin-a-Go-Go, Baby！*

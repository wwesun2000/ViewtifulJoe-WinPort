# 《红侠乔伊：重燃》Windows 原生移植版 — 玩家实战排障 FAQ

[English](FAQ_AND_TROUBLESHOOTING.md) · [玩家使用指南](USER_GUIDE.zh-CN.md) · [多区兼容性矩阵](COMPATIBILITY_MATRIX.md)

## 1. 合法 ISO 放置与多区识别（`GVFJ08` / `GVFE08` / `GVFP08`）

**问：我自己合法提取的 GameCube 光盘镜像应该放在哪里？**  
将未压缩的 `.iso` 或 `.gcm`（文件偏移 `0x1C` 处包含 GameCube DVD 魔数 `0xC2339F3D`）放在本地任意目录即可（仓库 `.gitignore` 已自动屏蔽所有镜像文件）。挂载方式二选一：
- 直接将文件拖放到静态启动器窗口（`WM_DROPFILES`），或
- 通过命令行启动：`.\vj_port.exe --iso path/to/your_disc.iso`。

**问：`GVFJ08`、`GVFE08` 和 `GVFP08` 三个区域版本有什么区别？**
- **`GVFJ08`（日版《红侠乔伊：重燃》，Rev 0，NTSC-J）**：主推完整验证目标（`NTSC60`，`59.94 Hz`，`480` XFB），支持已验证静态锚点、SDK 签名与专属 **Sweet Mode（甜蜜模式）**。
- **`GVFE08`（美版，NTSC-U，Rev 0 / Rev 1）**：运行于 `NTSC60`（`59.94 Hz`），自动启用**安全降级模式**（SDK 签名匹配 + 通用 GX 投影改写，绝不注入未验证静态地址）。
- **`GVFP08`（欧版，PAL）**：支持 `PAL50`（`50.00 Hz`，`528` XFB）与 `PAL60`（`59.94 Hz`，`480` XFB），同样以**安全降级模式**稳定运行。

**问：为什么启动器提示“未知镜像 / 安全模式”？**  
若镜像为压缩格式（如未解压的 RVZ/NKIT）或修订版本未在指纹表中，运行时会自动剥离静态钩子并回退至安全模式以防崩溃。请确保使用未压缩的 `.iso` / `.gcm`，并在启动器中按 `F5` 重新探测。

## 2. Sweet Mode（甜蜜模式）与高难度解锁

**问：如何开启 Sweet Mode（甜蜜模式）？**  
Sweet Mode 为日版重燃（`GVFJ08`）专属模式。挂载 `GVFJ08` 镜像后，启动器会自动点亮 Sweet Mode 徽章，进入游戏难度选择界面即可直接选用 **Sweet**（与 Kids / Adult 并列）。

**问：V-Rated 与 Ultra V-Rated 难度怎么解锁？**
- 通关 **Adult（成人模式）** 第 7 话：解锁 **V-Rated**（`difficulty_unlock_flags` 位 `0x01`）与可操控角色 **希尔维娅（Sexy Silvia）**。
- 通关 **V-Rated** 第 7 话：解锁 **Ultra V-Rated**（`difficulty_unlock_flags` 位 `0x02`）与可操控角色 **阿拉斯托（Alastor）**。
- 通关 **Ultra V-Rated**：解锁 **超级乔伊（Super Joe，无限 VFX）** 与 **蓝队长（Captain Blue）**。

## 3. XInput 手柄与 Slow / Mach Speed 扳机调校

**问：在 Xbox / XInput 手柄上按 `LT`（Slow）或 `RT`（Mach Speed）觉得触发偏慢怎么办？**  
默认的 `Standard GC` 预设完整保留 `0–255` 模拟压感，并在压感 `>= 170` 时同步触发数字按键位。若在高速头目战中偏好瞬时数字触发：
- 在启动器切换至 **`Bumper VFX`** 预设（将 Slow 映射至 `LB`，Mach Speed 映射至 `RB`），或
- 在键位与死区校准面板中调低扳机触发阈值。

**问：老款非 XInput / DirectInput USB 手柄无响应怎么处理？**  
输入桥接层（`vj_input_mapper`）优先轮询 XInput（`1.4`/`1.3`/`9.1.0`），并自动回退至 WinMM（`joyGetPosEx`）。请在启动程序前先插入手柄，并检查摇杆径向死区（默认 `0.15`）是否设置过大。

## 4. 图形后端选择：Vulkan 1.3 vs Direct3D 11 回退

**问：什么时候应该从 Vulkan 1.3 切换到 Direct3D 11？**  
现代显卡默认推荐使用 Vulkan 1.3 以获得最低驱动开销。遇到以下情况请切换至 Direct3D 11（`--backend d3d11`）：
- 使用较旧的核显或不支持 Vulkan 1.3 的老版本显卡驱动；
- 与部分第三方录屏/覆盖层工具发生交换链冲突。  
双后端在 GX 渲染管线、`16:9`/`21:9` 真宽屏及 `4:3` FMV 遮罩隔离上完全功能对等。

**问：如何让 4K 卡通渲染（Cel-Shading）黑边描边最锐利且不闪烁？**
1. 在启动器中将内部分辨率缩放设为 **3x（1440p）** 或 **4x（4K）**。
2. 优先开启 **4x MSAA** 硬件多重采样以保持漫画墨线锐利；仅在显存带宽紧张的核显上改用 **FXAA**。
3. 保持 2D HUD 与高清汉化覆层的等比安全框（`scale_x == scale_y`），确保中文字体粗描边无横向拉伸。

## 5. 零动效静态启动器快捷键（`DEC-004`）

`960x600` 原生 Win32 启动器严格遵循 `DEC-004`（零计时器、零渐隐、零微动效），高 DPI 下 1:1 物理像素清晰绘制，响应零延迟：

| 快捷键 / 操作 | 功能说明 |
| :--- | :--- |
| **拖放 `.iso` / `.gcm`** | 即时探测光盘编号、区域、视频制式与 Sweet Mode |
| **`Tab` / `Shift+Tab` / 方向键** | 切换高对比度静态焦点框 |
| **`Enter` / `Space`** | 激活当前焦点按钮或开关 |
| **`左` / `右` / `+` / `-` / 滚轮** | 以 5% 步进精确调节主音量 |
| **`PageUp` / `PageDown` / 滚轮** | 长提示与诊断文本的纯静态离散翻页 |
| **`Ctrl+S`** | 保存至 `config/game_settings.json`（自动归一化相对路径与 Proton `Z:/` 路径） |
| **`F5`** | 重新探测当前已选光盘镜像 |
| **`Esc`** | 取消修改并退出启动器 |

## 6. 音频、存档备份与快速无头自检

- **Slow / Mach Speed 变调爆音排查**：请确认 Windows 输出设备采样率为 `48 kHz` 立体声；64 路 Dolphin AX 混音器内置跨子帧相位连续的 `32 kHz -> 48 kHz` 重采样。
- **存档损坏自动恢复**：每次保存均先写入 `.tmp` 临时文件再原子轮转 `.bak` 备份，并附带 IEEE 802.3 CRC32 校验。主存档异常时系统会自动从 `.bak` 无损恢复。
- **无头快速自检**：执行 `.\vj_port.exe --headless --iso path/to/your_disc.iso --aspect 16:9 --frames 30`，无需弹窗即可快速验证开机、渲染与配置文件状态。

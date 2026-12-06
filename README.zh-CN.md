# 红侠乔伊：重燃 — Windows 原生 C++20 静态重编译移植工程

[English](README.md) · [玩家指南](docs/USER_GUIDE.zh-CN.md) · [架构设计文档](docs/ARCHITECTURE.md) · [运行时状态地图](docs/GVFJ08_RUNTIME_STATE_MAP.md) · [介绍视频分镜脚本](docs/SHOWCASE_SCRIPT.md)

本项目为任天堂 GameCube《红侠乔伊：重燃（Viewtiful Joe: Revival / GVFJ08 Rev 0）》的**零版权资产**原生 Windows x64 C++20 静态重编译前端，并通过 `vj_region_compat` 支持美版（`GVFE08` Rev 0/1）与欧版（`GVFP08` PAL50/PAL60）镜像指纹识别、VI 时序适配及跨区安全降级。

> **零版权纯前端声明**：本仓库不包含任何游戏本体、`.iso`/`.gcm`/`.dol`/`.dat`/`.eff`/`.tpl`/`.h4m`/`.bkr`/`.sbb`/`.blk`/`.pcm` 资源、BIOS 固件或原版反编译指令原文。运行前需由用户自行准备合法提取的 GameCube 光盘镜像。

## 核心特性

- **双渲染后端对等（Vulkan 1.3 + Direct3D 11）**：完整实现 GX FIFO/BP/XF 管线状态同步（动态 Blend、`CMODE0`/`ZMODE`/`SU_SSIZE`、`AlphaCompare`、`Konst` 8/9 常量寄存器与编译期 `static_assert` 锁定 192B UBO、`VK_FRONT_FACE_COUNTER_CLOCKWISE` 绕序对齐、Cel 描边深度偏移、1x–6x 内部分辨率缩放、EFB CopyTex 缓存失效及 `512x448` / YUY2 拷贝边界保护）。
- **DEC-022 镜头真宽屏与 4:3 FMV 遮罩隔离**：扩展 3D 镜头视锥（`4:3`、`16:9`、`21:9`），同时将 2D HUD、高清漫画覆层与 `HVQM4` 播片（`vj_h4m_player`）隔离在居中 `4:3` 遮罩安全区内，杜绝横向拉伸与宽屏穿帮。
- **高 DPI 零动效静态漫画风启动器（`VJ_DESKTOP_AUTO_LAUNCHER 1` / `--launcher` / `--dump-launcher`）**：基于 Win32 + GDI 双缓冲与 `GetDpiForWindow` / `WM_DPICHANGED` 1:1 物理像素渲染实现的 `960x600` 漫画分格启动器（严守 `DEC-004` 零计时器、零渐隐、零微动效），支持 `Tab`/方向键/`Home`/`End` 静态焦点导航、纯静态 `WM_MOUSEWHEEL` 长提示翻页、简中/英/日三语瞬切、`WM_DROPFILES` 拖放探测、`Ctrl+S`/`F5`/`Esc` 快捷键、Sweet Mode 识别与 Proton 兼容路径持久化。
- **桌面输入、HLE 桥接与全 11 格式纹理解码**：`vj_input_mapper` 统一 XInput、WinMM 与键鼠到 `PADRead`/`PADControlMotor` 震动桥接；`vj_dolphin_hle` 在阻塞 `OSReceiveMessage` 时自动冲刷待决 DVD/CARD/Alarm 回调且绝不拦截 `GXInit()`；独立模块 `vj_gc_texture` 支持全部 11 种 GC 纹理格式、边缘裁剪、栈预解码 TLUT 与 FNV-1a LRU 缓存。
- **DEC-022 非侵入式三语高清汉化（`assets/locales/`、`vj_dialogue_parser`）**：外置 UTF-8 无 BOM 字典（基础词库 `zh_CN.json` / `en_US.json` / `ja_JP.json` 各 **`269` 条**，合入 `assets/locales/vj_locales_stage4_7_patch.json` 后扩展至 **`365` 条**对称词条，由 `tools/validate_locales.py` 自动守护），支持 `<04>` 分页与嵌套色板栈、`OverlayScope::StylizedArtSkip` 艺术字保护、肖像/齿孔安全区避让与 CJK 禁则换行。
- **内嵌式 `--mcp-stdio` 自调试协议**：内置 JSON-RPC 2.0 调试服务端，提供 **16 项工具**（`boot`、`reset`、`step_frames`、`inject_pad`、`framebuffer_info`、`screenshot`、`read_be_u32`、`write_be_u32`、`read_be_range`、`read_regs`、`gx_diag`、`l10n_diag`、`audio_diag`、`iso_info`、`fst_list` 与只读 `runtime_diag`）。

## 快速上手（Windows x64）

1. 将合法提取的 GameCube 镜像放入被 `.gitignore` 屏蔽的本地目录，或直接拖入启动器窗口。
2. 使用 CMake 与 Visual Studio 2022（`x64`、`/std:c++20 /W4`）编译：

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
```

3. 打开静态漫画启动器（默认启用 `VJ_DESKTOP_AUTO_LAUNCHER 1`，双击即可进入启动器）、导出离线 BMP 截图或无头运行：

```powershell
# 打开 960x600 高 DPI 零动效静态漫画启动器
.\build\src\runtime\Release\vj_port.exe --launcher

# 离线导出静态启动器 24-bit BMP 截图
.\build\src\runtime\Release\vj_port.exe --dump-launcher build/launcher_preview.bmp

# 命令行挂载用户镜像并以 Vulkan + 16:9 真宽屏无头步进 30 帧
.\build\src\runtime\Release\vj_port.exe --headless --iso path/to/your_disc.iso --backend vulkan --aspect 16:9 --frames 30
```

## 一键本地 CI 镜像与 19 项核心 C++20 自动化验证

推荐使用本地一键 CI 镜像脚本串行完成合规审计、三方构建清单对齐校验（`--check-sync`）、词库校验、Python 单测、无头冒烟与全量 C++ Release 单测：

```powershell
python tools/ci_local_verify.py --repo . --build-dir build/full/Release --check-sync
```

也可按需单项运行：

```powershell
# 零版权、零硬编码本地盘符、DEC-004 零动效启动器与零非入口 HLE 审计
python tools/ngc_audit.py . --text-lo 0x80003100 --text-hi 0x801F6760 --check-todos --check-launcher-static

# 三语词库校验（UTF-8 无 BOM、色板标签平衡、占位符一致）
python tools/validate_locales.py assets/locales

# 运行全部 19 个核心 CTest C++20 单测目标（另含冒烟测试）
ctest --test-dir build -C Release --output-on-failure

# 运行 --mcp-stdio 自动化回归（支持无 ISO、标题界面与 Phase 4 Stage 1 + VFX 模式）
python tools/vj_mcp_regression.py --port-exe build/src/runtime/Release/vj_port.exe
python tools/vj_mcp_regression.py --port-exe build/src/runtime/Release/vj_port.exe --iso path/to/your_disc.iso --stage1-vfx --backend vulkan --aspect 16:9
```

## 开源参考与致谢规范

本项目严格遵守开源协议隔离规范（`DEC-007`），以下开源项目仅作架构思路与疑难排查参考，未直接复制源码或引入不兼容许可证依赖：

- `drhelius/Geargrafx`：内嵌式 `--headless` / `--mcp-stdio` 自调试架构参考。
- `aharonahdoot/GXRuntime`、`BlackLineInteractive/NWiiRecomp`、`encounter/aurora`、`ExpansionPak/GCRecompiler`：GameCube GX 状态对等与静态重编译模块划分参考。
- `morluto/rea`：按需启用的离线静态逆向证据链工作流参考。

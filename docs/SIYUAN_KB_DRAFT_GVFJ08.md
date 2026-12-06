---
title: "GVFJ08 (Viewtiful Joe: Revival) 静态重编译移植经验沉淀"
tags:
  - GameCube
  - StaticRecompilation
  - CapcomClover
  - Vulkan1.3
  - Direct3D11
  - DolphinHLE
  - GVFJ08
template_target: "ngc-winport-template v1.1"
compliance: "Zero-Copyright / Zero-Local-Paths"
---

# GVFJ08 静态重编译与高清移植知识库条目（思源笔记标准草稿）

> **适用范围**：基于 Capcom / Clover 系自定义 C++ 引擎的 GameCube 作品（协作式纤程 + Dolphin SDK `OS/DVD/VI/GX/AX/CARD` + Hudson `HVQM4` `.h4m` 播片 + 无符号零售 `main.dol`）。

## 卡片 1：反模式 — 严禁 HLE 拦截 `GXInit()`

- **现象**：开机黑屏，或后续混合/深度状态设置完全失效。
- **根因**：Dolphin SDK 的 `GXInit()` 会在 MEM1 中初始化 `__GXData` 影子结构体，预填高 8 位 BP/CP/XF 寄存器命令 ID（`0x41`=`CMODE0`、`0x40`=`ZMODE`、`0x30..0x37`=`SU_SSIZE`）。若 HLE 桩直接返回，高 8 位命令 ID 为 `0x00`，导致后续所有 `GXSet*` 写入变成无效寄存器命令。
- **标准方案**：始终通过 PPC 路径原样执行 `GXInit()`，仅在 Write-Gather Pipe（`0xCC008000`）与 `GXCopyDisp` / `GXCopyTex` 边界观测状态；同时保留 `OSGetFontTexel` 回调不破坏字宽测量。

## 卡片 2：双后端 GX 渲染对等（`CMODE0` / `ZMODE` / `SU_SSIZE` / 2D 绕序）

- **现象**：帧中清深度四边形覆盖颜色缓冲、VFX 胶片遮罩抹除 HUD、非 2 次幂 UI 贴图半纹素错位、Vulkan 与 D3D11 描边剔除不一致。
- **根因**：
  1. Clover 引擎使用 `ZMODE(GX_ALWAYS, update=1)` + `CMODE0(color_update=0)` 绘制全屏 2D 清深/遮罩四边形。
  2. 未解码 `SU_SSIZE`（`BP 0x30..0x37`）手动纹理缩放位。
  3. Vulkan 默认顺时针绕序与负高度视口翻转叠加导致正背面判定反转。
- **标准方案**：
  - 将 `CMODE0`、`ZMODE`、`AlphaCompare`、`Konst` 锁定为编译期 `static_assert` 校验的 192 字节 `std140` UBO，HLSL 与离线 SPIR-V 共用。
  - Vulkan 锁定 `VK_FRONT_FACE_COUNTER_CLOCKWISE` + 负高度视口；描边深度偏移统一 `-8.0f` / `-0.5f`。
  - 离屏截图前插入 `VkSubpassDependency` 与 `COLOR_ATTACHMENT_WRITE -> TRANSFER_READ` 屏障，并防护 `0x0` 最小化交换链。
  - 使用 `tools/vj_shader_offline_compiler.py` 在无 Vulkan SDK 环境下静态校验 SPIR-V 1.0 魔数、能力、入口点与绑定契约。

## 卡片 3：`OSReceiveMessage(OS_MESSAGE_BLOCK)` 协作纤程饥饿死锁

- **现象**：异步加载 `data/card.dat` 或 `title00.dat` 时永久卡死在阻塞等待。
- **根因**：单线程/步进式 HLE 宿主中，Guest 纤程提交 `DVDReadAsyncPrio` / `CARDMountAsync` 后立即阻塞在 `OSReceiveMessage(..., OS_MESSAGE_BLOCK)`；若 HLE 桩未主动推进挂起回调，消息队列永远为空。
- **标准方案**：在空队列阻塞分支内执行有界回调冲刷（`spin=256` 推进 `pending_dvd_callbacks_`、CARD 与 `OSAlarm` 完成回调），将完成消息投递至目标队列后唤醒等待纤程；配合 `OSHeap` 空闲块合并与金丝雀边界检测。

## 卡片 4：`DEC-022` 真宽屏 3D/2D 分离与非侵入式艺术字豁免

- **现象**：粗暴改宽屏导致 2D HUD 拉伸、`.h4m` 播片边缘漏脏数据；粗暴汉化覆层遮挡 3D 艺术字标题。
- **标准方案**：
  - 通过 `classify_projection_matrix()` 仅扩宽主 3D 透视相机，跳过阴影/光照/反射/已扩宽矩阵。
  - `PrerenderedFmvMovie` 与 `FixedAspectCard2D` 强制居中 `4:3` 视口 + 黑边清屏 + Scissor 隔离。
  - 标题艺术字归入 `OverlayScope::StylizedArtSkip` 原样保留；其余菜单/对话框采用 FNV-1a 帧内去重、等比安全区裁剪与外置三语 JSON 词库。

## 卡片 5：`DEC-004` 零动效静态 Win32 启动器

- **原则**：桌面启动器（`960x600`）坚持纯原生 Win32 + 双缓冲 GDI `BitBlt` 与 `GetDpiForWindow` 1:1 高 DPI 渲染，仅保留静态四态配色切换（`Normal`/`Hover`/`Focused`/`Pressed`）与完整键盘/拖放交互。
- **门禁**：严禁 `SetTimer`/`KillTimer`/`WM_TIMER`/`AnimateWindow`/`AlphaBlend`/`timeSetEvent`，由 `tools/ngc_audit.py --check-launcher-static` 强制把关。

## 卡片 6：多区安全降级与三方 CI 清单同步

- **多区降级**：基于 `boot.bin` Game ID、修订号、BI2 区域码与 `.text` 跨度（`GVFJ08` Rev 0 为 `0x1F3660`）鉴别镜像；遇到 `GVFE08`（美版）或 `GVFP08`（欧版 PAL50/60）自动调用 `sanitize_adapter_for_region()` 剥离静态钩子，切换至 SDK 签名匹配 + 通用投影扩宽 + `ViTimingParams`。
- **三方同步**：通过 `tools/ci_local_verify.py --check-sync` 强制同步 CMake 单测目标、本地验证脚本与 GitHub Actions 工作流，形成零漂移交付闭环。

## 模板反哺映射表（`ngc-winport-template` v1.1）

| 经验编号 | 可复用通用模块 | 目标层级 |
| :--- | :--- | :--- |
| KB-01 / KB-02 | `VjGxFifoDecoder` 192B UBO + Vulkan/D3D11 对等 + `vj_shader_offline_compiler.py` | Layer A（通用图形） |
| KB-03 / KB-06 | `OSReceiveMessage` `spin=256` 冲刷 + `ViTimingParams` + 多区降级 | Layer A（通用 HLE） |
| KB-04 | `OverlayScope::StylizedArtSkip` + 对话分页器 + 术语 Linter | Layer B（通用本地化） |
| KB-05 / KB-06 | `DEC-004` 静态启动器 + `--mcp-stdio` 内存/GX 剖析器 + 3-way CI Sync | Layer A/B（工具链与门禁） |

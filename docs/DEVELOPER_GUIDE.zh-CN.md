# 《红侠乔伊：重燃》(GVFJ08) — 开发者深度架构指南

> **目标平台**：Windows x64（`MSVC /std:c++20 /utf-8 /W4 /bigobj`，同步支持 GCC C++20 严格验证）  
> **配套参考**：`docs/ARCHITECTURE.md`、`docs/GVFJ08_RUNTIME_STATE_MAP.md`、`re_data/re_anchors_phase4_gameplay.json`  
> **合规红线（`DEC-002`）**：严格零版权纯前端仓库。严禁提交 `.iso`、`.gcm`、`.dol`、`.rel`、`.eff`、`.bkr`、`.sbb`、`.tpl`、`.h4m` 或反汇编转储。

## 1. 零版权架构与 ISO 流式读取链路

本仓库不内置任何原版游戏资产或二进制文件。运行时由用户通过启动器拖放或命令行挂载个人合法备份的 GameCube 光盘镜像（`.iso` / `.gcm`）：

1. **光盘指纹与多区安全降级（`src/runtime/vj_region_compat.hpp`）**：`IsoStreamReader` 直接流式读取 `boot.bin`（Game ID、版本号）与 `bi2.bin`（区域码），不在本地解包原始镜像。
   - `GVFJ08` Rev 0（日版《红侠乔伊：重燃》，`.text` 跨度 `0x1F3660`）启用已验证静态锚点与 Sweet Mode 特性。
   - `GVFE08`（美版）、`GVFP08`（欧版 PAL50/PAL60）或其他修订版自动通过 `sanitize_adapter_for_region()` 降级为 SDK 签名匹配 + 通用 GX 投影扩宽，绝不注入未验证静态地址。
2. **按需流式加载（`src/runtime/vj_iso_reader.*`、`vj_dvd_fst_vfs.*`）**：FST 目录条目（`/bgm/*.bkr`、`/core/st*mes.eff`、`/data/*.dat`、`/movie/*.h4m`）按需流式读取至 Guest MEM1（`24 MiB`）或 ARAM（`16 MiB`）。
3. **自动化合规门禁**：`tools/ngc_audit.py` 在本地与 CI 阶段拦截任何版权扩展名、硬编码本地盘符路径及未登记的 `0x80xxxxxx` 静态拦截分支。

## 2. PowerPC 解释器与仅入口点 HLE 契约（`DEC-010`、`DEC-011`）

CPU 核心（`src/runtime/vj_ppc_runtime.*`、`vj_ppc_block_cache.*`）在大端 MEM1、ARAM、锁定 L1 缓存（`0xE0000000`）与 Flipper MMIO（`0xCC000000`）上执行 Gekko PowerPC 指令（含 Paired-Singles 浮点向量指令）。

### HLE 核心纪律
- **仅允许函数入口点拦截**：`src/runtime/` 中所有针对 Guest 虚拟地址的 HLE `case` 分支必须在 `re_data/vj_text_symbols.json` 中存在已验证符号记录（由 `tools/ngc_audit.py` 自动核查），严禁拦截函数中段偏移。
- **严禁拦截 `GXInit()`**：Dolphin SDK 的 `GXInit()` 会向 Guest 内存中的 `__GXData` 影子结构体预写入高 8 位 BP/CP/XF 寄存器命令 ID（如 `0x41` 对应 `CMODE0`、`0x40` 对应 `ZMODE`、`0x30..0x37` 对应 `SU_SSIZE`）。若用 HLE 桩直接跳过 `GXInit()`，高 8 位寄存器 ID 将保持为 `0x00`，导致后续所有 GX 寄存器写入静默损坏。必须原样执行 `GXInit()`，仅在 Write-Gather Pipe（`0xCC008000`）边界观测 FIFO 状态。
- **保留 `OSGetFontTexel` 回调**：拦截内置字库文本时须保持原版字形宽度测量与步进逻辑完整。

## 3. 协作式纤程调度与 `OSReceiveMessage` DVD 回调冲刷模式

Capcom / Clover 引擎在主循环（`0x800E1D58`）中通过确定性协作式纤程调度器（Title、Card/ProgScan、Stage Loader、战斗、播片）驱动场景流转，并结合 Dolphin `OSThread` 处理异步 `DVDReadAsyncPrio`、`CARDMountAsync` 与 `OSAlarm`。

### 避免阻塞消息队列死锁
当 Guest 纤程或辅助线程对空队列调用 `OSReceiveMessage(queue, &msg, OS_MESSAGE_BLOCK)` 时：
1. 若 HLE 桩仅简单让出或死等，挂起的异步 I/O 完成回调永远无法投递消息，导致加载阶段永久卡死。
2. **标准解法**：在阻塞接收路径内引入有界冲刷循环（`spin=256` 配合 `pending_dvd_callbacks_` 及 CARD/Alarm 队列），主动推进挂起的异步回调，使其向目标 `OSMessageQueue` 投递完成消息，从而确定性地唤醒等待纤程。
3. `OSHeap` 层内置空闲块合并与金丝雀边界校验，确保多纤程压力下 ASan/UBSan 零报错。

## 4. 3D 视锥真宽屏与 2D 正交 / VFX 遮罩分离（`DEC-022`）

真宽屏（`16:9` / `21:9`）需在自然延展 3D 场景的同时保证 2D HUD 不拉伸、4:3 播片边缘不穿帮：

- **3D 投影矩阵分类（`VjGxFifoDecoder::classify_projection_matrix`）**：
  - 对 `Live3DGameplay` 与 `RealtimeCutscene3D` 的透视矩阵（`C_MTXPerspective`）按 `base_aspect / target_aspect` 水平扩宽。
  - 自动跳过阴影贴图、光照贴图、反射矩阵及已扩宽矩阵。
- **2D 正交与 VFX 胶片遮罩隔离**：
  - 2D HUD 四边形保持等比正交投影（`scale_x == scale_y`）并锚定在安全区内。
  - 慢动作 / 马赫加速 / 特写变焦胶片遮罩无缝适配 `4:3`、`16:9`、`21:9`，消除边缘黑缝。
  - `HVQM4`（`.h4m`）预渲染播片与固定比例 2D 卡片（`PresentationSurfaceKind::PrerenderedFmvMovie`）严格锁定居中 `4:3` 视口并启用黑边清屏 + Scissor 裁剪隔离。
- **卡通描边（Cel-Shading）**：背面挤出描边通道统一采用恒定/斜率深度偏移（`-8.0f` / `-0.5f`），并在 `1x`–`6x` 内部分辨率下保持像素视觉粗细一致。

## 5. Vulkan 1.3 与 Direct3D 11 双后端对等（`DEC-005`）

`Win32VulkanHost`（`src/gfx/vj_vulkan_host.*`）与 `Win32D3D11Host`（`src/gfx/vj_d3d11_host.*`）消费同一份 `VjGxFifoDecoder` 产出的 `GXFrameData`：

- **192 字节 `std140` UBO 锁定**：将 `CMODE0`（颜色/Alpha 写掩码、混合/减法/逻辑运算）、`ZMODE`（深度测试/写入/含 `GX_ALWAYS` 清深四边形）、`SU_SSIZE` 纹理坐标缩放、`AlphaCompare` 与 `Konst` 寄存器打包至编译期 `static_assert` 锁定的 192 字节 UBO，HLSL 与离线 SPIR-V（`include/ngc_vulkan_shaders.hpp`）严格对齐。
- **绕序对等**：Vulkan 锁定 `VK_FRONT_FACE_COUNTER_CLOCKWISE` 并结合负高度视口翻转，使 2D UI 四边形与背面描边剔除行为与 Direct3D 11 完全一致。
- **回读与最小化窗口加固**：Vulkan 在 `capture_framebuffer_rgba8` 前插入显式 `VkSubpassDependency` 与 `COLOR_ATTACHMENT_WRITE -> TRANSFER_READ` 屏障；双后端均防护 `0x0` 最小化交换链。
- **离线着色器校验**：执行 `python3 tools/vj_shader_offline_compiler.py --header include/ngc_vulkan_shaders.hpp --host-header src/gfx/vj_vulkan_host.hpp` 即可无 Vulkan SDK 依赖校验 SPIR-V 1.0 魔数、`OpCapability Shader`、`OpEntryPoint` 与描述符绑定。

## 6. 非侵入式高清漫画汉化与 Hydrogen 协作流

本地化子系统（`src/l10n/`、`assets/locales/*.json`）采用纯外置 UTF-8 覆层架构，不修改任何原版光盘档案：

- **`OverlayScope` 艺术字保护（`DEC-022`）**：标题界面与艺术建模字默认归入 `OverlayScope::StylizedArtSkip` 保持原汁原味，仅在菜单、商店、逐行扫描引导及剧情对话中渲染高清漫画字体。
- **Shift-JIS 实时拦截与分页**：拦截 Guest Shift-JIS 文本后自动剥离可选振假名标注、解析嵌套配色栈与 `<04>` 翻页控制符、通过 FNV-1a 去重并裁剪至安全显示框内。
- **Hydrogen 翻译校对流程**：
  1. 在 `assets/locales/*.json` 中维护对称的 `ja_JP` / `en_US` / `zh_CN` 词条。
  2. 确保三语控制符（`<04>`、`\n`、颜色标签）数量与语义严格一致。
  3. 提交前执行 `python3 tools/validate_locales.py` 与 `python3 tools/vj_locale_glossary_lint.py`。

## 7. `--mcp-stdio` 自调试与本地验证闭环

运行时内置 JSON-RPC 2.0 标准输入输出调试服务（`src/mcp/vj_mcp_server.*`、`--mcp-stdio`），提供 16 项核心工具（`boot`、`reset`、`step_frames`、`inject_pad`、`framebuffer_info`、`save_screenshot_bmp`、`read_be_u32`、`write_be_u32`、`read_be_range`、`read_regs`、`gx_diag`、`iso_info`、`list_fst`、`l10n_diag`、`audio_diag`、`runtime_diag`），并可搭配 `VjMcpMemoryWatch`（`g_sys` / `g_title_ctx` 结构体解码与观察点）及 `VjMcpGxInspector`（Draw-Call 与 `NaN`/HUD 裁剪异常剖析）。

### 开发者提交前检查清单
1. **静态启动器零动效检查（`DEC-004`）**：严禁在 `src/launcher/` 中引入 `SetTimer`、`KillTimer`、`WM_TIMER`、`AnimateWindow`、`AlphaBlend` 或 `timeSetEvent`，通过 `python3 tools/ngc_audit.py --check-launcher-static` 验证。
2. **本地一键 CI 验证**：执行 `python3 tools/ci_local_verify.py --check-sync`，确保 C++20 单测、词库校验、着色器检查与 CI 工作流清单同步全绿。
3. **MCP 状态机回归**：结合 `g_title_ctx`（`0x8030C9A0`）与 `g_sys`（`*0x80338F90`，含 `+0xB4` 帧计数、`+0xD4` 难度解锁、`+0xAB8` VFX 位掩码、`+0x1B8C` 相机 FOV）运行 `tools/vj_mcp_regression.py` 验证确定性步进与画面哈希。

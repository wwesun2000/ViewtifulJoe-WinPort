# Viewtiful Joe Revival (GVFJ08) — 静态重编译全生命周期手册（DOL 至 C++20）

[架构设计文档](ARCHITECTURE.md) · [Gekko PPC 提升 ABI 规范](PPC_LIFTED_ABI_SPEC.md) · [GVFJ08 运行时状态映射](GVFJ08_RUNTIME_STATE_MAP.md) · [README](../README.md)

> **适用范围**：本手册完整阐述 GameCube《红侠乔伊：复兴》（`GVFJ08` Rev 0，NTSC-J）从光盘 DOL 可执行文件到洁净室 C++20 模块的端到端静态重编译、HLE 门禁与双后端锁步验证流程，全程严守零版权资产与零非入口 Hook 工程红线（`DEC-002`、`DEC-010`、`DEC-011`）。

## 1. 端到端静态重编译流水线

```text
用户本地提供的 ISO/GCM（仅运行时流式读取，仓库零存留）
   │
   ▼
[阶段 1] DOL 段布局映射（.text / .data / .bss / SDA1 / SDA2）
   │
   ▼
[阶段 2] 函数入口符号恢复（re_data/vj_text_symbols.json）
   │
   ▼
[阶段 3] Dolphin SDK 指纹识别（OS / VI / PAD / DVD / CARD / GX / AX）
   │
   ▼
[阶段 4] 零非入口 HLE Hook 与分派注册审计（tools/ngc_audit.py）
   │
   ▼
[阶段 5] 洁净室 C++20 逻辑提升（大端视图 + Paired-Singles ABI）
   │
   ▼
[阶段 6] 双后端（Vulkan 1.3 / D3D11）与 --mcp-stdio 锁步回归验证
```

## 2. 阶段 1 — DOL 内存布局与已验证 SDA 锚点

运行时由 `IsoStreamReader` 直接从用户本地镜像将盘头与 `main.dol` 流式载入 24 MiB 大端 `MEM1` 缓冲区（`kGcRamBase = 0x80000000`）。`0x00003100` 以下的低地址区域保存 Dolphin OS 启动向量与 BI2 元数据，受写保护限制。

已验证的 `GVFJ08` Rev 0 全局锚点（源自 [`re_anchors_phase4_gameplay.json`](../re_data/re_anchors_phase4_gameplay.json)）：

| 锚点符号 | 已验证地址 | 作用说明 |
| :--- | :--- | :--- |
| `.text` 代码段范围 | `0x80003100`..`0x801F6760` | 已验证 PowerPC 可执行代码区间 |
| `r13`（`SDA1` 基址） | `0x80340440` | 可读写小数据区基址，索引全局指针与状态标志 |
| `r2`（`SDA2` 基址） | `0x80350440` | 只读小数据区基址，存放浮点与常量字面值 |
| `g_sys` 指针 | `0x80338F90` | 指向主系统结构体（有效偏移 `+0x00A4..+0x1B8C`，最小跨度 `0x1B90`） |
| `g_sys_flags` | `0x80338F94` | `0x2000` 快速跳转标题；`0x08000000`（掩码 `0x28000000`）触发软复位 |
| `g_gx_fifo_buf` / `g_gx_fifo_obj` | `0x80338FA4` / `0x80338FA8` | GX 命令 FIFO 环形缓冲区及对象指针 |
| `g_card_work_ptr` | `0x80338EE0` | 记忆卡工作区指针（`data/card.dat` 解包后清零） |
| `g_title_ctx` 指针 / BSS | `0x80339024` / `0x8030C9A0` | 664 字节标题/启动/难度选择有限状态机上下文 |
| `port0_pad`（`held`/`trig`/`rel`/`rep`） | `0x8026F7B4`..`0x8026F7C0` | 每帧由 `0x800F944C` 更新的 1P 手柄输入状态 |

## 3. 阶段 2 — 函数入口符号恢复

静态分析阶段将所有合法 `.text` 函数入口地址提取至 `re_data/vj_text_symbols.json`：

1. **调用图遍历**：从 DOL 入口及主循环 `0x800E1D58` 出发，追踪全部直接 `bl` 调用目标。
2. **序言/尾声边界识别**：按 4 字节 PowerPC 指令对齐扫描栈帧创建（`stwu r1, -N(r1)` / `mflr r0`）与返回点（`blr`）。
3. **纤程入口登记**：纳入协作式纤程调度器注册的入口点（如 `0x800E39B4` 注册的根纤程 `0x800E20A8` 及标题纤程 `0x8019E9F8`）。

仅真实函数入口可进入符号表，函数体内部的基本块偏移一律排除。

## 4. 阶段 3 — Dolphin SDK 指纹识别与跨区安全降级

通过结构化指令特征识别标准 Dolphin SDK 函数，并在不同地区版本间实现安全降级：

- **核心 OS / 视频 / 输入**：`OSInit`（`0x801BD6B8`）、`VIInit`（`0x801CD83C`）、`VIWaitForRetrace`（`0x801CDCEC`）、`VIGetRetraceCount`（`0x801CEBF4`）、`pad_poll_and_process`（`0x800F944C`）。
- **图形与字体边界**：严禁拦截 `GXInit()` 以保证原版 FIFO 初始化完整执行；保留 `OSGetFontTexel` 回调，并在 `C_MTXPerspective`（`0x80003E6C`）处注入真 `16:9` / `21:9` 宽屏相机纵横比。
- **跨区兼容（`GVFE08` / `GVFP08`）**：当检测到非 `GVFJ08` Rev 0 镜像时，自动关闭静态 `.text` 地址 Hook，安全降级为 SDK 指纹匹配与通用 GX 投影覆盖（`src/runtime/vj_region_compat.hpp`）。

## 5. 阶段 4 — 零非入口 HLE Hook 铁律（`DEC-010`、`DEC-011`）

`src/runtime/` 中所有 `case 0x80xxxxxx:` HLE 分派及 `VjDecompDispatchRegistry` 注册的提升处理器必须满足两项强制门禁：

1. **函数入口唯一性**：目标地址必须精确存在于 `re_data/vj_text_symbols.json` 的 `.text` 符号集合中；任何函数中段偏移都会在注册阶段被直接拒绝，并由 [`tools/ngc_audit.py`](../tools/ngc_audit.py) 在 CI 阶段拦截。
2. **锚点一致性交叉校验**：持续核对 `re_data/re_anchors_*.json`、`include/vj_game_adapter.hpp` 与 `src/decompiled/vj_decomp_abi_types.hpp` 中的地址与偏移定义，杜绝静默漂移。

## 6. 阶段 5 — 洁净室 C++20 逻辑提升与 ABI 纪律

`src/decompiled/` 下的洁净室玩法、战斗与关卡模块严格遵守 [PPC_LIFTED_ABI_SPEC.md](PPC_LIFTED_ABI_SPEC.md)：

- **显式大端内存视图**：小端 x86-64 宿主代码严禁对 `MEM1` 裸指针执行 `reinterpret_cast`，统一通过 `BeMtx34`、`BeMtx44`、`GSysView`（`+0x00A4..+0x1B8C`）与 `GTitleCtxView`（`0x8030C9A0`，664 字节）访问。
- **Gekko Paired-Singles 与 `GQR0..7`**：双单精度通道 `(ps0, ps1)` 与量化存取（`u8`/`u16`/`s8`/`s16`）执行安全饱和截断，避免 `NaN`/`Inf` 引发未定义行为。
- **主循环帧序一致性（`0x800E1D58`）**：严格复现每帧调度顺序：视口/裁剪初始化（`0x800E272C`）-> 手柄轮询（`0x800F944C`）-> 光盘/复位检查（`0x800E529C`）-> 纤程调度（`0x800E389C`）-> 音频序列更新（`0x80122FC0`）-> 场景渲染提交（`0x800E28E8`）-> 异步 DVD/ARAM 轮询（`0x8000B480`）-> 后处理（`0x800E2960`）-> XFB 交换呈现（`0x800E21D4`）-> 垂直同步节拍（`0x801CEBF4`）。

## 7. 阶段 6 — 锁步回归验证与 CI 门禁

1. **静态合规审计**：运行 `tools/ngc_audit.py --check-todos --check-launcher-static`，验证零版权资产、零硬编码本地盘符、零非入口 Hook 与 `DEC-004` 静态启动器规范。
2. **C++20 确定性单测**：以 MSVC `/std:c++20 /W4 /utf-8` 零警告编译全部核心单测，覆盖 Paired-Singles 运算、Vulkan 1.3 / D3D11 192B UBO 一致性、词典分页及洁净室状态机。
3. **`--mcp-stdio` 自动化回归**：无头回归运行器依次验证 `boot` -> 逐行扫描提示（`0x801A5390`）-> 标题交互态（`0x8030C9A0 == 0x05000000`）-> 难度选择（`0x06000000` 及 `g_sys+0xD4` 解锁位）-> 第一关 VFX（`g_sys+0xAB8`）与 `4:3`/`16:9`/`21:9` 正交投影边界断言。

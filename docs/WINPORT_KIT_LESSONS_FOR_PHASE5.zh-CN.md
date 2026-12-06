# Phase 5 技能演进包：`ngc-winport-kit` 跨项目工作流与避坑台账

[English](WINPORT_KIT_LESSONS_FOR_PHASE5.md) · [思源知识库草稿](SIYUAN_KB_DRAFT_GVFJ08.md) · [模板反哺清单](TEMPLATE_BACKPORT_CHECKLIST.md) · [决策台账](../DECISIONS.md) · [Agent 协作规范](../AGENTS.md)

> **目标**：系统沉淀《红侠乔伊：重燃》（`GVFJ08`）Wave 1–5 实战工程经验，为 `ngc-winport-kit` 与 `ngc-winport-template` v1.1 的后续 GameCube/Wii 静态重编译项目提供零返工基线。

## 1. 突破 Windows 8191 字符命令行上限的 MSVC 扩展方案

当静态重编译单元与运行时模块超过百余个 `.cpp`/`.obj` 文件时，直接向 `cl.exe` / `link.exe` 传递全部参数会触发 Windows `cmd.exe` 的 8191 字符命令行截断限制，引发 `LNK1181` 或链接对象缺失。

### `ngc-winport-template` 标准解法
1. **按子系统拆分为静态库（`.lib`）**：将核心模块归档为 `vj_runtime.lib`、`vj_gfx.lib`、`vj_l10n.lib`、`vj_decompiled.lib`、`vj_launcher.lib`、`vj_mcp.lib`，最终可执行文件仅链接固定数量的 `.lib`。
2. **响应文件驱动（`@vj_all.rsp`）**：将 `/std:c++20 /utf-8 /W4 /bigobj` 编译参数及全部目标文件路径写入 UTF-8 响应文件，通过 `@vj_all.rsp` 交给 `lib.exe` 与 `link.exe`。
3. **三方构建清单强同步**：通过 `tools/ci_local_verify.py --check-sync` 强制 `tests/vj/CMakeLists.txt`、`scripts/vj_build_windows.bat` 与 `.github/workflows/windows-build-and-release.yml` 保持零漂移。

---

## 2. 单模型重型无间断云端批处理（Gemini 4 Neon）

Wave 1–5 实践证明，过度拆碎微批次或长期开启常驻 Swarm 多代理会带来上下文割裂、合并冲突与额度损耗（详见 [`DECISIONS.md`](../DECISIONS.md) `DEC-028` 至 `DEC-031`）。

### 推荐云地协同契约
- **合理批容量**：每个 `workXX` 文件夹承载不超过 `10` 个参考文件（总计 `<= 100 MB`），附带完整 `00_TASK.txt` 清单与精确仓库相对路径 `EXPECTED OUTPUT`，避免将强耦合的 `.hpp`/`.cpp`/单元测试人为拆散。
- **连续无间断执行**：由单一强模型（`Gemini 4 Neon`）按波次连续执行多个重型批次，严格坚持先上传真实二进制 `OUT_resultXX.zip`、后上传纯文本 `00_DONE_REPORT.json`（`status: "DONE"`，严禁 `.gdoc`）。
- **自包含编译铁律**：每批代码仅允许 `#include` 随批附带头文件与 C++20 标准库，严禁假设兄弟批次已合入，确保本地合并零冲突。

---

## 3. `DEC-004` 零动效静态 Win32 启动器规范

桌面移植版启动器不需要定时器轮询动画、淡入淡出或半透明过渡；这些动效会引入闪屏、高分屏缩放错位与无头截图不稳定。

### 跨项目强制门禁
- **纯静态 Win32 + 双缓冲 GDI**：通过 `GetDpiForWindow` / `WM_DPICHANGED` 实现 1:1 物理像素渲染，仅保留静态四态配色切换（`Normal` / `Hover` / `Focused` / `Pressed`）、完整键盘导航（`Tab`/方向键/`Home`/`End`）与拖放 ISO 探测。
- **严禁调用清单**：`src/launcher/` 中禁止出现 `SetTimer`、`KillTimer`、`WM_TIMER`、`AnimateWindow`、`AlphaBlend`、`timeSetEvent`，且公开启动器 `.hpp` 头文件严禁 `#include <windows.h>`。
- **自动化拦截**：本地与 CI 均执行 `python tools/ngc_audit.py . --check-todos --check-launcher-static`。

---

## 4. MSVC `/W4` 与 Windows 运行时避坑台账

以下在 Wave 1–5 中定位并根除的高频缺陷须固化为 `ngc-winport-kit` 永久静态检查项：

| 缺陷类别 | 典型故障表现 | 净室标准修复方案 |
| :--- | :--- | :--- |
| **`VjSiPadController::poll_all()` 位掩码误用** | 将 4 位手柄端口活跃掩码当作端口数量导致多手柄计数错误 | 换算端口数量必须使用 `<bit>` 的 `std::popcount` |
| **MSVC C4996 不安全 CRT 调用** | `std::sscanf`、`std::strcpy`、`std::sprintf`、`fopen` 在 `/W4 /WX` 下编译失败 | 统一改用 `std::from_chars`、`std::strtoul`、`std::snprintf`、`std::ifstream` |
| **Windows 文件流锁冲突** | 未关闭 `std::ifstream`/`std::ofstream` 即调用 `std::filesystem::remove()` 导致 NTFS 删除失败 | 使用局部作用域 `{ ... }` 或显式 `.close()` 后再调用 `std::filesystem::remove(path, ec)` |
| **Win32 宏与 HLSL 保留字冲突** | 标识符命名为 `exception_code`/`min`/`max`/`near`/`far`/`interface` 或 HLSL 内含 `pass`/`in`/`out`/`sample` 导致编译报错 | 禁用上述保留名；`std::min`/`std::max` 写作 `(std::min)`/`(std::max)`；`alignas(64)` 结构体使用 `#ifdef _MSC_VER #pragma warning(push) #pragma warning(disable:4324)` 包裹 |
| **严禁 HLE 拦截 `GXInit()`（`DEC-019`）** | 跳过原生 `GXInit()` 导致 `__GXData` BP/CP/XF 寄存器头为 0，破坏 `CMODE0`/`ZMODE` | 始终走 PPC 路径执行原生 `GXInit()`，仅在 Write-Gather Pipe（`0xCC008000`）边界观测 |
| **协作纤程饥饿死锁（`OSReceiveMessage`）** | 单线程步进宿主中空队列阻塞导致异步 DVD/CARD 永久挂死 | 在阻塞分支内执行有界回调冲刷（`spin=256`）推进挂起的 DVD/CARD/OSAlarm 回调 |

---

## 5. 三语本地化与 `% <alpha>` Printf 安全陷阱

- **Printf 格式符陷阱**：英文词条中严禁出现 `%` 后紧跟空格加 ASCII 字母（如百分号后直接接 `to`/`for`），否则会被 printf 格式化安全扫描器误判为非法转换说明符；英文文本统一改写为 `percent`。
- **零重名键与 UTF-8 无 BOM**：所有增量补丁必须对照完整 `assets/locales/zh_CN.json` 核验零键名冲突、无 BOM、全角 CJK 标点以及每页 `<04>` 不超过 `160` 显示列。
- **幂等合入后测试**：Python 词典补丁单测统一采用幂等断言（`if key in base_entries: assert existing_txt == val["zh_CN"]`），确保补丁合入前后均可稳定通过。
- **严格反哺隔离**：向 `ngc-winport-template` 导出 Layer A/B 通用模块时，必须彻底排除 `include/vj_game_adapter.hpp`、`src/decompiled/`、`re_data/`、`assets/locales/` 以及 Capcom `.dat`/`.eff`/`.bkr` 解析器（详见 [模板反哺清单](TEMPLATE_BACKPORT_CHECKLIST.md)）。

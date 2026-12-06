# AGENTS.md — Viewtiful Joe (红侠乔伊) NGC 原生 Windows C++20 静态重编译移植工程

> **与 `ngc-winport-template` 共存说明**：若 `ngc-winport-template` 根目录已存在通用 `AGENTS.md`，请将本文件作为项目级增补规则合并，严禁覆盖模板原有的底层构建、`.gitignore`、`tools/ngc_audit.py` 与 `include/ngc_game_adapter.hpp` 骨架；项目专属工作区规则独立存放在 `.agents/rules/viewtiful-joe-core.md`，避免与模板规则文件冲突。

## 1. 核心目标与不可妥协不变量（防漂移锚点）

- **项目目标**：将任天堂 GameCube（NGC）版《红侠乔伊（Viewtiful Joe）》以原生 Windows C++20 静态重编译方式移植到 PC 端。程序本身是**纯净无版权资产的反编译运行前端**，直接加载用户放入项目根目录的合法 `.iso` / `.gcm` 镜像运行，并在 GitHub 上进行版本管理、CI 编译与发布。
- **版本与多语言策略**：
  - 优先适配内容最完整的日版《Viewtiful Joe: Revival》（`DOL-P-GVFJ`，含 Sweet Mode），同时在 `include/ngc_game_adapter.hpp` 中基于 GameID/Revision 自动识别实际放入的 ISO（兼容美版 NTSC-U / 欧版 PAL）。
  - 提取 FST 后先探测镜像内是否自带多语言文本表以解锁原生多语言支持，并在此基础上通过非侵入式高清文字覆层实现中文与多语言切换。
- **不可妥协的硬性不变量**：
  1. **零版权资产泄漏**：仓库、源码与 GitHub Actions 产出的发布包绝不包含 `.iso`、`.gcm`、`.dol`、`.rel`、BIOS、反编译伪代码原文或任何原版提取资产；必须持续通过 `tools/ngc_audit.py` 的零非入口 HLE 审计与版权资产检查。
  2. **严禁照抄旧游戏内存地址**：可依据 `REUSE_MATRIX.md` 从 `PN03` 复用通用引擎/渲染/启动器底座，但**严禁照抄旧游戏的 `0x80xxxxxx` 内存地址**；所有符号、地址与结构体必须从《红侠乔伊》实际镜像提取验证。
  3. **画质与真宽屏**：以 **Vulkan 1.3 作为唯一主力渲染后端**（`DEC-051`：Direct3D 11 暂时冻结停止迭代与发布门禁，保留既有代码基线，依照后续需要另行启用），支持多分辨率、锁帧、抗锯齿，以及 **3D 视锥真宽屏（非画面拉伸）+ 2D HUD / VFX 电影胶片遮罩（Slow / Mach Speed / Zoom）独立安全区钳位**，确保卡通渲染描边（Cel-Shading Outlines）无裁切穿帮。
  4. **漫画风非侵入式高清汉化**：界面与对话全汉化，字体风格贴近漫画字体，**字体配色与原版保持一致**，支持在启动器内切换语言与画质选项。
  5. **零动效静态启动器 UI**：先用图像引擎生成高保真静态视觉稿，再用原生 C++ 实现启动器界面；**严禁添加任何 UI 过渡动画或微动效**（保持静态清晰、高响应、易用）。
  6. **双 MCP 调试与逆向分工**：
     - **常驻轻量自调试 MCP**：游戏运行时内嵌 `--mcp-stdio`（及可选 `--headless`），负责启停/重启、帧步进、虚拟手柄输入注入、帧缓冲截图回传、大端内存/寄存器读写与 GX/文字覆层诊断。
     - **按需静态逆向辅助 MCP（REA）**：仅在排查疑难 PowerPC 函数（如 3D 投影矩阵、VFX 胶片遮罩、多语言/文本表解析、音频变体）时临时挂载本地 [morluto/rea](https://github.com/morluto/rea)（驱动本机 IDA Pro / Ghidra），禁止全天候常驻以免空耗 Google AI Pro 5 小时窗口上下文额度；REA 产出的证据与伪代码仅写入被 `.gitignore` 屏蔽的 `re_data/rea_evidence/`，严禁提交入库。
  7. **介绍视频素材沉淀**：在开发与 MCP 回归验证过程中，按阶段将高画质对比截图、静态启动器实拍及关键实机片段归档至 `media/showcase/`（含素材清单 `media/showcase/MANIFEST.md`，严禁混入原版 ROM/ISO），供最终制作项目介绍视频使用。

## 2. 开源参考策略与协议红线

- **自研优先原则**：尽量全部使用自有代码与 `ngc-winport-template` / `PN03` 复用底座；仅在遇到底层疑难卡点时使用以下外部项目，严禁直接复制不兼容许可证代码，引用前必须先核查目标仓库 LICENSE 并记入 `DECISIONS.md`：
  - [morluto/rea](https://github.com/morluto/rea)（**MIT 协议 · 按需静态逆向工具**）：本地 MCP 桥接本机 IDA/Ghidra 分析 `.dol`/`.rel` PPC 逻辑，仅疑难排查时挂载，分析产物严格隔离在 `re_data/rea_evidence/`。
  - [aharonahdoot/GXRuntime](https://github.com/aharonahdoot/GXRuntime)（仅作参考：PPC/GX 大端运行时与锁步验证思路）
  - [BlackLineInteractive/NWiiRecomp](https://github.com/BlackLineInteractive/NWiiRecomp)（仅作参考：`.dol`/`.rel` 静态重编译管线）
  - [encounter/aurora](https://github.com/encounter/aurora)（仅作参考：MIT 协议 GX 宽屏与纹理挂载设计）
  - [ExpansionPak/GCRecompiler](https://github.com/ExpansionPak/GCRecompiler)（仅作参考：GC ISO 静态重编译结构）
  - [drhelius/Geargrafx MCP_README.md](https://github.com/drhelius/Geargrafx/blob/main/MCP_README.md)（仅作参考：`--headless` 与 `--mcp-stdio` CLI 自调试协议设计）

## 3. 安全边界与外部访问白名单

- **默认目录红线**：未经用户明确许可，严禁读取、遍历或修改当前项目根目录之外的任何文件或系统目录。
- **用户显式授权白名单**（仅限以下范围，不得扩大）：
  1. **思源知识库（可读写）**：`00 · 知识库使用说明`（`20261019083247-e5hhrot`）与历史 NGC 移植索引（`20261115072023-m4s9fl5`）——开工时读取模式与教训，Phase 5 收尾时晋升/分叉新项目索引（保留反例、不覆盖旧条目）。
  2. **全局技能 `ngc-winport-kit`（可读；Phase 5 反哺或 `/learn` 时可写）**：共享跨项目 NGC 移植经验。
  3. **历史项目 `PN03`（仅只读）**：按 `REUSE_MATRIX.md` 抽离通用双后端渲染、真宽屏、GDI 覆层与启动器代码。
  4. **模板仓库 `ngc-winport-template`（仅 Phase 5 反哺时可写）**：将通用底层修复反哺回模板，写回前需确保无游戏专属硬编码。

## 4. 事件驱动防漂移规则（`DECISIONS.md`）

严禁凭空假设或漂移偏离核心目标，必须在以下 **4 个确切事件节点** 读写 `DECISIONS.md`：
1. **会话启动 / 接手任务时**：先完整读取 `AGENTS.md`、`.agents/rules/viewtiful-joe-core.md`、`DECISIONS.md` 和 `CHECKPOINT.md`。
2. **每个里程碑完成时**：将本阶段产生的架构、地址映射策略、渲染/汉化方案、协议核查或权衡决策追加写入 `DECISIONS.md`。
3. **修改架构、核心接口或技术栈前**：先核对 `DECISIONS.md` 是否存在冲突决策；如需推翻旧决策，须先征询用户同意，并将旧条目状态标记为 `Superseded` 后写入新决策编号。
4. **宣称任何里程碑或任务完成前**：逐条比对当前实现与 `AGENTS.md` 硬性不变量及 `DECISIONS.md`，在汇报中输出对齐自检结果。

## 5. 单主对话收口与网页端异步协同协议（替代常驻 Swarm · `DEC-028`）

随着独立模块编码、三语词库与工程文档已全部卸载至网页端 **Gemini Work 模式（`AGY_Work_Hub`）**，本地 AGY CLI **停止使用常驻多角色 Swarm**，统一在**单一主对话**内按需切换模型与推理强度完成收口（保留 `DEC-012` 的分目录模块化 `CMakeLists.txt` 架构，仅在出现超大范围只读检索时按需调用一次性 `research` 子代理）：

| 本地主对话阶段 | 推荐模型（AGY CLI） | 推理强度 | 适用任务 |
| :--- | :--- | :--- | :--- |
| **批合入、CI 校验与收尾** | **Gemini 4 Hydrogen** | Medium–High | 验收合入网页端 `resultXX`、运行 `vj_sync_build_manifests.py` / `ci_local_verify.py`、合并词典、文档与思源知识库整理、Phase 5 模板反哺 |
| **核心接线与实机调试** | **Gemini 4 Neon** | Medium–High | 将总控接入 `VjRuntimeHost` / `McpStdioServer` / `DualBackendHost`、`--mcp-stdio` Stage 1~7 实机回归、Vulkan/D3D11 常规对齐排查 |
| **极难底层卡点攻坚** | **Gemini 4 Carbon** *(备选：Claude Opus 5.5)* | High | 仅在出现难解 PPC 跳零、深层 `main.dol` / GX 状态机疑难卡点（配合按需 REA MCP）时临时切换；破局后切回 Neon/Hydrogen |

- **网页端统一模型与默认收口流水线（`DEC-050`）**：
  - 网页端 Work 模式统一使用 **Gemini 4 Neon（深度思考模式 / Deep Thinking Mode）** 执行全部批次，提示词开头须明确要求开启深度思考模式；
  - 每次云端结果回传后，默认执行标准三段式收口：**① 本地初验与构建清单注册**（校验 `00_DONE_REPORT.json`、`protected_files_touched=[]`、零版权/BOM/冲突，同步 CMake/`vj_build_windows.bat`/CI YAML 与词典补丁）→ **② 发送至本机 Codex CLI 进行深度 Debug 审核与修复**（审查逻辑/MSVC `/W4`/MCP 契约并跑通实机与全量 CI）→ **③ 复核终验并正式并入项目**（更新 `DECISIONS.md` 与 `CHECKPOINT.md`）。
- **主对话汇报与落盘要求**：每次里程碑收口或切换阶段时，由主对话统一执行冲突检查、更新 `DECISIONS.md` 与 `CHECKPOINT.md`，并确认 `git status` 无越界写入与版权文件残留（含 `re_data/rea_evidence/` 未被误追踪）；长会话注意适时使用 `/compact` 控制上下文体积。

## 6. 硬性完成标准（DoD）与停机条件

- **Definition of Done（缺一不可）**：
  1. CMake C++20 本地构建与 GitHub Actions 无版权 CI 流水线均零错误通过；
  2. `tools/ngc_audit.py` 零非入口 HLE 审计通过，且工作区零 `.iso`/`.gcm`/`.dol`/BIOS/REA 反编译伪代码版权资产泄漏；
  3. 通过内嵌 `--mcp-stdio` 自动拉起游戏完成端到端实测：零动效静态启动器正常 → 开机音频与标题画面正常 → 实机真宽屏（3D 扩展 + 2D/VFX 安全区无穿帮）→ 漫画风汉化文字配色与原版一致；
  4. 本阶段对应的介绍视频素材已按规范存入 `media/showcase/` 并登记至 `media/showcase/MANIFEST.md`；
  5. 严禁留 `TODO`、空桩、省略号或未验证代码。
- **停机条件**：仅在以下 3 种情况允许停机交回控制权：(1) 全部 DoD 逐条打勾并通过对齐自检；(2) 收到用户额度收尾信号并完成 `CHECKPOINT.md` 断点落盘；(3) 遇到明确的外部阻塞（缺镜像、硬件/驱动异常或需裁决的新需求冲突）并给出最小化决策选项。

## 7. 额度感知优雅收尾协议（`CHECKPOINT.md`）

当收到用户触发词（如 `准备收尾`、`额度不够了`、`保存进度`）或临近 5 小时额度窗口上限时：
1. 立即停止开启新任务，确保当前代码处于可编译或安全回滚状态（不留半截破坏性修改），并关闭临时挂载的 REA MCP；
2. 同步本轮架构/工程决策至 `DECISIONS.md`，同步已采集的视频素材清单至 `media/showcase/MANIFEST.md`；
3. 更新 `CHECKPOINT.md`（写明已完成项、精确停机断点、剩余待办及一句话恢复指令）；
4. 明确告知用户「已完成额度收尾，等待额度恢复后的继续指令」并停止。

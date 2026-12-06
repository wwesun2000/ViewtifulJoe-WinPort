# Project Decisions Log (DECISIONS.md)

## 使用规则
- 仅记录影响架构、需求范围、接口契约、开源选型与关键权衡的长期决策。
- 禁止删除历史记录；若旧决策被推翻，将其状态改为 `Superseded` 并链接新决策编号。
- 触发检查点：会话启动、里程碑完成、架构/接口变更前、宣称任务完成前。

## 决策记录

### DEC-001: 目标执行平台与共享技能体系
- **状态**: Accepted
- **背景与问题**: 上一个 NGC 移植项目（PN03）在桌面端 AGY 完成，本次希望切换至 CLI 端高效开发，同时持续沉淀跨项目的 NGC 移植经验。
- **选定方案**: 使用 **AGY CLI（Google Antigravity CLI）**，共享全局技能 `ngc-winport-kit`，并在 `ngc-winport-template` 复制改名后的新项目目录内开展开发；配置 4 角色 Swarm（Gemini 4 Carbon / Gemini 4 Neon / Gemini 4 Hydrogen）适配 Google AI Pro 订阅的 5 小时 + 每周额度窗口。
- **放弃的备选方案及原因**: 放弃切换至独立无历史经验的新工具链，避免丢弃已验证的 `ngc-winport-kit` 与思源知识库沉淀。
- **影响范围**: `AGENTS.md`、`.agents/rules/viewtiful-joe-core.md`、`AGY_STARTUP_PROMPT.md`

### DEC-002: 无版权资产纯前端架构与 GitHub CI 编译发布
- **状态**: Accepted
- **背景与问题**: 项目将在 GitHub 公开/托管管理并通过 GitHub Actions 自动编译发布，必须彻底杜绝任天堂/Capcom 版权资产进入代码仓库或发行包。
- **选定方案**: 程序采用原生 Windows C++20 静态重编译前端架构，仓库仅保存源码、适配卡、汉化外部字典/字体配置与 CI 脚本；用户本地将合法 `.iso`/`.gcm` 放入被 `.gitignore` 屏蔽的根目录后由 `IsoStreamReader` 直接加载运行。GitHub Actions 每次提交均执行 C++20 编译、`tools/ngc_audit.py` 零非入口 HLE 审计与版权资产扫描。
- **放弃的备选方案及原因**: 放弃在仓库内置解包资源或预编译游戏数据，规避版权风险。
- **影响范围**: `.gitignore`、`.github/workflows/`、`tools/ngc_audit.py`、`src/runtime/`

### DEC-003: 目标 ISO 区域版本与多语言解锁策略
- **状态**: Accepted
- **背景与问题**: 需确定内容最完整的《红侠乔伊》GameCube 版本，并支持比原版更广泛的语言切换。
- **选定方案**: 优先面向内容最全的日版《Viewtiful Joe: Revival》（`DOL-P-GVFJ`，含 Sweet Mode，原生 60Hz/480p 与英文配音）；同时在 `include/ngc_game_adapter.hpp` 中设计 GameID/Revision 自动指纹识别，兼容美版（NTSC-U）与欧版（PAL）。开机提取 FST 时先自动探测镜像内是否内置多语言文本表以直接解锁原生多语，再叠加非侵入式高清汉化覆层。
- **放弃的备选方案及原因**: 放弃将地址与文本硬编码绑定单一区域，避免换区 ISO 无法复用。
- **影响范围**: `include/ngc_game_adapter.hpp`、`re_data/`、`src/l10n/`

### DEC-004: 零动效静态漫画风启动器 UI
- **状态**: Accepted
- **背景与问题**: 上一项目中带动画效果的启动器 UI 实际体验不佳，维护成本高且操作响应拖沓。
- **选定方案**: 先通过图像引擎设计并定稿漫画风静态视觉方案（配色、排版、按钮状态图集），随后在原生 C++ 端实现与主程序一致的高响应静态启动器（支持分辨率、显示接口、锁帧、真宽屏、抗锯齿、语言切换），**严禁任何 UI 过渡动画或微动效**。
- **放弃的备选方案及原因**: 放弃带缓动/转场动画的 UI 方案。
- **影响范围**: `src/launcher/`、`docs/`

### DEC-005: 3D/2D 分离真宽屏与漫画风高清汉化覆层
- **状态**: Accepted
- **背景与问题**: 《红侠乔伊》重度依赖卡通渲染描边（Cel-Shading）与 VFX 电影胶片特效（Slow/Mach Speed/Zoom），简单拉伸会破坏画面观感且导致文字糊边。
- **选定方案**: 复用 `PN03` 双渲染后端（Vulkan 1.3 + D3D11），3D 视锥按目标宽高比真正扩展视野，2D HUD 与 VFX 胶片遮罩做独立安全区钳位；汉化采用非侵入式高清字体覆层，选用贴近漫画风格的字体并严格保持与原版一致的配色方案。
- **放弃的备选方案及原因**: 放弃 4:3 画面强制拉伸和侵入式篡改原版低清字库贴图。
- **影响范围**: `src/gfx/`、`src/l10n/`、`include/ngc_game_adapter.hpp`

### DEC-006: 内嵌式 AI 自调试 MCP 协议架构
- **状态**: Accepted
- **背景与问题**: CLI 端 AI 需要脱离人工点击，自主完成开机回归、画面诊断、真宽屏验证与汉化核对。
- **选定方案**: 参考 `drhelius/Geargrafx` 的 `--headless` / `--mcp-stdio` 模式，将调试 MCP 直接内嵌至游戏运行时，暴露最小闭环能力：启动/重启、帧步进、虚拟手柄输入注入、帧缓冲截图回传、大端内存/寄存器读写与 GX/文字覆层诊断。
- **放弃的备选方案及原因**: 放弃仅靠外部进程抓取窗口句柄的脆弱方案，避免无头/CI 环境无法自测。
- **影响范围**: `src/mcp/`、`src/runtime/`

### DEC-007: 外部开源仓库“仅作疑难参考”与严格协议审查
- **状态**: Accepted
- **背景与问题**: 社区存在若干 NGC 静态重编译与 GX 渲染项目，需明确使用边界以防代码污染与许可证冲突。
- **选定方案**: `aharonahdoot/GXRuntime`、`BlackLineInteractive/NWiiRecomp`、`encounter/aurora`、`ExpansionPak/GCRecompiler`、`drhelius/Geargrafx` 均定性为**仅作架构/模式参考**；开发以自有代码与 `ngc-winport-template`/`PN03` 为主，仅在遇到难题时查阅思路，严禁直接复制代码或引入不兼容开源协议。
- **放弃的备选方案及原因**: 放弃直接将第三方重编译运行时作为硬依赖替换现有自研底座。
- **影响范围**: 全仓库

### DEC-008: 开发过程自动沉淀介绍视频素材
- **状态**: Accepted
- **背景与问题**: 项目完工后需要制作高质量介绍视频，若到最后再补拍容易遗漏对比过程与关键里程碑画面。
- **选定方案**: 由 Tier 3 专员与内嵌 MCP 协同，在每个视觉/功能里程碑验收时自动采集高清对比截图（4:3 vs 真宽屏、原版 vs 漫画风汉化、静态启动器、VFX 战斗实机）及短片段清单，统一归档至 `media/showcase/` 并维护 `media/showcase/MANIFEST.md`。
- **放弃的备选方案及原因**: 放弃收尾时临时手动录屏补素材。
- **影响范围**: `media/showcase/`、`src/mcp/`、`docs/`

### DEC-009: 双 MCP 分工策略（按需启用 REA 静态逆向 + 常驻内嵌游戏调试 MCP）
- **状态**: Accepted
- **背景与问题**: 静态逆向分析《红侠乔伊》原版 `.dol`/`.rel`（如 3D 投影矩阵、VFX 遮罩与多语言文本表）需要反编译器辅助；但 [morluto/rea](https://github.com/morluto/rea) 暴露大量 MCP 工具定义，常驻挂载会加速消耗 Google AI Pro 5 小时窗口上下文额度，且 Windows 下 Ghidra 桥接仍偏实验性。
- **选定方案**: 采用双 MCP 分离模式：日常开发与实机回归仅常驻挂载轻量级**游戏内嵌 `--mcp-stdio`**；仅在排查疑难 PPC 函数时按需临时启用 **REA MCP**（MIT，优先对接本机 IDA Pro 或已验证的 Ghidra PowerPC 环境，若桥接异常则回退模板符号脚本），分析完成后立即卸载。REA 产出的证据与伪代码严格隔离在 `.gitignore` 屏蔽的 `re_data/rea_evidence/`，严禁提交入库。
- **放弃的备选方案及原因**: 放弃全天候常驻挂载 REA MCP（避免白烧 Pro 额度），也放弃完全不用 REA（保留对复杂 PPC 函数的证据链定位能力）。
- **影响范围**: `AGENTS.md`、`.agents/rules/viewtiful-joe-core.md`、`re_data/rea_evidence/`、`src/runtime/`


### DEC-010: 实测 ISO 指纹与“无符号表”逆向基线（Milestone 1 起点）
- **状态**: Accepted
- **背景与问题**: `tools/vj_iso_probe.py` 实测根目录 `ViewtifulJoe_Revival.iso`：GameID `GVFJ08`、Revision 0、bi2 区域 NTSC-J、Apploader `2002/09/05`、DOL 入口 `0x80003100`、`.text` 区间 `0x80003100..0x801F6760`（text0+text1，约 2.0 MB）、BSS `0x80258B00..0x803394F0`；FST 312 文件，**无任何 `.rel` 模块、无 `.map`/`.sym`/`.elf` 符号文件**（不同于 PN03 自带 `MEKA.sym`）；FST 路径层面未检出独立多语言目录/后缀（`/data/*.dat` 打包归档、`/voice/`、`/bgm/` 等）。
- **选定方案**: (1) 函数入口清单由本镜像 `main.dol` 自行推导：`bl` 直接调用目标 + 入口点 + 函数表/vtable 指针 + `blr` 后 `stwu r1,-N(r1)` 序言扫描，产出 `re_data/vj_text_symbols.json`（仅地址与长度，无字节）；(2) Dolphin SDK / CRI / Capcom 通用库函数**命名**通过与 PN03 已命名函数做“掩码重定位字段后的指令字节签名匹配”取得——只借用名字，地址一律取自本镜像；(3) 多语言探测下沉到 `/data/*.dat` 归档与 DOL 字符串表层面（M1 由 Recomp 角色完成结论）；(4) `tools/ngc_audit.py` 的 `--text-lo/--text-hi` 改由 `re_data/vj_dol_layout.json` / 适配卡读取，不再使用模板默认 `0x80180000`。
- **放弃的备选方案及原因**: 放弃从 PN03 复制任何 `0x80xxxxxx` 地址或符号表；放弃等待外部社区符号表。
- **影响范围**: `tools/`、`re_data/`、`include/ngc_game_adapter.hpp`、`src/runtime/`

### DEC-011: `re_data/` 默认全部本地化，仅白名单入库地址清单
- **状态**: Accepted
- **背景与问题**: 核心规则要求 `re_data/` 版权中间产物永不入库，但 CI 上的零非入口 HLE 审计需要函数入口清单。
- **选定方案**: `.gitignore` 屏蔽 `re_data/*`、`re_data/rea_evidence/`、`src/decompiled/`（提升后的机器生成 C++ 含大量原版逻辑直译，本地生成不入库），仅放行 `re_data/vj_text_symbols.json`（纯函数入口地址/长度事实清单，不含指令字节）。CI 中缺少 ISO 时，审计对入口清单与 `src/runtime/*.cpp` 的 `case 0x80......:` 做比对；提升代码在用户本地由 ISO 现场生成后再编译（发布包同样不携带提升代码中的原版数据常量）。
- **放弃的备选方案及原因**: 放弃将整个 `re_data/` 入库（含 FST/归档清单等衍生数据）；放弃 CI 中跳过 HLE 审计。
- **影响范围**: `.gitignore`、`tools/ngc_audit.py`、`.github/workflows/`、`re_data/`

### DEC-012: 按角色独占目录的模块化 CMake 与 Swarm 角色映射
- **状态**: Accepted
- **背景与问题**: 4 角色并行开发时根 `CMakeLists.txt` 由 Orchestrator 独占，需避免成为瓶颈或产生写冲突。
- **选定方案**: 根 `CMakeLists.txt` 仅保留模板 smoke 目标并 `add_subdirectory` 各角色目录（`src/runtime`、`src/mcp`、`src/gfx`、`src/l10n`、`src/launcher`、`tests/vj`），各角色在自己独占目录内维护子 `CMakeLists.txt`。每角色使用独立构建目录 `build/<role>/`。Swarm：Orchestrator = 本会话（用户已切换为 Claude Opus 5.5，AGENTS.md 列明的备选）；`runtime` = Gemini 4 Neon (High)；`gfx` = Gemini 4 Neon (High)；`audit` = Gemini 4 Hydrogen (Medium)，兼任交叉验证员。
- **放弃的备选方案及原因**: 放弃单一扁平 CMake 源列表（多人同时改同一文件）。
- **影响范围**: `CMakeLists.txt`、`src/*/CMakeLists.txt`、`tests/vj/`

### DEC-013: 思源知识库 MCP 离线时的降级读取
- **状态**: Accepted
- **背景与问题**: 会话启动时 `mcp_config.json` 中配置的思源 MCP（`http://127.0.0.1:16806/mcp`）连接被拒绝，无法读取 `20261019083247-e5hhrot` 与 `20261115072023-m4s9fl5`。
- **选定方案**: 不绕行、不探测其他本地端口；暂以已授权只读的 `ngc-winport-kit` 技能/参考与 PN03 仓库文档作为经验来源推进 M1，并在 `CHECKPOINT.md` 标记“思源读取待补”；用户启动思源后由 `audit` 角色补读并把差异教训回写 `DECISIONS.md`。
- **放弃的备选方案及原因**: 放弃直接读写思源数据目录文件（越权且可能破坏库一致性）。
- **影响范围**: `CHECKPOINT.md`、`docs/`


### DEC-014: 保留 `ngc_game_adapter.hpp` 原样，新建 `include/vj_game_adapter.hpp` 承载本作适配卡
- **状态**: Accepted
- **背景与问题**: `AGENTS.md` 禁止修改/覆盖模板原有的 `include/ngc_game_adapter.hpp` 骨架，但 `GVFJ08` 需要逐步填写 4 张适配卡及已验证的 SDK 入口锚点。
- **选定方案**: 保持 `include/ngc_game_adapter.hpp` 零改动；在 `include/vj_game_adapter.hpp` 中提供 `vj::make_gvfj08_adapter()`（填充 Card 4 `GVFJ08` `.text` 区间与 Card 3 `Dolphin_AX` 驱动类型）及 `vj::SdkAnchorMap`（所有地址均经 `re_data/vj_sdk_matches.json` 对 `GVFJ08` 实测匹配并受 `vj_text_symbols.json` 入口表校验，绝不从外部项目抄地址）。
- **放弃的备选方案及原因**: 放弃直接改动 `include/ngc_game_adapter.hpp`，确保与 `ngc-winport-template` 零冲突。
- **影响范围**: `include/vj_game_adapter.hpp`、`src/runtime/`、`src/gfx/`

### DEC-015: M1a/M1b 验证基线与本地双构建路径（CMake + `cl.exe` 回退）
- **状态**: Accepted
- **背景与问题**: (1) 本机 VS 2022 BuildTools 安装了 MSVC 编译器但未自带 `cmake.exe`，而 GitHub Actions `windows-2022` 使用 CMake；(2) `re_data/vj_m1a_analyze.py` 对 `GVFJ08` 实测提取 5,854 个 `.text` 函数入口与 829 个 SDK 签名匹配（确认 `Dolphin AX`/`AI`/`AR`/`DVD`/`VI`/`GX`/`PAD`/`CARD`/`hvqm4dec`）；(3) 调用 `image-generator` 生成启动器静态视觉稿时遇到 `gemini-3.1-flash-image` `503 MODEL_CAPACITY_EXHAUSTED`。
- **选定方案**: (1) CI 保持 CMake 路线，本机由 `audit` 补充 `scripts/vj_build_windows.bat`（优先 `cmake`，缺失时自动回退 `vcvars64.bat` + `cl.exe` + `link.exe`，与模板风格一致）；(2) M1a/M1b 实测全部通过：`ngc_template_smoke.exe`、`vj_tests.exe`、`vj_gfx_smoke.exe`（Vulkan 1.3 + D3D11 无头双后端各自生成 1992 色丰富像素帧）、`vj_port.exe --smoke-test`、`vj_port.exe --mcp-stdio`（`boot`→`step_frames`→`read_regs`→`gx_diag`→`screenshot` 实测打通）、`tools/ngc_audit.py . --check-todos`（5,854 入口零违规）、`tests/vj` 4/4 通过；(3) 启动器 C++ 实现继续严格冻结，待图像引擎容量恢复并出稿签字后再启动；(4) 立刻推进 M1c（补齐 `mtfsf`/`psq_*` 等 Gekko PPC 指令与 `OS/DVD/VI/GX/AX` 真实入口 HLE 闭环）。
- **放弃的备选方案及原因**: 放弃在本地强行跳过编译验证或绕过视觉稿签字直接写 `src/launcher/` C++ UI。
- **影响范围**: `scripts/`、`src/runtime/`、`src/gfx/`、`src/launcher/`、`CHECKPOINT.md`

### DEC-016: 网页端 Gemini Neon (Work 模式) 多批次离线协同工作流 (`web_handoff/`)
- **状态**: Accepted
- **背景与问题**: 大批量静态 PPC 逆向分析（3D/2D 投影与 VFX 遮罩锚点、`.dat`/LZS 解包逆向、内嵌文本表提取、独立算法参考与 L10n 字典）适合在网页端 Gemini Neon（Work 模式）以多批次方式分担本地 Pro CLI 额度。
- **选定方案**: 在项目根目录新建 `web_handoff/` 专用协同下级目录（已被 `.gitignore` 完全屏蔽，杜绝 `main.dol`/`.dat`/`.zip` 入库），按 `batch_XX/{outgoing/, incoming/, vj_web_batchXX.zip, PROMPT_batchXX.md}` 管理；每批发送包严格 `<= 10` 文件且 `<= 10 MB`，提示词内强制规定零版权、100% 合法入口地址、零 TODO 及自验证脚本 `verify_batchXX.py` 验收门槛，输出统一封装为 `vj_web_batchXX_result.zip` 回收至 `incoming/`。
- **放弃的备选方案及原因**: 放弃将待逆向二进制直接混入根目录或无结构散落交付（存在版权追踪风险且难以批次验收）。
- **影响范围**: `.gitignore`、`web_handoff/`、`CHECKPOINT.md`

### DEC-017: 网页端 Batch 01～06 验收合入与关键修正基线（M1d+）
- **状态**: Accepted
- **背景与问题**: Batch 01～06 揭示了多项直接决定 M1d→M2/M3/M4 稳定性的深层事实与缺陷：真实手柄触发地址为 `0x8026F7B4/0x8026F7B8`（非 `0x8027F7B8`）；`GVFJ08` `.dat` 为无压缩 MRAM+ARAM 双段容器、`*mes.eff` 为 44×368 CI4 TPL 图带；`VjGxFifo` `TexMtx` 2×4 误加 Z 列；`VjAudioAx` 缺 `waveOutWrite` 提交与 16.16 `src_ratio` 重采样；`VjPpcRuntime` Opcode 63 未同步 `ps0` 与 `NaN` 量化差异；`VjDolphinHle` 回调未保 `f0..f13`/16B 栈帧、`DVDReadAsyncPrio` 同步重入风险与 `AXAcquireVoice` 单调碰撞风险。
- **选定方案**: 在不破坏 M1d 首帧实机绕序的前提下，精确合入已通过 MSVC `/std:c++20 /W4` 与全部单测/审计的架构/算法修正与适配锚点（`vj_game_adapter.hpp`、3 组独立 C++20 单测、`vj_dat_eff_parser.hpp` / `vj_h4m_demux.hpp` / `vj_capcom_audio_bank.hpp`、5 件核心修复），并对 `PARITY-02`（Vulkan `-vh` 绕序）保留双端实拍复核门禁、对启动器保持零动效 UI 实现冻结（仅落盘 `vj_launcher_layout.hpp` 与 `launcher_layout_spec.json` 静态布局契约）。
- **放弃的备选方案及原因**: 放弃盲目回退已验证出字的 Vulkan `VK_FRONT_FACE_COUNTER_CLOCKWISE` 设置，避免 `m1d_f11` 退化为全黑。
- **影响范围**: `include/vj_game_adapter.hpp`、`src/runtime/`、`src/gfx/`、`src/l10n/`、`src/launcher/`、`assets/l10n/`、`tests/vj/`、`scripts/vj_build_windows.bat`

### DEC-018: Google Drive `result01`～`result07` 全量合入与双后端/启动器安全门禁
- **状态**: Accepted
- **背景与问题**: `AGY_Work_Hub/Viewtiful_Joe/result01`～`result07` 产出全量离线工程代码与单测。本机合入验收发现 4 处细节需修补：(1) `vj_vulkan_host.cpp` 动态管线回调粘贴残留与 `batch_pipe` 漏声明；(2) `vj_d3d11_host.cpp` HLSL 内 `bool pass` 触发 `fxc` 保留字编译失败；(3) `test_hle_card_and_threads.cpp` 与 `test_l10n_overlay_and_locales.cpp` 存在模拟 API / 沙盒工作路径偏差及 `vj_dolphin_hle.cpp` 4 处 `std::fill` `C4244` 告警；(4) `vj_main.cpp` 的 `VJ_DESKTOP_AUTO_LAUNCHER 1` 会提前开启启动器弹窗。
- **选定方案**: 完成全量修补并合入全部 7 批产物；按用户确认的方案 1 将 `VJ_DESKTOP_AUTO_LAUNCHER` 默认置为 `0`（保持 `DEC-015` 静态视觉稿签字前默认不弹窗，仅支持 `--launcher` 手动调起）；保留 `VK_FRONT_FACE_COUNTER_CLOCKWISE` 实机出字设置；接入全部 10 个 C++20 单测可执行文件至 CMake、`vj_build_windows.bat` 与 CI YAML。
- **放弃的备选方案及原因**: 放弃直接开启 `VJ_DESKTOP_AUTO_LAUNCHER 1` 绕过视觉稿签字门禁。
- **影响范围**: 全仓 `src/`、`tests/vj/`、`assets/locales/`、`docs/`、`tools/`、`.github/workflows/`、`scripts/vj_build_windows.bat`、`CHECKPOINT.md`

### DEC-019: 移除 `GXInit()` HLE 拦截，恢复原生 `__GXData` BP 寄存器掩码与寄存器头初始化
- **状态**: Accepted
- **背景与问题**: M1d→M2 实机推进中发现 Stage 1 3D 渲染与标题 2D 图层被错误丢弃：`GXInit()` 被 HLE 拦截后跳过了原生 `__GXData` 对 `tevc[]`/`teva[]`/`tref[]`/`cmode0`/`zmode` 上位 BP 寄存器号（`0xC0`/`0xC1`/`0x28`/`0x41`/`0x40`）的初始化，导致后续原生 `GXSetTevColorIn`、`GXSetBlendMode`、`GXSetZMode` 全数写入 BP `0x00`（`GENMODE`）。
- **选定方案**: 从 `VjDolphinHle` 移除 `"GXInit"` HLE 分派（仅在 `GXCopyDisp` 置位 `gx_initialized_`），交由 GVFJ08 原生 PPC 代码执行 `GXInit()` 初始化 `__GXData`；清理 `VjGxFifoDecoder::handle_bp_reg` 对 `BP 0x30..0x3F` (`SU_SSIZE`/`SU_TSIZE`) 的陈旧自动覆写，使 `su_manual_enable_` 完全由 HLE `GXSetTexCoordScaleManually` 拥有，避免规范化 UV 被 `1/width` 压缩。
- **放弃的备选方案及原因**: 放弃在 HLE 桩中硬编码模拟全套 `__GXData` 偏移布局（易随游戏版本漂移且维护脆弱）。
- **影响范围**: `src/runtime/vj_dolphin_hle.cpp`、`src/runtime/vj_gx_fifo.cpp`

### DEC-020: 双渲染后端 (`Vulkan 1.3` / `D3D11`) 严格尊重 Flipper `CMODE0` 写入掩码与 `ZMODE` 比较函数
- **状态**: Accepted
- **背景与问题**: 实机抓取显示标题全屏清深度片（`cm0=0x104`, `zmod=0x1F`）与 Stage 1 背景清屏片（`ortho[12768]`）均携带 `color_update=0`、`alpha_update=0` 与 `z_func=GX_ALWAYS (7)`，若渲染后端忽略这 3 个字段将把纯色清屏片覆盖掉主画面。
- **选定方案**: 在 `vj::GXDrawBatch` 新增 `z_func`、`color_update`、`alpha_update` 并由 `VjGxFifoDecoder::handle_bp_reg` 精确解码；Vulkan 1.3 通过扩展动态管线键位设置 `colorWriteMask` 与 `depthCompareOp`，Direct3D 11 通过 `get_or_create_d3d11_depth_state`（含 `D3D11_COLOR_WRITE_ENABLE` 与完整 `D3D11_COMPARISON_FUNC`）实现双端完全对等。
- **放弃的备选方案及原因**: 放弃按批次元数据猜谜式剔除大矩形 DrawCall（会误伤正当 UI 遮罩与电影胶片边框）。
- **影响范围**: `src/gfx/vj_gx_types.hpp`、`src/runtime/vj_gx_fifo.hpp`、`src/runtime/vj_gx_fifo.cpp`、`src/gfx/vj_vulkan_host.cpp`、`src/gfx/vj_d3d11_host.cpp`

### DEC-021: 实机 `OverlayTextTracker` 接入与 GVFJ08 多语言菜单/逐行扫描高清汉化
- **状态**: Accepted
- **背景与问题**: 原先 `VjRuntimeHost` 未接入 `OverlayTextTracker` 与 `OSGetFontTexel` 文本观测，无法在逐行扫描提示（Shift-JIS `0x8376...`）、标题菜单与关卡载入时触发非侵入式高清简中覆层。
- **选定方案**: 为 `VjDolphinHle` 增加 `OSGetFontTexel` Shift-JIS 字符行缓冲回调（`FontDrawCallback`），在 `VjRuntimeHost::append_l10n_overlays` 中联动 `assets/locales/zh_CN.json`、`OverlayTextTracker` 安全区钳位与 `0x8030C9A0` (`g_ctx`) 菜单状态；通过实机调整行距（`+38px`）与 `NEW GAME`/`LOAD GAME`/`OPTION` 侧栏坐标（`x=384`）消除文字叠压并保留红/银/白/金/青原版漫画配色；在 `vj_main.cpp` 开放 `--lang <zh-CN|ja-JP|en-US>` 参数，并在启动器静态视觉稿（`media/showcase/m1_launcher_mockup.jpg`）待签字前保持 `VJ_DESKTOP_AUTO_LAUNCHER 0`。
- **放弃的备选方案及原因**: 放弃静态全局硬写死整屏文本或把中文直接盖在菜单英文美术字正上方。
- **影响范围**: `src/runtime/vj_dolphin_hle.hpp/.cpp`、`src/runtime/vj_runtime_host.hpp/.cpp`、`src/runtime/vj_main.cpp`、`src/runtime/CMakeLists.txt`、`assets/locales/zh_CN.json`、`media/showcase/`、`tools/vj_mcp_regression.py`

### DEC-022: 启动器签字启用、`3D 镜头真宽屏 + FMV/UI 遮罩` 原则与 L10n 作用域收束
- **状态**: Accepted
- **背景与问题**: 用户完成 Phase 2 验收后正式明确三项设计红线：(1) 签字批准静态启动器视觉稿；(2) 允许使用胶片/黑边遮罩填补预渲染影片（FMV）和固定比例界面空白，但**游戏画面与实时 3D 过场必须通过修改镜头投影矩阵大小实现真宽屏**，严禁拉伸；(3) 汉化应集中于剧情、对白、系统提示及功能菜单，不刻意汉化开始画面这类艺术建模字体；并准备新一轮云端协同批次。
- **选定方案**:
  1. 在 `vj_main.cpp` 启用 `VJ_DESKTOP_AUTO_LAUNCHER 1`，在 `vj_launcher_window.hpp/.cpp` 新增 `--dump-launcher <path>` 离屏导出并实拍验证 `960x600` 桌面启动器（`SC-M2-02`）；
  2. 在 `VjRuntimeHost::append_l10n_overlays` 移除 `0x05000000` (`NEW GAME`/`LOAD GAME`/`OPTION`) 与 `0x06030000` (`KIDS`/`ADULT`) 开始艺术字硬覆盖，专注 `OSGetFontTexel` 实机文本流与剧情/对白/功能菜单；
  3. 确立 `work08`~`work15` 阶段性云端任务矩阵（8 批次，存放于 `G:\My Drive\AGY_Work_Hub\Viewtiful_Joe\work08..work15`），重点攻关 3D 镜头真宽屏 vs FMV 遮罩、剧情/菜单汉化拓展、GVFJ08 PPC 指令普查、H4M 播放器、Slow/Mach 手柄扳机、AX/ADPCM 音频与跨区模板反哺。
- **放弃的备选方案及原因**: 放弃用画面拉伸冒充宽屏或强行覆盖标题艺术 Logo。
- **影响范围**: `src/runtime/vj_main.cpp`、`src/launcher/vj_launcher_window.hpp/.cpp`、`src/runtime/vj_runtime_host.cpp`、`media/showcase/`、`DECISIONS.md`、`CHECKPOINT.md`、`G:\My Drive\AGY_Work_Hub\Viewtiful_Joe\work08..work15`

### DEC-023: 合入 `result08`～`result15` 全套离线成果并投递收官云端波次 `work16`～`work26`
- **状态**: Accepted
- **背景与问题**: `result08`～`result15` 全部高分通过，合入时检验发现：(1) `result08` 完整保留了本地 `CMODE0`/`ZMODE`/`SU_SSIZE` 修复并新增自定义 3D `MTX44` 拓宽与 4:3 FMV/界面遮罩隔离；(2) `result09` 将三语字典扩至 63 词条但覆写了 Phase 2 实机逐行扫描 Shift-JIS 全角键，`test_l10n_overlay_and_locales.cpp` 存在云端 `work09_repo/` 相对路径；(3) `test_input_mapper` 需链接 `winmm.lib`；(4) 用户要求继续最大化准备云端任务，直至无任何剩余可剥离的网页辅助任务。
- **选定方案**:
  1. 合入全套 31 份 `result08`～`result15` 文件（保活合并 Phase 2 全部实机 Shift-JIS 键至 83/76/76 词条、修复路径与 `winmm.lib`、`C4996` 零告警），接入 CMake、`vj_build_windows.bat` 与 GitHub Actions CI（共 17 个零告警 C++20 验证/测试目标），并全部实测通过；
  2. 一次性穷尽所有剩余可离线剥离工程与文档，原子投递终极收官波次 `work16`～`work26`（11 批次：`D3D11`/`Vulkan 1.3` VFX 描边与 EFB 回读、`DolphinHLE` 与 `VjRuntimeHost` 全模块合入、`.bin`/`.mt2`/`.tpl`、独立 11 格式 GX 纹理解码器、`Launcher` 三语拖放、MCP/审计工具升级、150+ 三语词库与校验器、GVFJ08 关卡主循环 RE 地图、以及终审 README/本地 CI 镜像器/视频分镜脚本）；本批合入后将彻底不再需要网页端辅助任务。
- **放弃的备选方案及原因**: 放弃直接覆盖 `assets/locales/*.json` 而丢失已实拍验证的逐行扫描 Shift-JIS 拦截键。
- **影响范围**: 全仓 `src/`、`tests/vj/`、`assets/locales/`、`docs/`、`scripts/vj_build_windows.bat`、`.github/workflows/windows-build-and-release.yml`、`G:\My Drive\AGY_Work_Hub\Viewtiful_Joe\work16..work26`

### DEC-024: 合入 `result16`～`result26`、定位修复 Stage 1 第 3259 帧 `blrl` 卡点并发布 32 个云端协同批次 (`work27`～`work58`)
- **状态**: Accepted
- **背景与问题**:
  1. 云端批次 `result16`～`result26` 合入本地后，需完成全仓基线验证；
  2. 实机推进至 Stage 1 第 3259 帧时在 `0x800D3AE0` -> `0x800D3BEC` 触发 `blrl` 跳零（`pc=0x00000000`）中止：经反汇编与实机内存探针排查，`0x800E389C` (`fiber_scheduler_tick`) 唤醒工作纤程 `0x802C2510`（入口 `0x800E3988`）后在 `0x801C13C8` 调用阻塞式 `OSReceiveMessage(0x802C6EA0, &msg, OS_MESSAGE_BLOCK=1)`，而 `VjDolphinHle` 原阻塞自旋上限仅 16 轮且未冲刷 `pending_dvd_callbacks_`，导致 `0x802C2510` 在 `0x8011C4A0` 初始化 `#393` 号对象（`OBJ_06E8 @ 0x807706E8`）时中途返回，`+0xC4` 虚表仍为 `0`；
  3. 用户要求将剩余全部卡点与待完成工作拆分为至少 30 个云端任务发布至网盘供网页端执行，并在布局完成后暂停。
- **选定方案**:
  1. `tools/ci_local_verify.py` 实测 **25/25** 全绿通过（含 `ngc_audit.py` 5,854 入口 0 违规、`validate_locales.py` 三语 173 对称词条、Python `unittest` 7/7、`vj_port.exe --smoke-test --headless` 与 20 个 Release C++20 测试/冒烟目标），`tools/vj_mcp_regression.py` 完整 ISO 回归通过（`frame_count=505`）；
  2. 修改 `src/runtime/vj_dolphin_hle.cpp` 阻塞式 `OSReceiveMessage` 分支，将协作调度自旋上限扩至 `256` 轮并在循环内冲刷 `pending_dvd_callbacks_`，仅在队列非空或纤程与 DVD 回调均耗尽时退出；重编译并验证 `test_hle_card_and_threads.exe`、`test_runtime_phase3_integration.exe`（`passed=19 failed=0`）、`vj_port.exe --smoke-test --headless` 全过，且 Stage 1 实机探针跨越 `f=3259` 推进至 `f=3897`（`dvd=194`、`gxd=4919222`、`gxt=13688544`、`vfx=0x00200300`、`fovy=30.00`）；
  3. 按 `G:\My Drive\AGY_Work_Hub\00_AGY_INIT_PROMPT.md` 规范，将剩余卡点修复、双后端 VFX/宽高比对等、11 格式纹理解码、Stage 1~7 三语词典扩充、静态启动器/无障碍强化、MCP 实机诊断工具、CI/审计加固及 Phase 5 模板反哺/文档终审共拆分为 **32 个独立批次（`work27`～`work58`）** 发布至 `G:\My Drive\AGY_Work_Hub\Viewtiful_Joe\`，布局验证后暂停等待网页端回传。
- **放弃的备选方案及原因**: 放弃绕过 `0x800D3BEC` 空虚表的局部打补丁做法（会掩盖底层协作纤程与异步 DVD 回调未同步的真实根因）。
- **影响范围**: `src/runtime/vj_dolphin_hle.cpp`、`DECISIONS.md`、`CHECKPOINT.md`、`G:\My Drive\AGY_Work_Hub\Viewtiful_Joe\work27..work58`

### DEC-025: 验收合入 `result27`～`result58`、推进双后端 `--stage1-vfx` 实机验证、将翻译模型切为 Hydrogen 并发布 `work59`～`work94`
- **状态**: Accepted
- **背景与问题**:
  1. 云端 32 批成果 `result27`～`result58` 全部返回 `DONE`（零 `.gdoc`、零重名文件、零版权资产），需审校、补齐构建接入并完成全套 CI 与实机 Stage 1 验证；
  2. 合入后需继续推进双后端 Stage 1 VFX 回归与演示素材归档；
  3. 用户明确指示后续准备 **30 批以上** 不局限当前范围的大体量云端任务（含大块独立 C++20 模块编写），并将全部 **翻译/本地化任务** 切换为 **Gemini 4 Hydrogen** 模型。
- **选定方案**:
  1. **审校合并与测试修复**：校验 `r27` 完整保留了阻塞 `OSReceiveMessage` 256 轮 + `pending_dvd_callbacks_` 冲刷修复、`r41` 保留了全部 173 旧词条并扩至 269 条、`r47` 严格零定时器/零动效；随后通过 `scripts/merge_locale_patch.py` 合入 `r42` 增量补丁使三语字典升至 **365 对称词条**；将 `vj_card_memcard.cpp` 与新单测接入 `CMakeLists.txt`、`vj_build_windows.bat` 及 CI YAML；修复 `tests/vj/test_launcher_config.cpp` 中因 `std::ifstream` 未关闭即删除 BMP 导致的 Windows `0xC0000409` 异常，重编译后 `tools/ci_local_verify.py --check-sync` **28/28 全绿**（21/21/21 构建同步、`ngc_audit` 5,854+73 条目 0 违规、`validate_locales` 365/365/365）；
  2. **Stage 1 VFX 双后端实机与素材沉淀**：运行 `tools/vj_mcp_regression.py --stage1-vfx --backend vulkan|d3d11 --aspect 16:9` 均通过（16 个 MCP 工具含 `runtime_diag`、`ortho_bounds_check` 与 Stage 1 Slow/Mach/Zoom 探针），并借助 `tools/vj_showcase_capture.py` 归档 `media/showcase/m1_xfb_boot_smoke.png`（更新 `MANIFEST.md` 为 `Captured`）及双后端对比图 `media/showcase/m3_stage1_vfx_parity.png`；
  3. **模型分工与 36 批大体量云端布局**：更新 `AGENTS.md` 明确将汉化/本地化任务指派给 **Gemini 4 Hydrogen**；在 `G:\My Drive\AGY_Work_Hub\Viewtiful_Joe\work59`～`work94` 发布 **36 个独立云端批次**（C++20 PPC 反汇编/基本块缓存/GX 状态机/VI-EXI-SI/`.rel` 加载/VFS/编解码/ARAM/存档/TAS、TEV-HLSL/VFX 遮罩/Cel 描边/HD 纹理包/帧步调/漫画字库图集、WASAPI/重采样/64 声道混音、4 批 Hydrogen Stage 1~7 全量字典扩充 + 振假名清理 + 术语检查、映射/金手指/MCP 观察点与 GX 剖析/遥测/崩溃捕获、以及工具链与双语深度文档）。
- **放弃的备选方案及原因**: 放弃直接覆写或混用未拆分的单大包（易触发网页端 250 KB/10 文件上限）。
- **影响范围**: 全仓 `src/`、`tests/vj/`、`assets/locales/`、`tools/`、`docs/`、`media/showcase/`、`AGENTS.md`、`DECISIONS.md`、`CHECKPOINT.md`、`G:\My Drive\AGY_Work_Hub\Viewtiful_Joe\work59..work94`

### DEC-026: 全量验收合入 `result59`～`result94`（54/54 全绿、748 三语词条）并开启方案 A `Viewtiful_Joe_Wave2`（`work01`～`work36`）
- **状态**: Accepted
- **背景与问题**:
  1. 云端 36 批成果 `result59`～`result94` 全部返回 `DONE`（0 `.gdoc`、0 阻塞、98 个无重名文件）；
  2. 合入过程中需解决 3 处局部兼容细节：(a) `scripts/merge_locale_patch.py` 允许 `GVFJ08` 合法 `<04>` 分页控制码；(b) `assets/locales/zh_CN.json` 中 `CHAR_CAPTAIN_BLUE` 按 `vj_locale_glossary_lint.py` 规范统一为 `"蓝队长（Captain Blue）"`，并兼容补丁单测在合并后的一致性校验；(c) 解决 MSVC `<excpt.h>` 宏 `#define exception_code _exception_code` 与 `VjCrashDumpHandler` 成员名冲突、3 处 `/W4` 小告警（`C4996`/`C4244`/`C4324`），以及将 `tests/vj/CMakeLists.txt` 显式展开为独立 `add_executable` 以通过三端清单对齐；
  3. 用户确认采用方案 A：不在原目录凑满 `work99`，直接启用独立目录 `G:\My Drive\AGY_Work_Hub\Viewtiful_Joe_Wave2\` 从 `work01` 起开启第二波（36 批），并将在项目收尾后总结 Skill 改进经验。
- **选定方案**:
  1. 合并 `result59`～`result94` 全部 98 文件与 4 批 Hydrogen 词库补丁（`zh_CN`/`en_US`/`ja_JP` 齐步增至 **748 词条**），完成上述 MSVC `/W4` 与 Windows 兼容修复并接入 CMake、`vj_build_windows.bat`、CI YAML；
  2. 执行 `scripts/vj_build_windows.bat`（0 警告 0 错误）与 `tools/ci_local_verify.py --check-sync`：**54/54 PASSED**（`build_manifest_sync` `47/47/47`、`ngc_audit` 5,854+73 锚点 0 违规、`validate_locales` 748/748/748、全部 Python `unittest`、全部 47 个 Release 单测可执行文件全绿），`tools/vj_locale_glossary_lint.py --patches-dir _none` 返回 `0 errors, 0 warnings`；
  3. 按方案 A 在 `G:\My Drive\AGY_Work_Hub\Viewtiful_Joe_Wave2\` 发布 **36 批 Wave 2 任务（`work01`～`work36`）**，全数在 `00_TASK.txt` 内前置嵌入 MSVC `/W4` 与 Windows 文件锁防雷规范，涵盖：12 批已交付模块集成总桥与 E2E、10 批 `src/decompiled/` 干净静态重编译行为核心、8 批 **Hydrogen** 专项（敌役图鉴/章节回顾/无障碍三语 + 振假名呼号器 + 视频解说/FAQ/兼容性指南）与 6 批 AGY 省额度自动化工程（含 `vj_sync_build_manifests.py` 与跨游戏脚手架）。
- **放弃的备选方案及原因**: 放弃在 `Viewtiful_Joe/` 强行扩展到 `work100`（规避两位数正则与字典序错位风险）；放弃用 `foreach` 语法藏匿 `tests/vj/CMakeLists.txt` 测试目标（破坏 CI 三端静态解析对齐）。
- **影响范围**: 全仓 `src/`、`tests/vj/`、`assets/locales/`、`scripts/merge_locale_patch.py`、`scripts/vj_build_windows.bat`、`.github/workflows/windows-build-and-release.yml`、`DECISIONS.md`、`CHECKPOINT.md`、`G:\My Drive\AGY_Work_Hub\Viewtiful_Joe_Wave2\work01..work36`

### DEC-027: Wave 2 (`result01`～`result36`) 77/77 全绿合入与 Wave 3 (`work01`～`work20`) 投递
- **状态**: Accepted
- **背景与问题**:
  1. `Viewtiful_Joe_Wave2` 36 批成果全部返回 `DONE`（93 个全新文件、0 覆盖、0 冲突），但合入审校发现 5 处局部兼容问题：(a) `.gitignore` 整目录屏蔽 `src/decompiled/` 会导致 GitHub CI 缺席 `vj_decomp_*` 干净核心模块；(b) 3 处单测含合成盘符负向用例须标 `ngc-audit: allow-drive-path`；(c) `vj_l10n.cpp` `parse_entry_object` 未解析 `"scope"` 且 `VjL10nPipeline` 把 `DictionaryStore::lookup_entry_text` 透传回退误判为命中；(d) `test_gfx_postprocess_pipeline.cpp` 模拟时钟未将 `spin_headroom_ns` 置 `0` 导致自旋超时；(e) `test_mcp_extended_dispatcher.cpp` 预期键名 `"total_frames"` 与实际 `"total_frames_recorded"` 不符，且 3 个 `test_locale_patch_w2_*.py` 误查 `"zh_CN"` 而非 `"text"`。
  2. 合入后需准备下一阶段远程协同波次（Wave 3），聚焦模块生产态协同总控、全量 Hydrogen 补齐（Pause/MemCard/Six Majin/Sweet Mode/SFX 呼号）、模板反哺导出器与 Phase 5 终审自动化。
- **选定方案**:
  1. 精准放行 `.gitignore` 中的 `src/decompiled/CMakeLists.txt` 与 `vj_decomp_*.hpp/.cpp`（保持机器提升产物仍屏蔽），新增 `src/decompiled/CMakeLists.txt` 与各子模块 CMake 清单接入；修复上述全部 5 类缺陷并通过 `merge_locale_patch.py` 合入 280 条词条至 **1,028 对称三语词条**；
  2. 运行 `vj_sync_build_manifests.py --apply` 并修正 `vj_build_windows.bat` 链接清单与位置后完成全量 MSVC `/std:c++20 /W4` 零警告编译，`ci_local_verify.py --check-sync` **77/77 PASSED**（`70/70/70` 三端对齐、`ngc_audit` 5,854+73 锚点 0 违规、`validate_locales` 1,028/1,028/1,028），Vulkan 1.3 / D3D11 双后端 `--stage1-vfx` 实机回归均通过；
  3. 在 `G:\My Drive\AGY_Work_Hub\Viewtiful_Joe_Wave3\` 原子投递 **20 批 Wave 3 任务（`work01`～`work20`）**：`work01`～`work10` 为运行时/MCP/GFX/L10n/Decomp/Launcher/VFS/Audio-VFX/Savestate 生产级协同总控与 E2E，`work11`～`work15` 固定由 **Gemini 4 Hydrogen** 完成 +288 条三语补丁与漫画 SFX/术语 QA，`work16`～`work20` 完成 Phase 5 模板反哺导出器、文档一致性审计、CI 产物冒烟、无 ISO 模拟阶段回归及发布清单。
- **放弃的备选方案及原因**: 放弃绕过 `DictionaryStore` 语义直接改写 `test_l10n_pipeline.cpp` 断言（会掩盖真实 `scope` 丢失与 `StylizedArtSkip` 失效缺陷）。
- **影响范围**: `.gitignore`、`CMakeLists.txt`、`src/*/CMakeLists.txt`、`src/l10n/`、`tests/vj/`、`assets/locales/`、`scripts/vj_build_windows.bat`、`.github/workflows/windows-build-and-release.yml`、`DECISIONS.md`、`CHECKPOINT.md`、`G:\My Drive\AGY_Work_Hub\Viewtiful_Joe_Wave3\work01..work20`

### DEC-028: 取消常驻 Swarm 模式，切换为“单主对话串行收口 + 网页端异步协同”
- **状态**: Accepted
- **背景与问题**: 大块独立编码、三语本地化与工程文档已全面卸载至网页端 `AGY_Work_Hub` 独立额度池；本地剩余工作高度集中于批审校合入、`VjRuntimeHost`/`McpStdioServer`/`DualBackendHost` 强耦合接线、`--mcp-stdio` 实机推进与 Phase 5 收尾，继续维持 4 角色常驻 Swarm 会产生 3～4 倍冗余上下文开销与跨角色接口/构建锁摩擦。
- **选定方案**: 正式取消本地常驻 4 角色 Swarm，保留 `DEC-012` 分目录模块化 `CMakeLists.txt` 结构；本地统一采用**单一主对话**按阶段切模型/推理强度执行（批合入/CI/文档/收尾用 **Gemini 4 Hydrogen Medium–High**，核心接线与实机回归用 **Gemini 4 Neon Medium–High**，仅遇极难 PPC/GX 底层卡点临时切 **Gemini 4 Carbon High**），超大只读检索仅按需触发一次性子代理。
- **放弃的备选方案及原因**: 放弃继续常驻开启多角色 Swarm（在收口阶段徒增 Pro 额度消耗并引发跨目录修改协调成本）。
- **影响范围**: `AGENTS.md`、`DECISIONS.md`、`CHECKPOINT.md`

### DEC-029: Wave 3 (`result01`～`result20`) 87/87 全绿合入与同波次追加 50 批 (`work21`～`work70`)
- **状态**: Accepted
- **背景与问题**:
  1. `Viewtiful_Joe_Wave3` 首批 20 项结果 `result01`～`result20` 全部返回 `DONE`（47 个全新文件、0 覆盖、0 `.gdoc`、0 非入口挂钩），需审校合入并接入构建；
  2. 合入验证暴露 4 处局部细节：(a) `vj_live_overlay_coordinator.hpp` 中 4 字段 `OverlaySafeBox` 与 `vj_overlay_tracker.hpp` 既有 `vj::l10n::OverlaySafeBox` 冲突；(b) `vj_gfx_render_coordinator` 依赖 `vj_decompiled`、`vj_live_overlay_coordinator` 依赖 `vj_comic_font_atlas`，导致部分最小测试链接列表缺 `%DECOMP_OBJS%`/`%RT_OBJS%`；(c) `vj_mod_loader.cpp` 仅认 `"game_ids"`/`"fst_overrides"` 而未兼容单测使用的 `"supported_game_ids"`/`"explicit_overrides"`；(d) `test_decomp_gameplay_coordinator.cpp` 需穿行剧集内 Film Gate 并进入 `open_shop()` 后才可通关与换幕，3 份 `test_locale_patch_w3_*.py` 合并后仍断言 `assertNotIn`；
  3. 用户要求继续准备不少于 40 批的下阶段云端任务，且在总编号不超过 `70` 时保持在 `Viewtiful_Joe_Wave3` 内连续编号，不新建 Wave 4 目录。
- **选定方案**:
  1. 将 `vj_live_overlay_coordinator.hpp` 内冲突结构体更名为 `CoordinatorSafeBox`，在 `src/gfx/CMakeLists.txt` 链接 `vj_decompiled`，在 `scripts/vj_build_windows.bat` 将 `%DECOMP_OBJS%` 纳入 `%GFX_OBJS%` 并统一补齐受影响测试依赖；在 `vj_mod_loader.cpp` 同时兼容 `"game_ids"`/`"supported_game_ids"` 与 `"fst_overrides"`/`"explicit_overrides"`；补全 `test_decomp_gameplay_coordinator.cpp` 的 Film Gate 推演及 `test_locale_patch_w3_*.py` 合并后幂等校验；
  2. 合入 +288 条 Hydrogen 三语词条使 `zh_CN`/`en_US`/`ja_JP` 达到 **1,316/1,316/1,316 对称词条**（`vj_locale_glossary_lint` `4044` 条 `0` 错误 `0` 警告）；重编译 `/W4` 零警告零错误，`ci_local_verify.py --check-sync` **87/87 PASSED**（`build_manifest_sync` `80/80/80`、`ngc_audit` `passed: true`）；
  3. 在 `Viewtiful_Joe_Wave3` 原目录原子追加投递 **50 批任务 `work21`～`work70`**（编号上限 70，零新 Wave，134 个零重叠目标文件，覆盖 Dolphin OS/EXI/SI/PS/MMU/EFF/BKR/ADPCM/H4M/Card、Clean-Room Boss AI Act1/2、敌兵 AI、主角连招与变体、关卡机关、2.5D 碰撞、VFX 经济、SDK Math/Unlocks、GX EFB/Bump/真宽屏裁剪/TEV 缓存/Cel-AA/纹理哈希/电影半调/Pacing、TextSanitizer/气泡排版/热重载/排版引擎、静态启动器校验与 Mod 顺序、MCP 结构剖析与脚本驱动、4 批 Hydrogen Stage 1~7/Shop/错误三语补丁、全套校验/覆盖率脚本与双语深度文档）。
- **放弃的备选方案及原因**: 放弃另建 `Viewtiful_Joe_Wave4`（遵循用户“总编号 <= 70 不新增 Wave”指令，将 Wave 3 从 20 批扩展为完整 70 批）。
- **影响范围**: 全仓 `src/`、`tests/vj/`、`assets/locales/`、`assets/l10n/`、`docs/`、`tools/`、`scripts/vj_build_windows.bat`、`.github/workflows/windows-build-and-release.yml`、`DECISIONS.md`、`CHECKPOINT.md`、`G:\My Drive\AGY_Work_Hub\Viewtiful_Joe_Wave3\work21..work70`

### DEC-030: Wave 3 (`result21`～`result70`) 125/125 全绿合入与 Wave 4 三步 99 批 (`work01`～`work99`) 部署
- **状态**: Accepted
- **背景与问题**:
  1. `Viewtiful_Joe_Wave3` 剩余 50 批（`result21`～`result70`）全部返回 `DONE`（134 个全新零重叠文件、0 `.gdoc`、0 非入口挂钩），包含 40 个 C++20 模块+单测、4 批三语词库补丁（+368 条）、6 份工具+单测与 3 份双语工程文档；
  2. 合入审校暴露 3 处局部问题：(a) `vj_patch_w3_errors_help_labels.json` 中 `W3_HELP_BRIGHTNESS` 英文原文 `"200% for..."` 误触发 `validate_locales.py` 的空格 printf 占位符正则 `% f`；(b) `test_hle_abi_edge_matrix.cpp` 与 `test_runtime_host_coordinator_wiring.cpp` 未精准对齐既有 `Memory::write_u32`、`CombatFrameInput::pad_held`、`StageFsm::trigger_film_gate`、`StageClearMetrics`、`PurchaseResult::ok` 及 MCP 核心工具名 `"boot"`；(c) `scripts/vj_build_windows.bat` 须重排新建测试 `link` 行至 `exit /b 0` 前并补齐 `%RT_OBJS% %GFX_OBJS% %LNCH_OBJS% %WIN_LIBS%`；
  3. 用户指定在网页端统一使用 **Gemini 4 Neon** 执行全部批次（不再拆分其他网页模型），并建立新波次 `Viewtiful_Joe_Wave4` 准备 **99 批**（`work01`～`work99`），按「每次仅处理一个目录」机制拆成 **3 步（每步 33 批）**，降低人工介入次数。
- **选定方案**:
  1. 合入全量 134 文件并更新 6 个子模块 `CMakeLists.txt` 与 `vj_build_windows.bat`（同步 `vj_sync_build_manifests.py`），将 `W3_HELP_BRIGHTNESS` 改为 `"200% to suit your monitor."` 并合并 4 批词典使三语总计达 **1,684 / 1,684 / 1,684 对称词条**（`vj_locale_glossary_lint` `5148` 条 `0` 错误 `0` 警告）；修复两处测试调用名后，`scripts/vj_build_windows.bat` 全量编译零警告零错误，`ci_local_verify.py --check-sync` **125/125 PASSED**（`0` 失败、`0` 跳过）；
  2. 同步 `AGENTS.md` Section 5 确认网页端统一使用 **Gemini 4 Neon**；
  3. 在 `G:\My Drive\AGY_Work_Hub\Viewtiful_Joe_Wave4\` 原子部署 **99 批独立任务（`work01`～`work99`，258 个零重叠全新文件，单批上限 101.6 KB / <=9 文件，100% 自包含且全由 Neon 执行）**：**Step 1（`work01`～`work33`）** 深化 Gekko ALU/FPU/SSA-IR/x64 规划、Flipper GX DL/XF/CP/PE、DVD/Clock/OSContext/L1-Cache、AXAux/AXVPB/Synctrl、BNR/TPL/ISO/TAS/Savestate/H4M 与 MCP 断点/Trace/Draw/Stdio 捕获；**Step 2（`work34`～`work66`）** 补完 Stage 1~7 净室关卡逻辑/对象池/VFX 动画混合/存档编解码/过场与 Boss 多条血槽 HUD/音效路由、Vulkan 缓存/D3D11 状态池/光影矩阵/残影/LUT/PNG/RCAS/HDR、L10n GPU 批次与静态启动器 GPU/CARD/无障碍/DPI/引导向导模型；**Step 3（`work67`～`work99`）** 含 14 批三语词库扩充（+1,344 条冲击 3,028+ 总词条）、4 份字库预设/字幕轴/UI 静态色板 JSON、10 个 DevOps/RE 审计工具脚本及终章双语文档与全栈 CLI 测试。
- **放弃的备选方案及原因**: 放弃在 `work01..work99` 内引入跨批头文件相互依赖（必须保证每批独立针对当前仓库可编译，以便 3 步按单目录依次推进或三窗并行）。
- **影响范围**: 全仓 `src/`、`tests/vj/`、`assets/`、`docs/`、`tools/`、`AGENTS.md`、`DECISIONS.md`、`CHECKPOINT.md`、`G:\My Drive\AGY_Work_Hub\Viewtiful_Joe_Wave4\work01..work99`

### DEC-031: Wave 4 (`result01`～`result99`) 191/191 全绿合入与 Wave 5 重型无间断 99 批 (`work01`～`work99`) 部署
- **状态**: Accepted
- **背景与问题**:
  1. `Viewtiful_Joe_Wave4` 全部 99 批（`result01`～`result99`）返回 `DONE`（258 个全新零重叠文件、0 `.gdoc`、0 非入口挂钩、0 BOM/TODO），覆盖 66 个深度 C++20 模块与单测、14 批三语词库（+1,344 条）、4 份字库/字幕/UI JSON、11 个脚本工具及双语终章文档与 E2E 套件；
  2. 合入全量验证暴露 3 类局部兼容问题：(a) `test_wave4_step1_runtime_mcp_e2e.cpp` 在 `HoldPad` 释放手柄并步进 CRC 稳定帧后未重新注入 `slow_pad`、`ps_madds0` 误按 `a*b+c` 断言且 JSON 键名错写为 `"vfx_slow_active"`（实际 `VjMcpStructInspector` 输出 `"vfx_slow"`）；(b) `test_wave4_all_locales_lint_e2e.py` 误扫描旧格式参考模板 `locale_template.json`；(c) `test_wave4_full_toolchain_cli_e2e.py` 与工具脚本衔接失配（`vj_doc_consistency_audit.py` 使用位置参数且需豁免文档 `` `Z:/` `` 及将 `FINAL_DOC_AUDIT.md` 说明文改为无保留字、`vj_locale_glossary_lint.py` 已合并词库需传 `--patches-dir _none` 独立检查、`vj_template_backport_exporter.py` 需豁免 `0x80000000`/`0x80000200` 硬件基址与 `tests/` 合成 PC 且为 `vj_launcher_region_validator.cpp` 注释补标 `ngc-audit: allow-drive-path`）；
  3. 用户明确要求 Wave 5 继续新建 **99 个 works** 且提示词指示**不暂停、一直执行到全部完成**，同时允许将重型项目/长模块直接交给网页端 **Gemini 4 Neon**，只要确保单目录**不超过 10 个文件、总大小不超过 100 MB**，不得刻意拆碎大工程。
- **选定方案**:
  1. 合入全量 258 文件与 +1,344 词条补丁（`zh_CN`/`en_US`/`ja_JP` 齐步增至 **3,028 / 3,028 / 3,028 对称词条**，`vj_locale_glossary_lint --patches-dir _none` `9,180` 条 `0` 错误 `0` 警告）；完成全部 3 类测试与工具修复并跑通三端清单对齐（`184 / 184 / 184`）；
  2. `scripts/vj_build_windows.bat` 全量编译零错误（MSVC x64），`ci_local_verify.py --check-sync --json-out build/ci_wave4_merged.json` 返回 **191/191 PASSED**（含 `build_manifest_sync`、`ngc_audit` 5,854+73 锚点 0 违规、`validate_locales` 3,028 对称词条、Python `unittest` 235/235、`vj_port.exe --smoke-test --headless` 与 184/184 Release C++20 目标全绿）；
  3. 在 `G:\My Drive\AGY_Work_Hub\Viewtiful_Joe_Wave5\` 原子部署 **99 批全量连续任务（`work01`～`work99`，249 个零重叠目标文件，统一 Gemini 4 Neon 无间断执行，单批上限 10 文件 / 1.10 MB <= 100 MB 上限）**：完整囊括 14 批 Dolphin SDK `.o` 级净室重编译提升 + 5 批 GVFJ08 实机入口提升 + 1 批总账审计（`work01`～`work20`）、18 批重型宿主总线/双后端渲染/H4M/L10n/MCP/Zero-Motion 启动器总成适配器（`work21`～`work38`）、16 批全 7 关深度净室玩法与英雄能力模拟引擎（`work39`～`work54`）、+1,680 词条汉化与字体排版引擎（`work55`～`work74`），以及工具链闭环、E2E 压力测试、双语手册、依赖解耦规划与发布门禁（`work75`～`work99`）。
- **放弃的备选方案及原因**: 放弃将重型任务强行拆分为超过必要数量的碎片目录（严格遵循“不超过 10 文件 / 100 MB 即可整块交付网页端连续执行”原则，最大化云端单批上下文完整度）。
- **影响范围**: 全仓 `src/`、`tests/vj/`、`assets/`、`docs/`、`tools/`、`scripts/vj_build_windows.bat`、`.github/workflows/windows-build-and-release.yml`、`DECISIONS.md`、`CHECKPOINT.md`、`G:\My Drive\AGY_Work_Hub\Viewtiful_Joe_Wave5\work01..work99`

### DEC-032: Wave 5 (`result01`～`result99`) 249/249 全绿合入与 Wave 6 宿主实机接线 99 批 (`work01`～`work99`) 部署
- **状态**: Accepted
- **背景与问题**:
  1. `Viewtiful_Joe_Wave5` 全部 99 批（`result01`～`result99`）返回 `DONE`（249 个全新零重叠文件、0 `.gdoc`、0 非入口挂钩、0 BOM/TODO），全量编译 478 个 `.cpp` 零警告零错误，三语词典合入后达到 **4,708 / 4,708 / 4,708 对称词条**（`vj_locale_glossary_lint` 14,220 条 0 错误 0 警告）；
  2. 大体量编译链接触发 2 类底层集成问题：(a) `scripts/vj_build_windows.bat` 在 `233` 个核心 `.obj` 展开链接时超过 Windows `cmd.exe` 的 `8191` 字符上限（`The input line is too long.`）；(b) `VjSiPadController::poll_all()` 返回 4 位端口掩码而非计数（导致 `VjHostHleDispatchAdapter` 与 `VjHostInputErgonomicsAdapter` 计数错位）、`VjHostL10nRenderAdapter` 未读取页内首个 `<02:N>` 颜色事件、`VjHostCoordinatorAdapter` 未剥离 DVD 路径前导 `/`、`W3_HELP_BRIGHTNESS` 的 `"200% to"` 触发 `% <alpha>` 正则、`vj_template_backport_exporter.py` 未排除含 `GVFJ08` 锚点的 `vj_mcp_regression_runner_cli.*`、`test_wave5_master_release_gate.py` 未以 `git ls-files` 过滤本地 `.gitignore` 镜像，以及 5 处适配器/游戏单测断言对齐细节；
  3. 用户确认 Wave 5 合入后继续扩展网页端任务，部署针对后续宿主总成接线、剩余 SDK/DOL 洁净提升、三语全量词库、CI 工具与 Phase 5 收官文档的 Wave 6 99 批任务。
- **选定方案**:
  1. 将 `scripts/vj_build_windows.bat` 升级为「分批 50 源码 `cl.exe` + 响应文件 `@vj_all.rsp` 打包 `vj_all.lib` 静态归档库」构建链（永久消除 `8191` 字符上限，兼容 `vj_sync_build_manifests.py`），修复上述全部 `std::popcount`、颜色解析、DVD 路径前导斜杠、词典百分比格式与单测对齐；
  2. 全量重编译并运行 `tools/ci_local_verify.py --repo . --check-sync --json-out build/ci_wave5_merged.json`：**249 / 249 PASSED（`0` 失败、`0` 跳过）**（三端清单对齐 `242 / 242 / 242`、`ngc_audit` `passed: true`、`validate_locales` `4,708 / 4,708 / 4,708`、Python `unittest` `306 / 306`、`vj_port.exe --smoke-test --headless` 与 242 个 Release C++20 目标全绿）；
  3. 在 `G:\My Drive\AGY_Work_Hub\Viewtiful_Joe_Wave6\` 原子部署 **99 批重型不拆分连续任务（`work01`～`work99`，246 个全新零重叠文件，单批上限 `9` 文件 / `2.99 MB` << `10 文件 / 100 MB` 上限，统一 Gemini 4 Neon 不暂停执行）**：覆盖 `VjProd*` 宿主实机总成接线 (`work01`～`work16`)、剩余 SDK 与 Capcom 玩法 DOL 洁净提升 (`work17`～`work36`)、Capcom 特效/布料/Rank/GX 硬件与静默启动器 UI 增强 (`work37`～`work54`)、25 批三语词库扩充 (+2,800 条冲击 **7,508+** 词条，`work55`～`work79`) 以及架构解耦/E2E 压测/Phase 5 Skill 经验结晶文档 (`work80`～`work99`)。
- **放弃的备选方案及原因**: 放弃继续在 `.bat` 中拼接长串 `%RT_OBJS%` 环境变量（每次扩展均会撞上 `cmd.exe` 8191 字符限制）；放弃人为拆碎大模块。
- **影响范围**: 全仓 `src/`、`tests/vj/`、`assets/`、`docs/`、`tools/`、`scripts/vj_build_windows.bat`、`.github/workflows/windows-build-and-release.yml`、`DECISIONS.md`、`CHECKPOINT.md`、`G:\My Drive\AGY_Work_Hub\Viewtiful_Joe_Wave6\work01..work99`

### DEC-033: Wave 6 高价值精选合入 (53/99 批 · 274/274 全绿)、停拆重型 Wave 7 (10 批) 与实机连调转段
- **状态**: Accepted
- **背景与问题**:
  1. `Viewtiful_Joe_Wave6` 全部 99 批（`result01`～`result99`，246 文件）全部返回 `DONE` 并通过静态卫生校验，但审视发现其中约 46 批属于与现有模块高度重叠的低价值增量封装/冗余文档；
  2. 用户明确指示采纳 **Option B**：(a) 仅合入真正高价值的 Wave 6 子集，避免无意义代码膨胀；(b) 彻底停止为了凑 99 批而人为拆分任务，改以 `<= 10 文件 / <= 100 MB` 整块交付 **10 批真正超重型 Wave 7 工程**继续充分利用网页端 **Gemini 4 Neon** 额度；(c) 待 Wave 7 验收合入后，停止盲发云端波次，立刻转入**本地实机 ISO 连调**（`--mcp-stdio`、Vulkan 1.3/D3D11、Stage 1~7 VFX），仅按实机反馈按需派发靶向云端任务。
- **选定方案**:
  1. **Wave 6 高价值 53 批精选合入（`result01`～`result22`, `result55`～`result79`, `result86`～`result89`, `result95`, `result98` -> 124 文件）**：包含 16 项 `VjProd*` 宿主实机总成与单测、6 项 Dolphin 剩余 SDK 提升（`AXProf`/`CARDAdvanced`/`GXPixel`/`PPCArch`/`SYN`/`VI`）、25 批三语词库扩充（对称词条由 `4,708` 跃升至 **`7,508 / 7,508 / 7,508`**，`vj_locale_glossary_lint` `22,620` 条 0 错误 0 警告）、4 项重型端到端套件与实机验收/Phase 5 经验双语手册，跳过其余 46 批冗余增量文件；
  2. 修复精选合入暴露的 3 处局部问题：(a) 将 `src/gfx/vj_tev_shader_cache.hpp` 中的 `TevCacheStats` 重命名为 `VjTevShaderCacheStats`（同步 `vj_tev_shader_cache.cpp` 与 `vj_host_tev_shader_compiler.cpp`），消除与 `vj_gx_tev_hlsl_gen.hpp::TevCacheStats` 的 MSVC `C2011` 重定义冲突；(b) 修复 `test_wave6_heavy_runtime_host_e2e.cpp` 停机断言（`HostLifeState::Shutdown`）及循环语音参数（`vcfg.loop = true`）；(c) 调整 `test_wave6_heavy_l10n_scale_e2e.py` 跳过历史补丁 `*_patch.json`；
  3. 对齐 6 个子目录 `CMakeLists.txt`、`tools/vj_sync_build_manifests.py --apply`（`267/267/267`）及 `scripts/vj_build_windows.bat`（`525` 个 `.cpp` 分 11 批编译、`255` `.obj` 归档 `vj_all.lib`、`270` EXE），实测 `ci_local_verify.py --repo . --check-sync --json-out build/ci_wave6_merged.json` 返回 **`274 / 274 PASSED（0 失败、0 跳过）**`（含 `ngc_audit` 5,854+73 锚点 0 违规、`validate_locales` 7,508 对称词条与 Python `312/312`）；
  4. 部署重型精简 **Wave 7（`G:\My Drive\AGY_Work_Hub\Viewtiful_Joe_Wave7\work01`～`work10`，10 批 27 个零冲突文件，单目录 `7~10` 文件 / `0.05~1.12 MB`，`WAVE7_VERIFIED=10 BAD=0`）**：涵盖 `VjW7RuntimeLiveWiringHub` 主控连线引擎、`VjW7LiveGfxParityDriver` 双后端像素/宽屏驱动、3 块真 DOL `.text` PPC 静态重编译提升（OS/Fibers、Camera/GX/Pad、Combat/VFX/Bosses）、`VjW7ComicGpuTextCompositor` GPU 漫画字形图集渲染、`VjW7Win32LauncherShell` 零动效启动器外壳、`vj_live_iso_playtest_harness.py` 实机 `--mcp-stdio` 自动化测试框架、`vj_w7_arch_hygiene_and_dag_gate.py` 架构与头环门禁，以及 `vj_w7_phase5_release_orchestrator.py` Phase 5 发布/思源/模板反哺总控。
- **放弃的备选方案及原因**: 放弃全量并入 Wave 6 其余 46 批同质模块，避免代码库膨胀与编译维护负担；放弃继续凑 99 批小微任务。
- **影响范围**: 全仓 `src/`、`tests/vj/`、`assets/locales/`、`tools/`、`docs/`、`scripts/vj_build_windows.bat`、`DECISIONS.md`、`CHECKPOINT.md`、`G:\My Drive\AGY_Work_Hub\Viewtiful_Joe_Wave7\work01..work10`

### DEC-034: 重型 10 批 Wave 7 (`result01`～`result10`) 281/281 一次过绿合入与实机 ISO 连调转段
- **状态**: Accepted
- **背景与问题**:
  1. `Viewtiful_Joe_Wave7` 全部 10 批重型不拆分任务（`result01`～`result10`，共 `27` 个全新文件、`7,563` 行、`304.6 KB`）返回完成，静态体检 `issues=0, warnings=0`（0 BOM/TODO/C4996/驱动路径/未校验 `0x80xxxxxx` 地址/头内 `<windows.h>`/DEC-004 定时器）；
  2. 按 **Option B** 既定策略：Wave 7 全部合入并通过 CI 后，停止继续盲发泛化云端波次，立即进入本地真实 `.iso` 实机 `--mcp-stdio` + Vulkan 1.3/D3D11 + Stage 1~7 VFX 连调与素材采图，后续仅围绕实机暴露的具体卡点按需发布靶向云端任务。
- **选定方案**:
  1. 全量合入 27 个交付文件（`VjW7RuntimeLiveWiringHub` 主控连线总成、`VjW7LiveGfxParityDriver` 双后端像素/宽屏驱动、`vj_recomp_core_sys_fibers` / `vj_recomp_cam_gx_pad_sys` / `vj_recomp_combat_vfx_bosses` 3 块真 DOL 提升、`VjW7ComicGpuTextCompositor` GPU 漫画字形渲染合批、`VjW7Win32LauncherShell` DEC-004 静态启动器外壳与多区 ISO 探针、`vj_live_iso_playtest_harness.py`、`vj_w7_arch_hygiene_and_dag_gate.py` 与 `vj_w7_phase5_release_orchestrator.py`）；
  2. 注册 5 个子目录 `CMakeLists.txt`（`+2` runtime、`+6` decompiled、`+2` gfx、`+2` l10n、`+2` launcher）、同步 `tools/vj_sync_build_manifests.py --apply`（三端对齐）并更新 `scripts/vj_build_windows.bat`（`539` `.cpp` 分 11 批编译、`262` `.obj` 归档 `vj_all.lib`、`277` EXE）；
  3. 一次全绿通过 MSVC `/std:c++20 /W4` 编译与 `ci_local_verify.py --repo . --check-sync --json-out build/ci_wave7_merged.json`：**`281 / 281 PASSED（0 失败、0 跳过）`**（含 7 项 Wave 7 新增 C++20 单测零失败：`test_recomp_core_sys_fibers` `142/142`、`test_recomp_cam_gx_pad_sys` `127/127`、`test_recomp_combat_vfx_bosses` `124/124`、`test_w7_runtime_live_wiring_hub` `72/72`、`test_w7_live_gfx_parity_driver` `58/58`、`test_w7_win32_launcher_shell` `58/58`、`test_w7_comic_gpu_text_compositor` `50/50`，以及 Python `unittest` `358/358`、`ngc_audit` `passed: true`、`validate_locales` `7,508` 对称词条）。
- **放弃的备选方案及原因**: 放弃继续在无实机反馈前提下派发 Wave 8，避免产生与实机主路径脱节的冗余代码。
- **影响范围**: `src/`、`tests/vj/`、`tools/`、`scripts/vj_build_windows.bat`、`.github/workflows/windows-build-and-release.yml`、`DECISIONS.md`、`CHECKPOINT.md`

### DEC-035: 实机 ISO 连调首轮缺陷修复、Wave 7 主控无侵入接线与额度收尾存档
- **状态**: Accepted
- **背景与问题**:
  1. 在 `ViewtifulJoe_Revival.iso` 上执行 `tools/vj_mcp_regression.py --stage1-vfx --backend vulkan --aspect 16:9` 实机回溯与截图检查，实机已稳定在 `f=1217` 进入 Stage 1 Movie Theater 3D 真宽屏场景（`fovy=50.00`，`Captain Blue` 3D 城市场景与胶片齿孔全宽扩展），但视觉排查与诊断日志暴露 4 项具体问题：
     - (a) **逐行扫描（`0x8030C9A0` major=0）6 句叠字**：原版在开机 `f=12` 突发预光栅化 6 句提示纹理，`append_l10n_overlays` 未按 `prog_scan_state`/`prog_scan_cursor` 过滤且在离开 `major_state=0` 后延迟 150 帧才淘汰，导致 `<是> 否` 与 `是 <否>` 等 6 句在 `pre_a` 同屏重叠；
     - (b) **`Now Loading` 提前误判**：`g_ctx == 0x06060000u && gx_frame.draw_batches.size() < 20u` 在 Title/Difficulty 淡出期仍绘制 `<20` 批次艺术框时即误贴「正在读取中......」；
     - (c) **`runtime_diag` 信息缺失**：`VjRuntimeHost` 未覆写 `IMcpDebugTarget::mcp_runtime_diag()`，导致 `arena_lo`/`arena_hi`/`pending_dvd_callbacks`/Guest `OSThread`/真实 `g_sys+0xAB8` VFX 位图在诊断 JSON 中显示为默认零值；
     - (d) **`vj_live_iso_playtest_harness.py` 协议与 C++ 主入口未全线打通**：脚本默认仅按直连 JSON-RPC 方法调用（未适配 `McpStdioServer` 的 `tools/call` 架构与 `--lang` 参数、未将真实 `.bmp` 转为 `.png`），且 `vj_main.cpp` 尚未挂载 Wave 7 主控总线/70 项 DOL `.text` 重编译表/ISO 探针。
- **选定方案**:
  1. **修复逐行扫描与 `Now Loading` 覆盖时机**：[vj_runtime_host.cpp](file:///C:/gemini%20projects/Viewtiful%20Joe/src/runtime/vj_runtime_host.cpp) 按 `0x8030C9A0`（`major_state`、`sub_state`、`prog_scan_state`、`prog_scan_cursor`）精准裁决逐行扫描待显条目并在离开 `major_state=0` 时瞬时清场；将 `Now Loading` 门限收紧至 `draw_batches.size() <= 4u`；
  2. **完整覆写 `VjRuntimeHost::mcp_runtime_diag()`**：在 [vj_dolphin_hle.hpp](file:///C:/gemini%20projects/Viewtiful%20Joe/src/runtime/vj_dolphin_hle.hpp) 增加 `arena_lo`/`arena_hi`/`pending_dvd_callback_count`/`guest_threads` 只读访问器，并从真实 MEM1 `*(0x80338F90)+0xAB8` 读取 VFX 状态输出至 MCP；
  3. **Wave 7 无侵入主控接线（避免覆写实机 DOL RAM）**：[src/decompiled/CMakeLists.txt](file:///C:/gemini%20projects/Viewtiful%20Joe/src/decompiled/CMakeLists.txt) 绑定 `vj_port -> vj_decompiled`（无环依赖）；[vj_main.cpp](file:///C:/gemini%20projects/Viewtiful%20Joe/src/runtime/vj_main.cpp) 挂载 `VjW7RuntimeLiveWiringHub`（以只读影子读勾子接入，绝不覆盖实机 PPC 内存）、注册 `vj_recomp_core_sys_fibers` / `vj_recomp_cam_gx_pad_sys` / `vj_recomp_combat_vfx_bosses` 三组已验证入口表（`RECOMP_W7`）及新增 `--probe-iso <path>`；
  4. **实机测试脚本双协议升级**：[vj_live_iso_playtest_harness.py](file:///C:/gemini%20projects/Viewtiful%20Joe/tools/vj_live_iso_playtest_harness.py) 新增 `--protocol auto|direct|mcp-tools` 与 24-bit BMP->PNG 真实转换，既保持 `test_vj_live_iso_playtest_harness.py` 16/16 全绿，又可直接驱动 `vj_port.exe --mcp-stdio`；
  5. 因收到周额度剩余 2% 收尾指令，于重建与实机复检前完成安全断点落盘。
- **放弃的备选方案及原因**: 放弃在实机运行时让 `VjW7RuntimeLiveWiringHub` 通过 `on_write_mem1_u32_be` 回写主控合成计数器到 `mem_`，以免干扰 PowerPC 解释器真实执行 `g_sys` 与 PAD 内存。
- **影响范围**: `src/runtime/vj_dolphin_hle.hpp`、`src/runtime/vj_runtime_host.{hpp,cpp}`、`src/runtime/vj_main.cpp`、`src/decompiled/CMakeLists.txt`、`tools/vj_live_iso_playtest_harness.py`、`DECISIONS.md`、`CHECKPOINT.md`

### DEC-036: Stage 1 卡通渲染 (`GX_TG_SRTG` Toon Ramp)、pre-HUD `GXCopyTex`、`Rule 3` 2D HUD 安全区隔离与 `281/281` 终审闭环
- **状态**: Accepted
- **背景与问题**:
  1. 实机 ISO 连调阶段（`ViewtifulJoe_Revival.iso` `GVFJ08`）在进入 Stage 1 Movie Theater 与 Movieland 森林街道后暴露多项渲染与局部交互细节缺陷：
     - (a) `GXCopyTex` 未接线且缺少 `GXSetTexCopySrc` / `GXSetTexCopyDst` 入口锚点，导致全屏 EFB 拷贝缓冲保留未初始化 MEM1 杂波（噪点花屏/HUD 残影）；
     - (b) EFB 全屏后处理四边形（`512x448`, `blended=1`）在 `16:9`/`21:9` 落入 `4:3` 盒内形成内框接缝；
     - (c) `env0=0x08FFF8`（单通道纹理替换）误落入调制路径导致角色材质被 `v0c` 压暗，且 Stage 1 `GX_TG_SRTG` 卡通高光色阶（`t1=64x16` Toon Ramp）未连接 Flipper 硬件光源（`XF 0x0400`/`0x0600`）；
     - (d) `classify_ortho_vfx_batch` 对 `proj_type==1 && z_enable && !z_write` 的误放行导致 `LIFE`/`VFX`/标题 2D HUD 在 `21:9` 下水平拉伸；后续收敛 `is_efb_copy_dim` 时又需严格保留 `ZoomSpotlightMask`（`128x128`）与非混合/CI8 卡片居中保护；
     - (e) 逐行扫描中文/英文覆层缺乏暗底漫画铭牌与行距对齐、静态启动器英文提示（`kDefaultHintWindowCols`）在 `52` 列处截断。
- **选定方案**:
  1. **完整 `GXCopyTex` + `GX_TG_SRTG` Toon Ramp 双端对齐**：在 [vj_game_adapter.hpp](file:///C:/gemini%20projects/Viewtiful%20Joe/include/vj_game_adapter.hpp) 补充已核验入口 `0x801EA7D4`（`GXSetTexCopySrc`）与 `0x801EA8A0`（`GXSetTexCopyDst`），在 [vj_runtime_host.cpp](file:///C:/gemini%20projects/Viewtiful%20Joe/src/runtime/vj_runtime_host.cpp) 接线 pre-HUD EFB 编码写回 `mem_`；在 [vj_gx_fifo.cpp](file:///C:/gemini%20projects/Viewtiful%20Joe/src/runtime/vj_gx_fifo.cpp)、[vj_d3d11_host.cpp](file:///C:/gemini%20projects/Viewtiful%20Joe/src/gfx/vj_d3d11_host.cpp) 与 [gen_vulkan_shaders.py](file:///C:/gemini%20projects/Viewtiful%20Joe/tools/gen_vulkan_shaders.py)（重建 `include/ngc_vulkan_shaders.hpp`）实现 `0x08FFF8` Replace 判定、XF 法线/8 灯硬件光照与 `stage1_op=4`（`GX_TG_SRTG`）卡通色阶双后端对齐；
  2. **`Rule 3` 真宽屏 3D/2D 严格隔离**：在 [vj_host_common.hpp](file:///C:/gemini%20projects/Viewtiful%20Joe/src/gfx/vj_host_common.hpp) 移除对 `z_enable && !z_write` 2D HUD 的整屏误判，仅在 `blended && is_vfx_postprocess_tex_format` 成立时对 `is_efb_copy_dim`（排除方形 Zoom 遮罩）启用 `>= 1.70f` EFB 后处理扩展；同步更新 [test_hle_card_and_threads.cpp](file:///C:/gemini%20projects/Viewtiful%20Joe/tests/vj/test_hle_card_and_threads.cpp) 以匹配新 `GxCopyTexCallback` 签名；
  3. **静态启动器与高清覆层对比度抛光**：在 [vj_launcher_window.hpp](file:///C:/gemini%20projects/Viewtiful%20Joe/src/launcher/vj_launcher_window.hpp) 将 `kDefaultHintWindowCols` 扩至 `80u`；在 D3D11/Vulkan `render_overlay_texts_to_output` 为高清文字覆层绘制高对比暗底漫画铭牌并校准 Progressive Scan 行距（`194.0f` / `+46.0f`），彻底消除原版日文字形底噪透字；
  4. **终审验证与展示归档**：全量重编 `scripts/vj_build_windows.bat` 0 错误通过；`tools/ci_local_verify.py --repo . --check-sync --json-out build/ci_final.json` 返回 **`281 / 281 PASSED`（`0` 失败、`0` 跳过）**；实机 `--mcp-stdio` 完成 Direct3D 11 & Vulkan 1.3（`16:9` / `21:9`、`zh-CN` / `en-US`）双端像素级视觉核验与 `ax_nonzero=2,774,834`（长跑至 `f=3428`）/ `787,052`（`f=1875`）音频混音确认；7 张实机高清截图归档至 `media/showcase/` 并登记至 [MANIFEST.md](file:///C:/gemini%20projects/Viewtiful%20Joe/media/showcase/MANIFEST.md)；`tools/vj_template_backport_exporter.py --dry-run` 校验 `75` 份纯净可反哺模块。
- **影响范围**: `include/vj_game_adapter.hpp`、`include/ngc_vulkan_shaders.hpp`、`src/runtime/vj_{dolphin_hle,gx_fifo,runtime_host}.*`、`src/gfx/vj_{host_common.hpp,d3d11_host.cpp,vulkan_host.cpp}`、`src/launcher/vj_launcher_window.{hpp,cpp}`、`tests/vj/test_hle_card_and_threads.cpp`、`tools/gen_vulkan_shaders.py`、`media/showcase/*`、`DECISIONS.md`、`CHECKPOINT.md`

### DEC-037: Stage 1 互动教学（`VJ01/06` / `VJ02/06` / 自由练习室）实机破局、森林自由战斗验证与待修 4:3 胶片颗粒接缝定位
- **状态**: Accepted
- **背景与问题**:
  1. 推进 `ViewtifulJoe_Revival.iso` (`GVFJ08`) Stage 1 森林首战时，画面在 `f=1869` 进入 `VJ01/06 『見切った！その攻撃』` 教学卡后单按 `A`/`B`/`START`/`Z` 未退出，需确认是底层模拟器缺陷还是原版机制；
  2. 用户明确指示「Phase 5 反哺与 Git 首次发布提交仅在游戏真正达到可玩时再考虑，其他时候优先把实机可玩任务完成」。
- **选定方案**:
  1. **静态反汇编 + 实机破局**：通过 `main.dol` 反汇编定位 `VJ01/06` 教学卡控制器（`0x80194500..0x80195194`），证实其为原版 100% 互动闪避教学：`0x80194F7C` 等待 `port0_held & 0x00040004`（`DOWN` 下蹲闪避）后经 `60+60+收尾`（约 160 帧）切入 `VJ02/06 『華麗なるジョーの舞い』`（需 `UP` 闪避），通关后进入自由练习室（`vfx=0x00200200`，屏幕明示「飽きたらZボタンを押してください」），按 `Z` (`0x0010`) 退出回到真实 Stage 1 森林自由战斗；同时确认实时 3D 过场跳过键为 `Z` (`0x0010`)；
  2. **Stage 1 森林实战长跑验证**：实机通过 `--mcp-stdio`（D3D11 16:9）连续跑通至 **`f=4740`**（`gx_draws=11.96M`、`gx_tris=29.68M`、`ax_nonzero=4.48M`，零崩溃零卡死），完整验证自由移动/奔跑、二段跳、闪避晕眩（三星晕眩）、击碎问号宝箱、收集 V-Film 胶片、`30 VIEWTIFULS!` 连击结算、`JUST GO FOR IT!` 战斗锁区（`×03` 敌兵波次）与受击扣血；
  3. **定位 1 项待修真宽屏视觉瑕疵**：森林实战实拍显示电影胶片颗粒/暗角后处理层目前仍落入 `4:3` 盒内（`16:9` 左右两侧可见竖向噪点接缝），下轮优先定位该 GX 批次纹理/混合参数并在 `src/gfx/vj_host_common.hpp::classify_ortho_vfx_batch` 实现双后端全宽扩展，随后清完 `×03` 锁区敌兵推进至 Captain Blue 获得 V-Watch 变身与 Slow/Mach/Zoom 主动 VFX 实测；
  4. 按用户要求先完成本轮断点收尾并整理远程 Gemini 发布任务的 Skill 改进建议。
- **放弃的备选方案及原因**: 放弃在游戏尚未达到完整可玩验收前提前执行 Phase 5 模板反哺或 Git 首次发布。
- **影响范围**: `DECISIONS.md`、`CHECKPOINT.md`、`scratch/`（未修改任何正式 C++/CMake/CI 源码，保留 `281/281` CI 基线完好）

### DEC-038: `Wave1_V3_LiveFirst` (`result0001`～`result0005`) 全量验收合入、`VjV3FilmGrainClassifier` 双端接线与 `284/284` CI 全绿
- **状态**: Accepted
- **背景与问题**:
  1. `G:\My Drive\AGY_Work_Hub\Viewtiful_Joe\` 下基于 AGY_Work_Hub v3.0 协议的 5 批实机可玩靶向任务（`result0001`～`result0005`）全部返回 `DONE`（15 份全新零冲突文件、0 覆盖、0 `.gdoc`、0 BOM、0 头内 `<windows.h>`、0 版权资产）；
  2. 本地验收与构建联调暴露 4 处细节需精准收口：
     - (a) `assets/locales/patches/vj_patch_v3_stage1_tutorials_combat.json` 采用 `"locales"` 嵌套结构，且含 3 处 `"蓝色队长"`（术语规范为 `"蓝队长"`）；
     - (b) `scripts/vj_build_windows.bat` 需将 3 份新增 `.obj` 并入 `vj_all.lib` 归档响应文件 `@vj_all.rsp`，并将 3 项 `test_v3_*.exe` 链接行移至 `exit /b 0` 之前；
     - (c) 按 `result0001` 的 3 行委托将 `src/gfx/vj_host_common.hpp::classify_ortho_vfx_batch` 接入 `VjV3FilmGrainClassifier::classify_batch` 后，第 6 步重复噪声判定拦截了 `128x128 IA8` 非重复 UV (`[0..1]`) 聚焦遮罩，导致 `test_gx_widescreen_integration.exe` L431 期望 `ZoomSpotlightMask` 失败；
     - (d) `tools/vj_locale_glossary_lint.py` 与 `scripts/merge_locale_patch.py` 需兼容 `"locales"`/`"entries"` 双格式补丁。
- **选定方案**:
  1. **全量合入 15 份交付文件并完成双后端分类接线**：合入 `VjV3FilmGrainClassifier`（`src/gfx/vj_v3_film_grain_widescreen.{hpp,cpp}`）、`tools/vj_v3_stage1_vwatch_playtester.py`、`VjV3LiveCombatL10nBridge`（`src/l10n/vj_v3_live_combat_l10n_bridge.{hpp,cpp}`）、`assets/locales/patches/vj_patch_v3_stage1_tutorials_combat.json`、`VjV3PlayabilityInputAudioGuard`（`src/runtime/vj_v3_playability_input_audio_guard.{hpp,cpp}`）与 `tools/vj_v3_playable_readiness_gate.py` 及对应 6 份 C++/Python 测试；将 `vj_host_common.hpp::classify_ortho_vfx_batch` 委托至 `VjV3FilmGrainClassifier::classify_batch`，并修正其第 6 步条件为 `repeating_uv || (is_small_noise && !is_square_mask)`，确保 `128x128 IA8` 径向聚焦遮罩保留 `ZoomSpotlightMask`；
  2. **词库规范与工具双格式升级**：修正补丁中 3 处 `蓝色队长` -> `蓝队长`，为补丁补齐标准 `"entries"` 映射并升级 `scripts/merge_locale_patch.py` 与 `tools/vj_locale_glossary_lint.py`，合并后三语词典扩至 **`7,574 / 7,574 / 7,574` 对称词条**（`validate_locales` 0 错误 0 警告、`vj_locale_glossary_lint --patches-dir _none` `22,818` 条 0 错误 0 警告）；
  3. **三端构建对齐与 `284/284` 终验**：注册 3 个子模块 `CMakeLists.txt`、运行 `tools/vj_sync_build_manifests.py --apply` 并补全 `scripts/vj_build_windows.bat` 的 `vj_all.lib` 归档与链接；全量 Release MSVC x64 编译零错误通过，`tools/ci_local_verify.py --repo . --check-sync --json-out build/ci_v3_wave1_merged.json` 返回 **`284 / 284 PASSED`（`0` 失败、`0` 跳过）**（`build_manifest_sync` `277/277/277`、`ngc_audit` 5,854+73 锚点 0 违规、`python_unittest` `371/371 OK`、`test_gx_widescreen_integration` 与 3 项 `test_v3_*` 全绿）；
  4. 按用户指示于验收完成后暂停，等待发布新的网页端任务启动提示词。
- **放弃的备选方案及原因**: 放弃绕过 `test_gx_widescreen_integration.exe` L431 断言或回退 `vj_host_common.hpp` 接线（保留双后端统一接入 `VjV3FilmGrainClassifier` 并精确区分重复噪声与非重复径向聚焦遮罩）。
- **影响范围**: `src/gfx/{vj_host_common.hpp,vj_v3_film_grain_widescreen.*,CMakeLists.txt}`、`src/l10n/{vj_v3_live_combat_l10n_bridge.*,CMakeLists.txt}`、`src/runtime/{vj_v3_playability_input_audio_guard.*,CMakeLists.txt}`、`assets/locales/*`、`scripts/{merge_locale_patch.py,vj_build_windows.bat}`、`tools/{vj_v3_stage1_vwatch_playtester.py,vj_v3_playable_readiness_gate.py,vj_locale_glossary_lint.py}`、`tests/vj/*`、`.github/workflows/windows-build-and-release.yml`、`DECISIONS.md`、`CHECKPOINT.md`

### DEC-039: `Wave2_V6_LivePlayable` (`result0006`～`result0015`) 全量 290/290 验收合入与双后端实机 Stage 1 回归
- **状态**: Accepted
- **背景与问题**:
  1. 按 `agy-gdrive-batch-worker-v6` 协议投递至 `G:\My Drive\AGY_Work_Hub\Viewtiful_Joe\` 的 10 批云端任务（`work0006`～`work0015` + `00_SHARED_REFS/`）全部返回 `DONE`（26 份全新零冲突文件、0 覆盖、0 `.gdoc`、0 BOM、0 头内 `<windows.h>`、0 版权资产）；
  2. 本地集成验证发现 1 处样例构造细节：`tests/vj/test_v6_live_host_bridge.cpp::make_sample_ortho_frame()` 未填充 `GXDrawBatch::proj_mtx`（默认全零导致正交边界坍缩），且 `grain_batch` 未提供平铺 UV。
- **选定方案**:
  1. **全量合入 26 份 v6 交付文件**：合入 `VjV6LiveHostBridge`、`VjV6WidescreenCameraGuard`、`VjV6ActiveVfxCompositor`、`VjV6FiberDvdWatchdog`、`VjV6DesktopInputProfiles`（零动效）、`VjV6ToonRampParityVerifier` 6 组 C++20 模块与单测，`tools/vj_v6_campaign_playtester.py` 与 `tools/vj_v6_showcase_assembler.py` 及单测，以及 2 批 +80 三语词库补丁（`vj_patch_v6_stage1_3_bosses_shop.json`、`vj_patch_v6_stage4_7_finale_modes.json`）；
  2. **词库一次零错合并**：通过 `scripts/merge_locale_patch.py` 合入 +160 对称词条后，`zh_CN`/`en_US`/`ja_JP` 齐步升至 **`7,734 / 7,734 / 7,734`**，`validate_locales.py`（0 错误 0 警告）与 `vj_locale_glossary_lint.py --patches-dir _none`（`23,298` 条 0 错误 0 警告）一次过绿；
  3. **三端对齐与 `290/290` CI 终验**：注册 `src/{gfx,runtime,launcher}/CMakeLists.txt`、运行 `tools/vj_sync_build_manifests.py --apply` 并同步 `scripts/vj_build_windows.bat` 的 `vj_all.lib` 归档与 6 项 `test_v6_*.exe` 链接；修复 `test_v6_live_host_bridge.cpp` 样例正交 `512x448` 投影矩阵与 `[0..8]x[0..7]` 平铺 UV 后，MSVC x64 Release 编译 0 错误通过，`tools/ci_local_verify.py --repo . --check-sync --json-out build/ci_v6_wave2_merged.json` 返回 **`290 / 290 PASSED`（`0` 失败、`0` 跳过）**（`build_manifest_sync` `283/283/283`、`ngc_audit` 5,854+73 锚点 0 违规、`python_unittest` `383/383 OK`、`vj_v6_campaign_playtester.py --mock-self-test` 返回 `overall_ok: true`）；
  4. **真实 ISO 双后端回归与诚实门禁**：在 `ViewtifulJoe_Revival.iso` 上实测 `tools/vj_mcp_regression.py --stage1-vfx --backend d3d11|vulkan --aspect 16:9` 均返回 `ok: true`；`tools/vj_v6_campaign_playtester.py` 实机 `--mcp-stdio` 握手通过，而 `tools/vj_v3_playable_readiness_gate.py` 诚实保持 `phase5_and_git_release_unlocked: false`（`0/6` 实机支柱待推进完 `×03` 锁区与 V-Watch 变身实拍后解锁）。
- **放弃的备选方案及原因**: 放弃用离线 `--mock-self-test` 证据替代实机 6 支柱证据解锁 Phase 5 / Git 发布门禁（严守验证诚实规则）。
- **影响范围**: `src/{gfx,runtime,launcher}/*`、`assets/locales/*`、`tools/{vj_v6_campaign_playtester.py,vj_v6_showcase_assembler.py}`、`tests/vj/*`、`media/showcase/vj_v6_architecture.svg`、`scripts/vj_build_windows.bat`、`.github/workflows/windows-build-and-release.yml`、`DECISIONS.md`、`CHECKPOINT.md`

### DEC-040: `Wave3_V6_LiveWiringAndRecomp` (`result0016`～`result0025`) 一次 298/298 全绿合入与实机双端 QA 报告
- **状态**: Accepted
- **背景与问题**:
  1. 按 `agy-gdrive-batch-worker-v6` 协议投递的 10 批 `VjV7` 云端任务（`work0016`～`work0025`）全部返回 `DONE`（28 份全新零冲突文件），合入前先经 `tools/vj_v3_playable_readiness_gate.py` 卫生门禁审计确认 `10/10` 全过（0 覆盖、0 `.gdoc`、0 BOM、0 头内 `<windows.h>`、0 版权资产）；
  2. 需完成 8 组 C++20 模块（含 3 块干净 PPC 静态重编译切片、60 FPS 帧步调/音频漂移补偿、F5/F9 快速存档、实机漫画字幕引擎与运行时/双后端总装包）及 2 套实机 QA Python 工具的构建同步、全量 CI 验收与真实 ISO 双后端实测。
- **选定方案**:
  1. **全量零缺陷合入与三端构建同步**：合入全套 28 份文件至 `src/{runtime,gfx,decompiled,l10n}`、`tools/` 与 `tests/vj/`；更新 4 个子目录 `CMakeLists.txt`、运行 `tools/vj_sync_build_manifests.py --apply` 并同步 `scripts/vj_build_windows.bat` 的 `vj_all.lib` 归档与 8 项 `test_*v7*.exe` 链接行；
  2. **一次编译与 `298/298` CI 零错全绿**：`scripts/vj_build_windows.bat` 全量 MSVC x64 C++20 Release 编译链接 0 错误通过；`tools/ci_local_verify.py --repo . --check-sync --json-out build/ci_v7_wave3_merged.json` 一次返回 **`298 / 298 PASSED`（`0` 失败、`0` 跳过）**（`build_manifest_sync` `291/291/291`、`ngc_audit` 5,854+73 锚点 0 违规、`validate_locales` `7,734` 对称词条、`python_unittest` `387/387 OK`、`vj_v7_live_vwatch_driver.py --mock-self-test` 与 `vj_v7_playable_qa_suite.py --mock-self-test` 全绿）；
  3. **真实 ISO 双后端 `vj_v7_playable_qa_suite.py` 实测（诚实门禁）**：在 `ViewtifulJoe_Revival.iso` 上执行 Direct3D 11 + Vulkan 1.3 `16:9` 实机 QA 并产出 `build/v7_live_qa/QA_REPORT.md`：`dual_backend_widescreen_seam_parity` 实机 **PASS**（双端零 4:3 竖向接缝），其余 5 项实机支柱因驱动帧步进节奏尚未校准至 `0x00200300`/V-Watch 而诚实记为 `FAIL`，`Phase 5 & Git Release Gate` 保持 **LOCKED**。
- **放弃的备选方案及原因**: 放弃放宽实机 QA 驱动判定或用离线 `--mock-self-test` 解锁 Phase 5 门禁。
- **影响范围**: `src/{runtime,gfx,decompiled,l10n}/*`、`tools/{vj_v7_live_vwatch_driver.py,vj_v7_playable_qa_suite.py}`、`tests/vj/*`、`scripts/vj_build_windows.bat`、`.github/workflows/windows-build-and-release.yml`、`DECISIONS.md`、`CHECKPOINT.md`

### DEC-041: `Wave4_V6_CalibratedLiveAndRecomp` (`result0026`～`result0035`) 一次 306/306 全绿合入与实机 3/6 非黑屏支柱验证
- **状态**: Accepted
- **背景与问题**:
  1. 按 `agy-gdrive-batch-worker-v6` 协议投递的 10 批 `VjV8` 云端任务（`work0026`～`work0035`）全部返回 `DONE`（28 份全新零冲突文件），经 `tools/vj_v3_playable_readiness_gate.py` 预审 `10/10` 全过（0 覆盖、0 `.gdoc`、0 BOM、0 头内 `<windows.h>`、0 版权资产）；
  2. 需完成 8 组 C++20 模块（含 PPC 重编译切片 #7～#9、零 C4324 双端 Uniform 桥接、零动效启动器设置模型、WASAPI SPSC 抗断音环形缓冲、漫画气泡字库图集、多区 ISO 指纹适配）及 2 套校准实机驱动/发布审计工具的构建同步、全量 CI 验收与真实 ISO 双后端实测。
- **选定方案**:
  1. **全量零缺陷合入与三端构建对齐**：合入全部 28 份文件至 `src/{gfx,decompiled,launcher,runtime,l10n}`、`tools/` 与 `tests/vj/`；更新 5 个子目录 `CMakeLists.txt`、运行 `tools/vj_sync_build_manifests.py --apply` 并同步 `scripts/vj_build_windows.bat` 的 `vj_all.lib` 归档与 8 项 `test_*v8*.exe` 链接行；
  2. **一次零警告编译与 `306/306` CI 全绿**：`scripts/vj_build_windows.bat` 全量 MSVC x64 C++20 Release 编译链接 0 错误通过（全部 16 个新增 v8 `.cpp` 零告警）；`tools/ci_local_verify.py --repo . --check-sync --json-out build/ci_v8_wave4_merged.json` 一次返回 **`306 / 306 PASSED`（`0` 失败、`0` 跳过）**（`build_manifest_sync` `299/299/299`、`ngc_audit` 5,854+73 锚点 0 违规、`validate_locales` `7,734` 对称词条、`python_unittest` `395/395 OK`）；
  3. **真实 ISO 校准驱动实机验证与发布审计草稿**：在 `ViewtifulJoe_Revival.iso` 上执行 `tools/vj_v8_calibrated_live_driver.py`（Vulkan 1.3 `16:9` + Direct3D 11 `21:9`），首次捕获非黑屏实机画面（`min_non_black_ratio = 0.6308` / `0.4795`）并将实机通过支柱提升至 **`3 / 6`**（`boot_and_progressive_scan_l10n`、`dual_backend_widescreen_seam_parity` [D3D11 21:9]、`audio_soft_limiter_and_zero_crash_soak` [`mixed_frames=4405, clipped=0`] 实机 PASS）；运行 `tools/vj_v8_release_readiness_pack.py` 验证 `settings_template_rule1_ok=true`（`iso_path == ""`）并生成双语发布草稿 `build/v8_release_candidate_draft.md`，同时诚实保持 `phase5_and_git_release_unlocked: false`（待 Phase B/C 帧预算推进至 `0x00200200`/`0x00200300` 与 V-Watch 后解锁其余 3 支柱）。
- **放弃的备选方案及原因**: 放弃用离线 `--mock-self-test` 替代实机 6 支柱证据解锁 Phase 5 / Git 首次发布。
- **影响范围**: `src/{gfx,decompiled,launcher,runtime,l10n}/*`、`tools/{vj_v8_calibrated_live_driver.py,vj_v8_release_readiness_pack.py}`、`tests/vj/*`、`scripts/vj_build_windows.bat`、`.github/workflows/windows-build-and-release.yml`、`DECISIONS.md`、`CHECKPOINT.md`

### DEC-042: `Wave5_V6_FullVWatchAndPhase5Prep` (`result0036`～`result0045`) 一次 311/311 全绿合入与双后端 Stage 1 森林 3D 零接缝实机突破
- **状态**: Accepted
- **背景与问题**:
  1. 按 `agy-gdrive-batch-worker-v6` 协议投递的 10 批 `VjV9` 云端任务（`work0036`～`work0045`）全部返回 `DONE`（26 份全新零冲突文件），经 `tools/vj_v3_playable_readiness_gate.py` 预审 `10/10` 全过（0 覆盖、0 `.gdoc`、0 BOM、0 头内 `<windows.h>`、0 版权资产）；
  2. 需完成 5 组 C++20 模块（顶层桌面可玩总控、双后端最终渲染/字幕门面、PPC 重编译总表 #10、长跑遥测记录器、零动效暂停快捷菜单）、+60 条桌面 UX 三语词库补丁及 4 套全流程实机驱动/门禁审计/模板反哺/双语指南工具的合入与双后端实机验证。
- **选定方案**:
  1. **全量零缺陷合入与三语词库扩至 `7,794`**：合入全部 26 份文件；通过 `scripts/merge_locale_patch.py` 合入 `assets/locales/patches/vj_patch_v9_desktop_ux_credits.json`（+60 对称词条，`test_locale_patch_v9_desktop_ux.py` 合并前后双幂等通过），三语主词典齐步增至 **`7,794 / 7,794 / 7,794`**（`validate_locales` 0 错误 0 警告、`vj_locale_glossary_lint --patches-dir _none` `23,478` 条 0 错误 0 警告）；`tools/vj_v9_doc_release_lint.py docs/V9_RELEASE_NOTES_AND_PLAY_GUIDE.md` 零违规通过；`tools/vj_v9_template_backport_packager.py --dry-run` 检出 5 份净室通用模块并精准拦截含 `GVFJ08` 的文件；
  2. **一次零告警编译与 `311/311` CI 全绿**：同步 4 个子目录 `CMakeLists.txt`、`tools/vj_sync_build_manifests.py --apply` 与 `scripts/vj_build_windows.bat`（补齐 `vj_all.lib` 归档与 5 项 `test_*v9*.exe` 链接），MSVC x64 C++20 Release 全量编译 0 错误通过（10 个新增 v9 `.cpp` 零告警）；`tools/ci_local_verify.py --repo . --check-sync --json-out build/ci_v9_wave5_merged.json` 一次返回 **`311 / 311 PASSED`（`0` 失败、`0` 跳过）**（`build_manifest_sync` `304/304/304`、`ngc_audit` 5,854+73 锚点 0 违规、`python_unittest` `405/405 OK`）；
  3. **真实 ISO 双后端 V9 全流程实机突破（Vulkan 1.3 `16:9` + Direct3D 11 `21:9`）**：
     - 在 `ViewtifulJoe_Revival.iso` 上跑通 `tools/vj_v9_full_vwatch_live_driver.py` 与 `tools/vj_v9_release_gate_auditor.py`（产出 `build/v9_release_gate_report.md`）：
     - **`ci_verify_ok: true` (`311/311`)**、**`settings_template_rule1_ok: true`**、**`showcase_manifest_ok: true`**；
     - **双后端实机 3 项核心支柱同时 PASS**：
       1. `stage1_cutscene_and_tutorials`：**Vulkan 16:9 & D3D11 21:9 双 PASS**（`fovy_ge_45=true`, `tutorial_fovy_seen=true`, `free_practice_exited=true`, `non_black_ratio=0.963/0.966`）；
       2. `dual_backend_widescreen_seam_parity`：**Vulkan 16:9 & D3D11 21:9 双 PASS**（严格在实机 3D 森林帧评估，`left/right_seam_delta = 6.09/2.62` [Vulkan 16:9] 与 `7.97/2.16` [D3D11 21:9]，**彻底实证 `DEC-037` 森林 4:3 竖向胶片颗粒接缝已在双端消除**）；
       3. `audio_soft_limiter_and_zero_crash_soak`：**Vulkan 16:9 & D3D11 21:9 双 PASS**（`mixed_frames=18,896`, `clipped_samples=0`）；
     - 其余 3 项（`boot` 标题瞬态探测、`×03` 锁区清敌与 V-Watch 变身）诚实记为未达标，`phase5_and_git_release_unlocked` 保持 `false`。
- **放弃的备选方案及原因**: 放弃跳过实机 `×03` 锁区清敌与 V-Watch 变身提前解锁 Phase 5 / Git 首次发布。
- **影响范围**: `src/{runtime,gfx,decompiled,launcher}/*`、`assets/locales/*`、`docs/V9_RELEASE_NOTES_AND_PLAY_GUIDE.md`、`tools/vj_v9_*.py`、`tests/vj/*`、`scripts/vj_build_windows.bat`、`.github/workflows/windows-build-and-release.yml`、`DECISIONS.md`、`CHECKPOINT.md`

### DEC-043: `Wave6_V6_SurgicalFinalUnlock` (`result0046`～`result0050`) 一次 312/312 全绿合入、`vj_main.cpp` CLI 接线与 Phase 5 蒸馏草稿落地
- **状态**: Accepted
- **背景与问题**:
  1. 5 批终局收口云端任务（`work0046`～`work0050`，前缀 `VjV10`）全部返回 `DONE`（11 份全新零冲突文件），经 `tools/vj_v3_playable_readiness_gate.py` 预审 `5/5` 全过（0 覆盖、0 `.gdoc`、0 BOM、0 头内 `<windows.h>`、0 版权资产）；
  2. 需完成 `VjV10HostCliBinder` 在 `src/runtime/vj_main.cpp` 的 5 行 Shadow Mode 默认接线、全量 `312/312` CI 验收、实机对比图拼接及思源/Skill 进化草稿与 Git 首次提交预检。
- **选定方案**:
  1. **全量合入与 `vj_main.cpp` 无侵入接线**：合入 11 份文件，在 `src/runtime/vj_main.cpp` 接入 `VjV10HostCliBinder::parse` 与 `VjV9DesktopPlayabilityController`（默认保持 Read-Only Shadow Mode，仅 `--desktop-playable` 时启用）；注册 `src/runtime/CMakeLists.txt`、运行 `tools/vj_sync_build_manifests.py --apply` 并同步 `scripts/vj_build_windows.bat`；
  2. **一次编译与 `312/312` CI 全绿**：MSVC x64 C++20 Release 全量编译链接 0 错误零新增告警；`tools/ci_local_verify.py --repo . --check-sync --json-out build/ci_v10_wave6_merged.json` 一次返回 **`312 / 312 PASSED`（`0` 失败、`0` 跳过）**（`build_manifest_sync` `305/305/305`、`ngc_audit` 5,854+73 锚点 0 违规、`validate_locales` `7,794` 对称、`python_unittest` `423/423 OK`）；
  3. **工具链实跑与诚实门禁**：
     - 修补 `tools/vj_v10_six_pillar_live_driver.py` 对 `McpStdioServer` 24-bit BMP 截图的自动转 PNG 与 `max_insns_per_frame` 参数名（7/7 单测全绿）；
     - `tools/vj_v10_showcase_finalizer.py` 成功拼接实机双端对比图 `media/showcase/m3_vk_vs_d3d11_16x9_split.png`（`3422x960`, `stitched_non_black_ratio=0.8122`）并核对 `MANIFEST.md`（`15/17` 已采图）；
     - `tools/vj_v10_phase5_distiller.py` 产出零本地路径的思源知识库条目草稿 `build/siyuan_gvfj08_distill.md` 与 Skill 进化总结草稿 `build/skill_evolution_lessons.md`；
     - `tools/vj_v10_git_release_preflight.py` 确认 `gitignore_ok=true`、`settings_template_rule1_ok=true`、`ci_summary_ok=true`，并诚实保持 `ready_for_first_git_push=false`（待实机人工试玩确认可玩性并完成 6/6 实机解锁后再执行 Phase 5 反哺与首次 Git 提交）。
- **放弃的备选方案及原因**: 放弃绕过人工实机试玩或未初始化 Git 索引前强行执行首次推送。
- **影响范围**: `src/runtime/{vj_main.cpp,vj_v10_host_cli_binder.*,CMakeLists.txt}`、`tools/vj_v10_*.py`、`tests/vj/test_*v10*`、`media/showcase/m3_vk_vs_d3d11_16x9_split.png`、`scripts/vj_build_windows.bat`、`.github/workflows/windows-build-and-release.yml`、`DECISIONS.md`、`CHECKPOINT.md`

### DEC-044: 修复桌面交互启动闪退/无法运行（CLI 拒收、缺主循环、子目录找不到 ISO）并明确真正原地汉化路线
- **状态**: Accepted
- **背景与问题**:
  1. 用户反馈 `vj_port.exe` 无法启动，并明确指出“漫画高清中文字体覆层”不应是在原版游戏上覆盖一层黑底图层，而应是**真正的原地汉化**。
  2. 排查确认 3 处导致桌面无法正常启动的根因：
     - `src/runtime/vj_main.cpp` 的 `for` 参数循环未放行 `VjV10HostCliBinder` 新增的 `--desktop-playable`、`--input-profile`、`--playability-guard`、`--quick-savestate-dir`，导致传参立即报错 `Unknown argument` 并以退出码 `2` 终止；
     - `vj_main.cpp` 在非 `--headless` 桌面启动（含双击打开启动器点 LAUNCH）时缺少真实窗口游戏主循环，只步进 `frames=1`（`50000` 指令预算）便直接 `return 0` 退出；
     - `IsoStreamReader::auto_detect_iso_in_dir("")` 仅扫描当前目录，用户直接双击 `build/full/Release/vj_port.exe` 时无法向上回溯发现项目根目录的 `ViewtifulJoe_Revival.iso`。
- **选定方案**:
  1. **修复桌面实时交互主循环**：在 `VjRuntimeHost` 新增 `run_desktop_interactive_loop(iso_path, max_insns_per_frame=2000000)`（`.hpp` 保持零 `<windows.h>` 洁净，Win32 键盘轮询与友好错误弹窗隔离在 `.cpp`），拉起真实可见的 Vulkan 1.3 / D3D11 窗口，每帧轮询 XInput/WinMM 级联手柄与键盘并按 ~60 Hz 节拍步进，直至用户关闭窗口；
  2. **修复 CLI 与父目录 ISO 自动发现**：在 `src/runtime/vj_main.cpp` 放行全部 V10 CLI 参数并在桌面启动分支调用 `run_desktop_interactive_loop`；在 `src/runtime/vj_iso_reader.cpp` 扩展 `auto_detect_iso_in_dir("")` 最多向上回溯 4 级父目录自动定位 `.iso`/`.gcm`；
  3. **规划真正原地汉化方案（零额外黑底覆盖层、零修改原版 ISO）**：向用户坦诚说明当前 `overlay_texts` 覆层实现现状，并提出双路径真汉化方案待用户拍板启动（Path A：`OSGetFontTexel` HLE 原地改写系统字形或替换字形纹理；Path B：在 Vulkan/D3D11 共享 `TextureDecodeFn` 内按 `*mes.eff` CI4 TPL 贴图哈希原地替换为高清中文字体 RGBA8 贴图，彻底消除日文底字与黑底覆盖框）。
- **放弃的备选方案及原因**: 放弃继续堆砌半透明黑框字幕覆层或修改受版权保护的原版 `.iso` 镜像文件。
- **影响范围**: `src/runtime/{vj_main.cpp,vj_runtime_host.hpp,vj_runtime_host.cpp,vj_iso_reader.cpp}`、`DECISIONS.md`、`CHECKPOINT.md`

### DEC-045: 内嵌 MCP `--windowed` 自调试闭环、真正原地汉化（`OSGetFontTexel` + `decode_fn` 贴图原地替换）与双后端回读性能修复
- **状态**: Accepted
- **背景与问题**:
  1. 用户要求使用软件内嵌 MCP 接口自主控制调试，并彻底淘汰“黑底覆盖图层”改为**真正原地汉化**。
  2. 通过内嵌 `--mcp-stdio` 实机接管 `vj_port.exe` 并目视检查 MCP 截图后，定位 3 处实机缺陷：
     - `flush_gx_frame_to_gfx_backend()` 每帧无条件执行 `2562x1440`（14.7 MB）GPU→CPU 回读，拖垮桌面帧率（`165.7 ms/f`）；
     - `OSGetFontTexel` HLE 的 I4 瓦片跨度误用 `stride`（实际 Dolphin SDK 为 `stride/2` = 3 瓦片 = 288 字节），且旧版 `overlay_texts` 在日文底字上叠加半透明黑框并存在 150 帧超时消失穿帮；
     - `Win32VulkanHost::capture_framebuffer_rgba8()` 每次 `GXCopyTex` 回读均重复 `vkAllocateMemory`/`vkFreeMemory` 14.7 MB 暂存缓冲。
- **选定方案**:
  1. **MCP 支持可见窗口实时控制**：`src/runtime/vj_main.cpp` 新增 `--windowed` 参数允许 `--mcp-stdio --windowed` 保持真实 Win32 窗口，并在 `mcp_step_frames()` 中每帧泵送消息；
  2. **按需延迟 GPU 回读 + Vulkan 持久化暂存缓冲**：`VjRuntimeHost` 引入 `fb_readback_dirty_` 仅在 `screenshot` / `framebuffer_info` / `GXCopyTex` 时按需回读，`Win32VulkanHost::Impl` 复用持久化映射的 `readback_buf`；D3D11 2562×1440 4x MSAA 帧耗降至 **`15.3–17.5 ms/f`（~58–65 FPS）**，Vulkan 1.3 从 `169.9 ms/f` 大幅下降；
  3. **真正原地汉化（零覆盖黑框、零日文底字）**：
     - 在 `VjDolphinHle::OSGetFontTexel` 修复 `tile_stride = stride / 2` 并直接翻译为中文（受限于原字槽数防越界）使用 `Microsoft YaHei` Bold 原地光栅化写入原版 I4 字形缓冲；同步精简 `zh_CN.json` 中逐行扫描首行至 17 字零截断；
     - 清空 `append_l10n_overlays()` 的系统字黑底覆层逻辑（`overlay_text_count = 0`）；
     - 在 Vulkan 1.3 与 D3D11 共享的 `decode_fn` 接入 `*mes.eff` CI4 TPL 贴图哈希原地替换管线，命中词条直接输出透明底高清中文漫画 RGBA8 纹理供游戏原版 GX 渲染管线绘制。
- **放弃的备选方案及原因**: 放弃保留黑底 `overlay_texts` 图层或每帧同步回读显存。
- **影响范围**: `src/runtime/{vj_main.cpp,vj_dolphin_hle.hpp,vj_dolphin_hle.cpp,vj_runtime_host.hpp,vj_runtime_host.cpp}`、`src/gfx/vj_vulkan_host.cpp`、`assets/locales/zh_CN.json`、`DECISIONS.md`、`CHECKPOINT.md`

### DEC-046: 按 Claude Opus 根因诊断修复 D3D11 窗口乱码、Vulkan 窗口黑屏死机与桌面场同步卡顿
- **状态**: Accepted
- **背景与问题**:
  1. 真实桌面试玩暴露 3 项严重问题：D3D11 窗口开机及开场 `.h4m` 动画后所有页面出现显存乱码且运行卡顿；Vulkan 1.3 窗口启动黑屏死机；
  2. 经全脱敏英文技术简报咨询 Claude Opus 定位根因并在源码中逐条实锤：
     - `Win32D3D11Host::capture_framebuffer_rgba8()` 在窗口模式于 `Present()` 后调用 `swap_chain_->GetBuffer(0)` 回读 `DISCARD` 后缓冲（内容未定义），被 `GXCopyTex` 写回 `0x80548000` 引发乱码正反馈循环，且每帧反复创建销毁 Staging 纹理；
     - `Win32VulkanHost::handle_window_resize()` 在 `WM_SIZE` `WndProc` 中同步调用 `recreate_swapchain_for_resize()`（含 `vkDeviceWaitIdle`），且 `vkWaitForFences`/`vkAcquireNextImageKHR` 使用 `~0ULL` 无限超时，读回缓冲未申请 `HOST_CACHED`；
     - `VjRuntimeHost::run_desktop_interactive_loop()` 未启用 `timeBeginPeriod(1)` 且按步进而非 VI Retrace 节拍休眠。
- **选定方案**:
  1. **D3D11 窗口回读修复**：`capture_framebuffer_rgba8()` 窗口模式改为直接读取自有非 MSAA `R8G8B8A8_UNORM` 纹理 `efb_resolved_tex_`（彻底不再触碰 `swap_chain_->GetBuffer(0)`），复用持久化 `readback_staging_tex_` 并兼容 BGRA 通道翻转与 `RowPitch`；
  2. **Vulkan 1.3 窗口防死锁与加速**：`handle_window_resize()` 仅置位 `swapchain_dirty` 与目标尺寸、延迟到 `render_frame()` 帧首安全重建；`vkWaitForFences`（2s）与 `vkAcquireNextImageKHR`（100ms）改用有限超时并正确处理 `SUBOPTIMAL_KHR`；读回缓冲优先申请 `HOST_VISIBLE | HOST_CACHED | HOST_COHERENT`；
  3. **桌面 59.94Hz 场同步节拍**：`run_desktop_interactive_loop()` 启用 `timeBeginPeriod(1)` / `timeEndPeriod(1)`，仅在 `vi_retraces` 推进时按 16.683ms 截止时钟精准休眠 + 微秒级尾部自旋，消除 15.6ms Windows 默认时钟抖动；
  4. **MCP 真窗口实测额外捕获并根治 2 处致命隐蔽 Bug**：
     - `Win32VulkanHost::render_frame()` 中 `vk::VkSemaphore sig_sem` 原声明在 `if (!headless_)` 内导致 `si.pSignalSemaphores = &sig_sem` 悬空指针（MSVC `/O2` 下导致所有窗口帧信号量损坏并引发 GPU 队列死锁）；提升至外层作用域并用 `vkWaitForFences` 替代 `vkQueueWaitIdle`、改用三缓冲 `FIFO` 交换链与直读自有 `efb_resolved_img` 后，**Vulkan 1.3 真窗口从永久黑屏死机直接提速至 `16.7 ms/f`（满速 60 FPS）**；
     - `VjRuntimeHost::flush_gx_frame_to_gfx_backend()` 的 `decode_fn` 中 `l10n_dict_.lookup_entry_text(hkey)` 未命中时会回退返回 `hkey` 字符串本身（`"0x..."`），误判为命中并把全游戏贴图渲染成了 `"0x..."` 乱码；改为严格校验 `entry.text != hkey && entry.text != sprite_key` 后彻底消除全屏乱码。
- **放弃的备选方案及原因**: 放弃在 `Present()` 后读取交换链后缓冲或在 `WM_SIZE` 中同步销毁重建 Vulkan 交换链。
- **影响范围**: `src/gfx/{vj_d3d11_host.hpp,vj_d3d11_host.cpp,vj_vulkan_host.cpp}`、`src/runtime/vj_runtime_host.cpp`、`DECISIONS.md`、`CHECKPOINT.md`

### DEC-047: Wave 7 (`VjV11`, `result0051`～`result0060`) 全量合入 + Codex CLI (`gpt-6.2-sol` High) 全仓 Debug 与双后端 GPU 硬件加速升级 (`320/320` 全绿)
- **状态**: Accepted
- **背景与问题**:
  1. 云端 Wave 7（`VjV11`）全部 10 批交付物（`result0051`～`result0060`，30 个全新零冲突文件，`protected_files_touched=[]`）完成回传，涵盖 4 个热点静态重编译模块、热点剖析器、`VjV11InplaceMesTexReplacer`、`.eff` 哈希采集器、60 FPS 性能门禁、`VjV11VulkanSyncGuard` 及 `VjV11H4mAvPacer`；
  2. 需完成全量构建注册、按 `result0059`/`result0060` 审计报告落盘宿主定向修复，并按用户要求调用 **Codex CLI (`gpt-6.2-sol`, `high`)** 执行全仓深度 Debug 与 Vulkan 1.3 / Direct3D 11 双后端 GPU 硬件加速完善。
- **选定方案**:
  1. **Wave 7 零冲突合入与宿主接线**：解压全部 30 个文件，在 4 个子目录 `CMakeLists.txt`、`scripts/vj_build_windows.bat`（含 `vj_all.rsp` 与 8 项新测试 EXE 链接）及 `.github/workflows/windows-build-and-release.yml` 注册对齐（`313/313/313`）；在 `src/gfx/vj_vulkan_host.cpp` 接入 `VjV11VulkanSyncGuard`、超时 `vkQueueWaitIdle` 防 `vkDestroyFence` 竞态、单样本 EFB 回读保护与持久化帧内 Scratch 缓冲；在 `src/runtime/vj_runtime_host.cpp` 修复 `active_gfx_backend_name() == "Direct3D11"` 大小写错配、接入 `VjV11H4mAvPacer` 单场单 Present 去重与 `VjV11InplaceMesTexReplacer` LRU 原地汉化缓存；将 `src/runtime/vj_ppc_runtime.hpp` 的 `kFastHookEnd` 改写为 `kFastHookBase + 0x00200000u` 以保持零硬编码地址反哺合规；
  2. **Codex CLI (`gpt-6.2-sol` High) 全仓 Debug 与 GPU 硬件加速**：
     - **运行时与同步修复**：将 `GXCopyTex` 抓帧与 `Present` 解耦，Vulkan 在命令缓冲/提交失败时安全回收状态且不悬空等待未提交 Fence，双后端安全延迟 Resize；H4M/GX Present 去重严格绑定 VI 场并在输出成功后记账；本地化光栅器单次注册并通过 MCP 暴露未映射 CI4 候选；修复调色板切换与 EFB 拷贝后的陈旧贴图复用，并清零全部 MSVC `/W4` 残留告警（`0` 错误 `0` 警告）；
     - **Vulkan 1.3 & Direct3D 11 GPU 硬件加速**：Vulkan 实现每帧持久映射几何/Uniform/上传缓冲动态扩容、Fence 完成后回收描述符集与池水位门禁；D3D11 实现 `WRITE_DISCARD` 几何缓冲动态扩容与 D3D11.1 常量缓冲区间流式更新；双端统一有界 LRU 纹理缓存、暴露适配器/MSAA/状态/缓存/绘制统计，并全程走硬件混合/逻辑运算、MSAA Resolve、FXAA、Gamma 与胶片特效管线；
  3. **实测验收**：MSVC x64 `/std:c++20 /W4` 构建 **0 错误 0 警告**；`tools/ci_local_verify.py --check-sync` (`build/wave7_ci_final.json`) 返回 **`320 / 320 PASSED`（`0` 失败、`0` 跳过）**；`ngc_audit`（5,854+73 锚点 0 违规）与 `vj_template_backport_exporter --dry-run` 全过；`vj_v11_mes_hash_harvester.py` 实机采出 34 个 `/core/*mes.eff`；Stage 1 实机 `2562x1440 16:9` 匹配帧中胶片颗粒与齿孔全宽渲染将双端接缝评分从 **`0.679` 降至 `0.025`**（`seam_detected: false`），双后端像素对等 **`PSNR 80.03 dB`、`MAE 0.0005`**。
- **放弃的备选方案及原因**: 放弃忽略历史 `/W4` 告警或保留每帧 CPU 分配/临时缓冲重建路径。
- **影响范围**: `src/{decompiled,gfx,l10n,runtime}/*`、`tests/vj/*`、`tools/vj_v11_*.py`、`docs/V11_*.md`、`scripts/vj_build_windows.bat`、`.github/workflows/windows-build-and-release.yml`、`DECISIONS.md`、`CHECKPOINT.md`

### DEC-047 — Wave 7 帧提交恢复与双后端 GPU 资源复用

- **状态** Accepted
- **帧生命周期**。GXCopyTex 走独立 EFB 绘制、解析和回读路径。Vulkan 仅为输出帧获取交换链图像。成功获取图像后若录制或提交失败，状态回到 Idle，重建时在获取结束后更换原信号量。回读使用带有限等待的持久围栏。D3D11 延迟处理 resize，DXGI 遮挡时保留已渲染的诊断帧。
- **GPU 资源**。Vulkan 每帧槽持久映射顶点、索引、动态 UBO 与纹理上传缓冲，按需增长，围栏完成后回收描述符。D3D11 按需扩容动态 VB/IB，支持时使用 D3D11.1 常量缓冲分段绑定。两端 GX 纹理缓存使用 256 MiB RGBA 载荷预算和 LRU，并纳入 TLUT 内容哈希。GX 颜色写掩码、深度比较、原生混合、硬件解析及 EFB 后处理统一由 GPU 执行。
- **VFX 真宽屏**。同帧 GX 证据确认重复采样的半透明 CMPR 胶片颗粒，以及成对逐块绘制的调色板齿孔条被钳入 4:3。两端共享分类规则，使这些原版 GPU 批次铺满 EFB，同时保留普通 HUD 的安全区。16:9 的同帧接缝检测从 0.67907 降至双端的 0.02481。
- **运行时**。H4M 和 GX 按 VI 场去重，输出完成后登记，启动和重置诊断独立更新。高清贴图栅格器只注册一次，未映射的 CI4 候选通过 `l10n_diag` 暴露。适配地址集中在游戏适配头，公共头不直接引入 Win32 系统头。
- **验收**。指定 9 项检查和本地 CI 320/320 通过。AMD Radeon 双端完成 2× MSAA 与 4,102 个批次、8,204 个三角形的压力测试，也通过窗口最小化、尺寸重建与 EFB 回读验证。D3D11 窗口会话报告 DXGI 遮挡，无法用该测试证明实际屏幕显示。实机菜单和诊断启动、步进、重置通过，录得的 VFX 按键探针未确认 V-Watch 三种能力激活。

### DEC-048: Wave 8 (`VjV12`, `work0061`～`work0068`) 终局解锁与 Phase 5 收尾任务云端派发
- **状态**: Accepted
- **背景与问题**:
  1. `DEC-047` 实现 `320/320` CI 全绿、双后端 GPU 硬件流式加速与 16:9 胶片接缝消除（`0.679 -> 0.025`）后，剩余核心缺口聚焦于：(a) 6 大实机支柱仍有 3 项未解锁（`boot_and_progressive_scan_l10n` 需兼容 `overlay_text_count == 0` 的真原地汉化、`live_forest_combat_and_x03_arena`、`vwatch_transformation_and_vfx` 主动 Slow/Mach/Zoom）；(b) `v11_perf_gate_report` 存在 NTSC `59.94 Hz (16.683ms)` 阈值过紧与淡入黑帧误判；(c) `v11_mes_harvest.json` 虽已采出 34 个 `/core/*mes.eff` 但尚未多阶段采集 `unmapped_candidates`；(d) Phase 5 净室模板反哺验证、`ngc-winport-kit` Skill 演进总结与最终发布门禁汇总尚待成套工具化。
  2. 用户指示自主判断优先级并派发网页端任务，且在网页端提示词开头明确要求使用**深度思考模式**完成任务。
- **选定方案**:
  1. 在 `G:\My Drive\AGY_Work_Hub\Viewtiful_Joe\work0061`～`work0068` 原子投递 **8 批高密度零冲突 Wave 8 (`VjV12`) 任务**（`WAVE8_VERIFIED=8 BAD=0`，每批 2 文件 / 5.7–19.0 KB，纯新增文件 `protected_files_touched=[]`，零版权资产）：
     - `work0061`：`tools/vj_v12_vwatch_unlock_driver.py`（Stage 1 `×03` 锁区 + V-Watch Slow/Mach/Zoom 6 大支柱实机驱动）；
     - `work0062`：`tools/vj_v12_dual_backend_60fps_gate.py`（NTSC 59.94Hz 校准双端 60 FPS 与 DXGI 遮挡感知门禁）；
     - `work0063`：`tools/vj_v12_mes_eff_live_harvester.py`（多阶段 `/core/*mes.eff` CI4 TPL 哈希采集与热绑定模板生成器）；
     - `work0064`：`src/gfx/vj_v12_vwatch_vfx_guard.{hpp,cpp}`（V-Watch Slow/Mach/Zoom 16:9/21:9 胶片遮罩与卡通描边守护器）；
     - `work0065`：`assets/locales/patches/vj_patch_v12_vwatch_combat_ui.json`（+80 对称三语 V-Watch 觉醒/战斗/桌面 UX 漫画词库补丁）；
     - `work0066`：`src/runtime/vj_v12_desktop_hud_hotkeys.{hpp,cpp}`（零动效桌面 F5/F9/F10/F11/F12 快捷键与静态状态条状态机）；
     - `work0067`：`tools/vj_v12_template_backport_verifier.py`（Phase 5 `ngc-winport-template` 净室反哺扫描校验器）；
     - `work0068`：`tools/vj_v12_final_release_assembler.py` + `docs/V12_SKILL_EVOLUTION_AND_RELEASE_CHECKLIST.md`（终审发布门禁聚合与 Skill 演进总结）。
  2. 网页端统一使用 **Gemini 4 Neon（深度思考模式）** 连续执行，回传 `result0061`～`result0068` 后由本机主对话统一验收、编译、执行 V-Watch 实机解锁回归并推进 Phase 5 收尾。
- **放弃的备选方案及原因**: 放弃继续堆砌低价值冗余模块或绕过实机 V-Watch 校验直接强行解锁发布门禁。
- **影响范围**: `DECISIONS.md`、`CHECKPOINT.md`、`G:\My Drive\AGY_Work_Hub\Viewtiful_Joe\work0061..work0068`

### DEC-049 — Wave 8 本机验收与实机证据门禁

- **状态** — Accepted（2026-12-04）
- **MCP 契约**。后端、宽高比和语言由进程启动参数确定。手柄输入显式按下、步进和释放。工具校验 GVFJ08 Revision 0，使用有超时的共享 stdio 客户端，并消费结构化响应。运行时增加实际 GPU 后端、输出计数、DXGI Present 状态、原位字形计数和 AX 非零采样等只读诊断。
- **图像与性能**。逐行扫描提示使用原位字形计数、零文字覆层和实拍画面共同验收。实测提示的白字只覆盖宽屏画面的一小部分，采用独立于战斗画面的亮度阈值。帧耗时取 MCP 步进期间每个实际完成输出的墙钟时间。D3D11 遮挡情况下保留 EFB 回读证据，窗口呈现与双端性能对等门禁维持未通过。
- **汉化采集**。完整 FST 与独立 ISO 探针一致，GVFJ08 Revision 0 有 128 个 `/core/*mes.eff` 容器。CI4 候选计数取多次累计快照中的最大值，记录首次采样阶段。单凭哈希无法确定来源容器、文本语义或原版配色。
- **发布与隔离**。发布门禁读取实际 CI 和审计报告，要求零跳过、实机证据、已核验的素材与模板候选。候选扫描覆盖头文件及实现文件。Wave 8 实拍放在忽略的 `media/showcase/raw/` 下，`scratch/` 的本地脚本与协同导出也从 Git 候选中隔离。保留 DEC-004 零动效规则、DEC-011 的本地证据隔离与 DEC-027 的干净手写核心放行规则。

### DEC-050: 确立“云端深度思考执行 → 本地验收 → Codex CLI Debug 审核 → 并入项目”默认标准流程
- **状态**: Accepted（2026-12-04）
- **背景与问题**: 云端批量交付物在离线沙盒中无法运行 MSVC `/W4` 编译与真实 ISO `--mcp-stdio` 回归，易残留协议参数偏差或边界缺陷；Wave 7 与 Wave 8 实测均证明，先本地初验注册再交由本机 **Codex CLI (`gpt-6.2-sol` High)** 执行深度 Debug 审核与实机修复能显著提升一次全绿率与代码质量。
- **选定方案**: 按用户明确指令，将以下流程固化为后续所有云端批次的**默认标准流水线**：
  1. 派发云端任务时，在提示词开头明确要求使用**深度思考模式（Deep Thinking Mode）**；
  2. 云端回传 `resultXXXX` 后，本地先做合规验收（`00_DONE_REPORT.json`、`protected_files_touched=[]`、零版权/冲突）并完成 CMake / `vj_build_windows.bat` / CI YAML / 词典合并接线；
  3. 自动发送给本机 **Codex CLI** 执行全量 Debug 审核、修复、MSVC `/std:c++20 /W4` 编译、`ci_local_verify.py --check-sync` 及实机 ISO 回归；
  4. 复核 Codex CLI 报告与改动、确认零版权/零越界后正式并入项目并同步更新 `DECISIONS.md` 与 `CHECKPOINT.md`。
- **放弃的备选方案及原因**: 放弃未经 Codex CLI Debug 审核即直接收口云端离线产物。
- **影响范围**: `AGENTS.md`、`DECISIONS.md`、`CHECKPOINT.md`

### DEC-051: 收束为 Vulkan 1.3 单主力渲染后端，暂时冻结 Direct3D 11（按需另行添加）
- **状态**: Accepted（2026-12-04 · 局部调整 `DEC-005` 双后端硬性门禁）
- **背景与问题**: 同时维护 Vulkan 1.3 与 Direct3D 11 双后端并强制双端像素对等与双倍实机回归会显著增加图形层开发、Codex 审核与实机验证消耗；且后台自动化窗口会话下 D3D11 持续报告 `DXGI_STATUS_OCCLUDED`，拖慢终审收敛。用户明确裁决：**选择 Vulkan 1.3 作为唯一主力后端，Direct3D 11 暂时停止维护与门禁要求，后续按需要另行添加**。
- **选定方案**:
  1. **Vulkan 1.3 唯一主力**：所有后续渲染特性、V-Watch 主动 VFX（Slow/Mach/Zoom）宽屏遮罩、原地汉化、60 FPS 性能门禁、实机采图与发布门禁均仅以 **Vulkan 1.3** 为准；
  2. **Direct3D 11 暂冻不删库**：保留既有 D3D11 源码与既有单测编译通过（避免无谓破坏 `322/322` 构建基线），但**停止 D3D11 新功能同步、停止 D3D11 实机回归与双端 PSNR 对等阻塞**，待未来明确需要时再另行启用；
  3. **门禁同步**：后续 Wave 9 / 发布门禁脚本（`vj_v12_dual_backend_60fps_gate.py`、`vj_v12_vwatch_unlock_driver.py`、`vj_v12_final_release_assembler.py`）支持/默认以 `vulkan` 单主力判定通过。
- **放弃的备选方案及原因**: 放弃继续在剩余阶段强制双端同步开发与双倍回归；放弃立即删除全部 D3D11 历史代码导致大量既有单测重构开销。
- **影响范围**: `AGENTS.md`、`DECISIONS.md`、`CHECKPOINT.md`、`tools/vj_v12_*.py`、`src/gfx/`

### DEC-052: Wave 9 (`VjV13`, `work0069`～`work0074`) Vulkan 1.3 单主力终局收口云端派发
- **状态**: Accepted（2026-12-04）
- **背景与问题**: 依据 `DEC-051` 切换为 Vulkan 1.3 单主力后端后，剩余阻断项仅剩 3 处明确缺口：(1) Vulkan 60 FPS 门禁与 6 支柱 V-Watch 驱动需解除冻结 D3D11 阻断并加长 Stage 1 `×03` 清场与 AX 软限幅校验；(2) `v12_backport_verify.md` 检出的 3 份含 `GVFJ08`/`0x800E1D58` 字面量文件需以 100% 净室通用底座模块替代；(3) `VjV12VWatchVfxGuard`/`VjV12DesktopHudHotkeys` 宿主接线与 67 个已采 CI4 哈希绑定工作流待落地。
- **选定方案**: 在 `G:\My Drive\AGY_Work_Hub\Viewtiful_Joe\work0069`～`work0074` 原子投递 6 批超聚焦 Wave 9 (`VjV13`) 任务（`WAVE9_VERIFIED=6 BAD=0`，每批 2 文件 / 9.9–12.4 KB，纯新增 `protected_files_touched=[]`），按 `DEC-050` 由网页端 **Gemini 4 Neon（深度思考模式）** 执行，回传后经本地初验接线再送 **Codex CLI** 深度 Debug 审核与实机验证后并入项目。
- **放弃的备选方案及原因**: 放弃继续派发 D3D11 同步任务或低价值冗余模块。
- **影响范围**: `DECISIONS.md`、`CHECKPOINT.md`、`G:\My Drive\AGY_Work_Hub\Viewtiful_Joe\work0069..work0074`

### DEC-053 — Wave 9 MCP 契约、Vulkan 实机证据与净室持久化

- **状态** — Accepted（2026-12-04）。
- **实机契约**。VjV13 工具复用内嵌 stdio 客户端和 Wave 8 已验证的 GVFJ08 Revision 0 入口。后端、语言与宽高比在启动时选择，`step_frames` 与 `inject_pad` 驱动运行，`screenshot` 与结构化诊断提供证据。窗口性能门禁在确认逐行扫描提示与标题菜单状态后，分别按完成输出计数采 30 个样本。宽屏矩阵使用硬件 Vulkan 的离屏帧缓冲，分别报告两种宽高比与三种能力的按下和释放状态。
- **音频**。Vulkan 路径复用现有 AX 软限幅算法，在 PCM16 转换前处理并记录非零采样、软限幅次数、削波与峰值。进程存活和完成步数提供本次实机 soak 的范围。冻结后端沿用既有渲染基线。
- **净室与发布**。净室存档和启动器设置使用同目录暂存与替换，验证失败时保留上一个有效文件。反哺校验扫描新模块头文件与实现。CI4 绑定只接受来自实机采集且经核验的三语数据。发布汇总必须看到两种 Vulkan 宽高比的完整支柱证据，并按 DEC-051 检查 Vulkan 展示素材及 Git 暂存候选。
- **验收**。窗口性能通过，16:9 和 21:9 各通过 4/6 实机支柱。×03 清场与 Slow/Mach/Zoom 激活缺少证据，M5 Vulkan 全流程素材仍待归档。发布裁决为 `LOCKED`，详见 `CHECKPOINT.md`。

### DEC-054 — Wave 10 离线工具验收与净室归档

- **状态** Accepted（2026-12-04）。
- 战斗工具复用 stdio MCP 客户端与已验证的 Stage 1 入口。按内嵌服务的参数格式读取大端内存、注入整数摇杆与扳机、步进及捕获 BMP。缺失的内存观测保持未知，清场及 V-Watch 激活由实测状态判定。
- 独立桌面集成器在首帧前将已保存的宽高比设置到宿主。快速存档选槽使用实际环槽数量。M5 工具仅将存在的 Vulkan 1.3 素材计入已验证覆盖。
- 净室归档在打包前复核源码和模板的空 `iso_path`。ZIP 使用已审核字节和固定元数据，报告中记录 SHA-256。本轮验收限于构建、离线测试和归档，DEC-051 的实机发布门禁继续适用。

### DEC-055: Stage 1 `×03` 实机清场突破、M5 Vulkan 1.3 2×2 展示图归档与 DEC-051 门禁推进至 6/7 PASS
- **状态**: Accepted（2026-12-04）
- **背景与问题**: Wave 10 离线工具与净室归档经 Codex CLI 审校全绿后，尚缺 Stage 1 `×03` 实机清场与 M5 Vulkan 1.3 展示素材两项实机证据以推进 `DEC-051` 终审门禁。
- **选定方案**:
  1. **MEM1 坐标锁敌与 Stage 1 `×03` 实机清场**：通过 `--mcp-stdio` 差分扫描锁定 Joe 大端 `float32` 实时坐标（`0x802C3618` 局部 X / `0x802C728C` 世界 X），在 Vulkan 1.3 `16:9` 实机中成功击破 Stage 1 `×03` 锁定区（`X_world=3958.75 -> 4522.72`，`V=270`，越过荆棘）并推进至 `×04` 区域（`X_world=5856.99`），完整截图存留于 `build/vwatch_tracked_run/`；
  2. **M5 Vulkan 1.3 2×2 展示图拼合与清单登记**：以 `tools/vj_v14_vulkan_m5_showcase_assembler.py` 拼合 4 帧已验证 Vulkan 1.3 实拍（`16:9 x03` / `16:9 x03 cleared` / `16:9 x04` / `21:9 ultrawide`），目视核验无瑕疵后归档至 `media/showcase/m5_vulkan_stage1_showcase_2x2.png` 并登记 `SC-M5-02` 至 `media/showcase/MANIFEST.md`（汇编器复跑返回 `verdict: "PASS", blockers: []`）；
  3. **DEC-051 发布门禁推进至 `6/7 PASS`**：复跑 `tools/vj_v13_vulkan_release_assembler.py`（`build/wave10_live/release/v13_vulkan_release_gate.md`），仅余最后 1 项阻塞 `vulkan_vwatch_6pillar`（在 `×04` 之后抵达 Captain Blue 获取 V-Watch 并实测 Slow/Mach/Zoom）。
- **影响范围**: `media/showcase/m5_vulkan_stage1_showcase_2x2.png`、`media/showcase/MANIFEST.md`、`DECISIONS.md`、`CHECKPOINT.md`

### DEC-056 — GX FIFO 与 PPC 解释器热路径优化

- **状态** Accepted（2026-12-04）。
- GX 按绘制批次预计算光源、矩阵和顶点属性状态，按批扩容后写入顶点与索引。索引属性使用经边界检查的 MEM1 指针，贴图坐标诊断每批记录一次，取该批最后一个顶点的矩阵状态。
- PPC 的单步与预算执行共用同一分派循环，常见指令内联取指、快速钩子查表和 MEM1 访问。内存映射 I/O、内存别名及跨边界访问继续通过原有内存接口处理。
- MSVC C++20 /W4 构建零错误、零警告。本地 CI 325/325，零失败、零跳过，NGC 审计零违规。离线合成输入的前后输出摘要一致。窗口 Vulkan 实机帧耗时待复测。

### DEC-057 — GX 相邻绘制合批与 PPC 指令预解码

- **状态** Accepted（2026-12-04）。
- GX 合并索引连续且渲染状态逐字段一致的透视批次。比较包括两级纹理与 TLUT、视口、裁剪和像素引擎状态。正交绘制保留原有边界，供 HUD、VFX 与成对胶片条分类。接近宿主上传上限时保留单次绘制边界。
- PPC 复用 2 MiB 快速钩子窗口，以 12 字节条目延迟缓存 42 种常用操作。每次取指直接比较指令的原始字节，客体代码写入与内存重载触发重新解码。其余操作沿用通用解码，钩子、执行计数及回溯沿用原接口。
- 760,000 条指令的合成基准中，9 组交替前后测的进程内最佳耗时中位数为 3.028 → 2.715 ms，下降 10.3%。原基准与扩展操作码矩阵的前后摘要一致。依本次离线验收范围，Stage 1 窗口 16.6 ms 帧耗时目标仍待实测。
- Windows 构建脚本通过 DEC-015 的 MSVC C++20 /W4 回退路径完成，零错误、零警告。离线 CI 325/325，零失败、零跳过。构建清单各 318 项对齐，NGC 审计零违规。

### DEC-058 — 桌面 VI 呈现、PPC 快速解码与 AI DMA 音频时钟

- **Superseded by DEC-063** for the desktop instruction slice, VSync present policy and WinMM pacing.
- **状态** Accepted（2026-12-04）。
- 桌面每次最多执行 250,000 条主线程客体指令，再处理输入与音频。仅在实际发生 VI 场切换且启用限帧时等待对应区域的场截止时间。XInput 与 WinMM 按端口独立退避一秒。启用垂直同步时使用 FIFO，关闭时依次选择表面支持的 MAILBOX、IMMEDIATE 或 FIFO。仅在 GX 没有提供该场图像时转换客体 XFB。
- 扩展通用 PPC 预解码，覆盖成对浮点运算、量化访存、索引访存、整数、条件寄存器及浮点指令。分支目标按实际取指地址计算。保持原始指令字校验、MMIO 分派与客体自修改代码的可见性。离线用相同指令对比缓存路径和通用路径的寄存器位模式、条件位及内存写入。
- 原版片头由客体解码，AX 初始化负责启动 AI，影片随后注册回调并设置物理 MEM1 缓冲区。以实际消耗的字节推进 DMA，在块边界送达中断，屏蔽期间锁存。客体 32/48 kHz 时钟独立于宿主固定的 48 kHz 输出。桌面根据 WinMM 已完成的缓冲区补充 PCM，离线步进由 VI 场时长累计 5 ms 音频子帧。

### DEC-059: Wave 11 (`VjV15`, `work0079`～`work0086`) 零版权本地全量 PPC→C++20 AOT 静态重编译工具链云端派发
- **状态**: Accepted（2026-12-04）
- **背景与问题**: 经 `DEC-058` 实测，Vulkan 图形侧（`copy_tex + fifo + flush_vk + audio`）合计仅 ~5 ms/帧，但 Stage 1 每 VI 场含工作线程与回调共执行 **200 万条 PPC 分发**，解释执行仍占 `12.10 ms/帧`（总帧耗时 `17.97 ms` / ~55.6 FPS）。为彻底达到全场景锁死 60+ FPS（目标 `< 8 ms/帧`）且严守零版权不变量（严禁将任何反编译游戏 C++ 源码上传云端或提交 Git），需要构建一套可在用户本机直接从合法 ISO 生成原生 C++20 函数的自动化静态重编译工具链与运行时。
- **选定方案**: 在 `G:\My Drive\AGY_Work_Hub\Viewtiful_Joe\work0079`～`work0086` 原子投递 8 批 Wave 11 (`VjV15`) 零版权纯新增任务（`WAVE11_VERIFIED=8 BAD=0`，每批 2–3 文件 / 5.1–22.7 KB，`protected_files_touched=[]`，提示词开头按 `DEC-050` 明确要求开启**深度思考模式**）：
  - `work0079`: Gekko PPC 750CL 全指令解码器与函数 CFG 分析器（`tools/vj_v15_ppc_isa_decoder.py`）
  - `work0080`: 分片 PPC→C++20 原生代码生成器（`tools/vj_v15_ppc_to_cpp20_emitter.py`，输出强制隔离在 `.gitignore` 的 `build/generated_aot/`）
  - `work0081`: O(1) AOT 分发运行时与内联 Gekko 辅助库（`src/runtime/vj_v15_aot_dispatch_runtime.{hpp,cpp}`）
  - `work0082`: AOT vs `PpcInterpreter` 逐位锁步等价性验证器（`tools/vj_v15_aot_lockstep_verifier.py`）
  - `work0083`: Dolphin SDK 数学/向量/矩阵/四元数/字符串原生 C++20 加速套件（`src/runtime/vj_v15_sdk_native_math_mem.{hpp,cpp}`）
  - `work0084`: 一键本地零版权 ISO 内存提取 → 分片生成 → MSVC `/O2 /MP` 静态库管线（`tools/vj_v15_aot_build_pipeline.py`）
  - `work0085`: 零常驻开销 PPC 函数热点剖析器（`src/runtime/vj_v15_pc_hotspot_profiler.{hpp,cpp}`）
  - `work0086`: AOT 端到端离线测试与双语架构手册（`tests/vj/test_v15_aot_e2e_pipeline.py` + `docs/V15_AOT_STATIC_RECOMPILER_ARCHITECTURE.md`）
- **影响范围**: `DECISIONS.md`、`G:\My Drive\AGY_Work_Hub\Viewtiful_Joe\work0079..work0086`

### DEC-060 — Wave 11 本机 AOT 分发与 SDK 入口优先级

- **状态** Accepted，2026-12-04，落实 DEC-059。逐块读取代码字节和停止标志的策略自 DEC-061 起为 Superseded。
- Blanket exclusion of the 829 matched SDK entries — **Superseded by DEC-062** for expanded local AOT builds. The runtime HLE priority rule remains active.
- 发行与无镜像 CI 默认使用解释器。本地 Release 可通过 `VJ_ENABLE_LOCAL_AOT=ON` 链接用户自行生成的静态库，`VJ_DISABLE_AOT=1` 可在同一个可执行文件内切换回解释器。
- 分支将 Gekko 的真实下一 PC 交回运行循环。基本块执行前检查剩余预算、停止请求、活动 HLE 入口及当前客体代码字节。内存访问单独检查，使下一条指令立即看到自修改；未覆盖指令在原 PC 解释执行。每条已执行指令计四个时基 tick。
- 构建默认读取符号清单同目录的 SDK 匹配表，并应用 denylist；SDK 原生函数沿用已验证入口的注册路径。GVFJ08 rev 0 的 829 个匹配入口全部排除。5,025 个函数、16 个分片通过 MSVC x64 C++20 /O2 /MP /W4 /WX。静态可生成指令 457,649 / 457,881。
- 本机零镜像启动通过，CI 327 / 327，版权、非入口 HLE 与静态启动器审计零违规。Vulkan 16:9 的 Stage 1 A/B 回归中，七张 BMP 逐字节相同。两段实机叶函数通过八个返回哨兵锁步用例。全函数等价性与 Stage 1 帧耗时仍需单独测量。
- 生成源码、库、链接该库的可执行文件及实机证据均保存在被忽略的 `build/`。

### DEC-061 — V15 基本块校验缓存与连续分发

- **状态** Accepted，2026-12-05。依据本轮明确需求调整 DEC-060 的校验与停止轮询频率。
- 生成器按 CFG 基本块合并可执行指令，并在解释器回退处切分。每个成功执行的区段一次结算指令数和时基。写入可能触及指令或 FIFO 回调时，将已执行前缀结算到精确 PC，退回未执行的预算，再由解释器执行该条写入。
- 活动 hook 始终优先。一个基本块首次进入时检查全部入口槽及客体代码字节。注册和清除 hook、重置内存、加载 DOL、执行 `icbi`、写入可能覆盖的代码区以及恢复内存快照都会使后续执行重新验证。连续的编译块共享预算，每累计约 4,096 条指令轮询停止标志。
- 诊断使用生成时已知的末指令常量，保持 `StepResult` 的 PC 和指令字语义。生成库注册符号升级至 v3，以便链接器识别旧库。
- 代码与实镜像派生产物继续分离。基准配置、编译日志、目标文件调用检查、状态对照和实镜像回归证据保存在本机忽略目录 `build/v15-block-bench/`。

### DEC-062 — Desktop EFB feedback, DMA ownership and movie pacing

- **Superseded by DEC-063** for the desktop option to hold a changed movie XFB and for physical WinMM queue depth.
- Full-screen orthographic feedback uses the widescreen viewport only when its bound GPU image is a completed full-EFB copy and the draw covers the guest display. Record cache provenance at successful submission, synchronize overwrites with fragment reads, and invalidate GPU copies on CPU replacement. Ordinary HUD and dialogue continue to use the safe area.
- Per the desktop bug report, refine DEC-058's queue-driven mixing. Each guest AI descriptor can be consumed once. DMA completion may immediately arm a new descriptor, including the same address. Guest VI advances the mixer by exact rational field durations. WinMM depth controls desktop pacing and starts playback once after priming. During late raw-DMA movie playback, the desktop can hold the previously presented XFB for up to three additional fields while the guest decodes every picture.
- GVFJ08 rev 0, Vulkan 2x. Both 16:9 and 21:9 reached Stage 1. At 16:9, the left seam's mean adjacent-column difference in the forest transition fell from 4.189 to 0.846 on the 8-bit RGB scale. The camera background and ordinary HUD are visible in the archived combat frames.
- The opening track advertises 32,028 Hz. The guest programs the 32,000 Hz DSP selector, with WinMM fixed at 48,000 Hz. Across VI 102–4959 all 2,427 measured descriptor writes were latched once, no interior 5 ms block was silent and no adjacent block with an AC component was duplicated. In the filtered-build baseline, the physical ring emptied 159 times in the movie, first at VI 422. The Stage 1 route had zero DMA samples after Title and up to seven active AX voices. Local traces and measurements are in `build/fix_verify/`.
- In a separate uncapped 2× Vulkan throughput run with VSync off, 4,856 movie fields represented 80.998 seconds and took 76.659 seconds overall. The worst uninterrupted loss against the real-time schedule was 2.988 seconds. The present 120 ms queue cannot cover that interval. This benchmark measures production timing only.
- The desktop baseline above reused the 16 shards built with DEC-060's SDK exclusion.

#### DEC-062 amendment — Local AOT coverage of unhooked SDK functions

- Accepted by explicit user approval. Use `--include-unhooked-sdk` for full local AOT builds. SDK matches still define function boundaries and verified denylist entries still apply. The default adjacent-table filter and explicit `--sdk-matches` option remain available to reproduce filtered builds.
- Runtime dispatch consults the live hook slot at entry and validates every slot in a compiled block before caching it. Changing hooks invalidates this cache. The local AOT library may therefore include code for a registered entry while the hook retains execution priority.
- GVFJ08 revision 0 produced 5,854 functions in 16 shards. All 829 SDK matches, including all 25 entries identified as `hvqm4dec.o`, have registry entries. MSVC compiled 511,075 statically lowered instructions with 309 interpreter fallbacks. Generated code and the linked executable remain local to the ignored `build/generated_aot/` tree. The ordinary Release uses the interpreter.
- The expanded build passed the paced desktop opening with zero underruns and zero drops over VI 102–4959. PCM matched the baseline across all 15,560,640 bytes. In the separate uncapped run, 80.998 guest seconds took 49.615 wall seconds and the largest continuous shortfall was 0.390 seconds. See `build/generated_aot/sdk-av/` and `build/generated_aot/sdk-throughput/throughput.json`.

### DEC-063 — 4K desktop EFB copies, Vulkan presentation and WinMM pacing

- Accepted on 2026-12-05 for Windows desktop playback. The active display runs at 3840×2160 and 60000/1001 Hz on AMD Radeon(TM) Graphics. Tests use the 5,854-function AOT build, GVFJ08 revision 0, a visible game window and the physical WinMM endpoint.
- The supplied boot trace charged 15.41 ms to a 512×448 RGB565 copy. Instrumentation found no pending geometry before the copy and a dirty EFB after presentation. The CPU waited for the previous GPU submission, read the resolved 2560×1440 RGBA image (14,745,600 bytes) and sampled and tiled 229,376 guest pixels. The display-copy clear now supplies its latched color for a fully covered rectangle with complete RGB565 tiles. Other content retains the GPU-copy and readback paths.
- Keep two independently fenced presentation slots. Each owns its command and upload resources, including persistent mapped XFB staging and a sampled movie image. Three observed EFB feedback copies per VI motivated six separate copy submission slots. The graphics queue orders the transfers. Check the fence before blocking on reuse. Fixed-size movie uploads reuse allocations. Explicit readback and swapchain lifecycle operations retain their required synchronization.
- Default to 2× internal scale, MSAA off and FXAA enabled. Higher settings remain selectable. On this surface, FXAA and overlays render at 1708×960 followed by one filtered hardware blit to 3840×2160. Prefer MAILBOX with VSync, then FIFO_RELAXED and FIFO. The AMD window selected FIFO_RELAXED with three images requested. The uncapped test selected IMMEDIATE.
- Step to a VI yield with the configured instruction budget (default 2,000,000). Count profiler fields at retrace and cap desktop input polling to one sample per 7 ms. Charge rendering and presentation to one absolute VI deadline. All changed XFBs remain eligible for presentation. WinMM uses 64 slots, a 40-block target and a 36-block startup prime. When paced VSync runs low, the physical 48 kHz stream can stretch by up to 2% with interpolation. Guest DMA, VI sample accounting and captured guest PCM retain their original clocks.
- The supplied trace ends during the opening. For whole-sequence comparisons, the local reference executable links the pre-change renderer, mixer, AOT library and entry point with the pre-change runtime loop instrumented for VI timing and the same controller recording. Stage 1 comparisons span VI 3630–4530 during movement and attacks. Movie comparisons span VI 102–4959. Gameplay frame rates use successful presentation submissions timestamped at VI completion.

#### Measured on the active 4K Radeon desktop

| Metric | Pre-change | DEC-063 |
|---|---:|---:|
| Boot RGB565 copy, 30-field window ending at field 60 | 15.41 ms (supplied trace) | 0.07 ms |
| Opening, VI fields/s | 59.884 | 59.943 |
| Opening, WinMM underruns / drops | 3 / 0 | 0 / 0 |
| Stage 1, successful presents/s over 900 fields | 55.829 | 58.852 |
| Stage 1, field-completion p95 / p99 | 23.06 / 38.36 ms | 23.50 / 30.49 ms |
| Stage 1, WinMM underruns over combat window / entire route | 17 / 115 | 1 / 1 |
| Uncapped Stage 1, mean / worst 30-field total | 16.04 / 19.87 ms | 10.46 / 12.32 ms |

- A timed synchronous run isolated the driver back-pressure in `vkQueuePresentKHR`. A desktop worker now submits presentation on a second queue from the same graphics family where available. Image acquisition, resize and destruction collect the prior result. On single-queue hardware graphics submissions also collect it. Per-image semaphores protect swapchain reuse. Completed-frame telemetry counts successful driver returns. The AMD run used a separate queue. In combat, the driver-return intervals had a median of 15.00 ms, p95 of 31.36 ms, and p99 of 33.49 ms. These timings exclude panel scanout.
- Stage 1 issued 900 GX frames across 900 VI intervals and ran with 0 full-ring drops. The uncapped run produced 93.47 fields/s, with 1 of 30 30-field windows at or above 12 ms. It recorded 0 underruns and 1077 full-ring drops within the window as production exceeded the audio device rate. The display's physical ceiling is 59.94006 Hz. The combat trace still includes late fields.
- At VI 4203 in the final default-preset run, the driver spent 200.37 ms in a present call and the guest field took 268.34 ms. The prior field had 30 queued 5 ms buffers. The physical queue emptied once. The same release and inputs on a second paced run produced 59.453 presents/s with 0 whole-route underruns and 0 drops. With only VSync disabled and the guest limiter still enabled, the isolated control produced 59.953 presents/s, 0 route underruns and 0 route drops. IMMEDIATE permits tearing.
- The H4M header describes 2,432 pictures at 33.367 ms per picture. Across VI 102–4959, all 2,427 audio descriptors were latched and all 16,209 audio blocks reached WinMM. Opening guest PCM matched the reference byte for byte. The movie's successful present-return intervals had a median of 33.27 ms and p95 of 40.25 ms. Identical XFBs may persist across multiple fields.
- Both MSVC 2022 C++20 /W4 releases built with zero warnings or errors. Local CI passed 327/327 with zero skips. The copyright, HLE entry, TODO and static-launcher audits passed. The window survived minimize, restore, resize and close. The separate Stage 1 replay reached the forest and combat HUD and passed its audio and feedback checks. Local evidence is in `build/dec063/measurements.json`, the `release-*` traces and `display.json`. Generated AOT and disc-derived material remain in ignored paths. The timing figure is registered in `media/showcase/MANIFEST.md`.


## DEC-064 | Playback defects reported on the 4K Radeon desktop (2026-12-05)

- The human playthrough confirmed the DEC-062/063 New Game buzz and gameplay aspect flicker fixes. The remaining cinema, opening soundtrack and crowded-arena checks use GVFJ08 revision 0.
- An orthographic draw sampling a live GPU EFB copy on either TEV stage now maps to the full horizontal EFB. The cutscene also issues four near-full-screen quarter-alpha draws of the same copy with opposing offsets. Merely widening the viewport left the center crop byte-identical. With copy deflicker disabled in settings, the renderer suppresses that quartet. The 740 by 480 crop of Sylvia and Joe at theater field +3360 changed at 171,937 pixels and matched the diagnostic capture without feedback at every pixel.
- The top and bottom sprocket strips wrap in submission order as the film advances. The renderer joins adjacent intervals in spatial order and requires both complete edge bands before widening split tiles. In theater fields +3360 through +3483 all four wings remained visible at both 16:9 and 21:9. The test sampled the sprocket rows at y=38 and 912 across the entire width of each wing. Bright pixels occupied 72.9-74.3% at 16:9 and 68.3-77.1% at 21:9. The scroll changes individual pixels every field.
- The old opening mixer skipped 2,136 source frames despite zero WinMM underruns. A separate FFmpeg HVQM4 audio decode of the local disc exposed the lost material. Movie DMA now follows the 32,028 Hz clock in the H4M header, preserving interpolation history and phase through 32 kHz mixing and 48 kHz output. The DVD reader can close several seconds before the last buffered descriptor plays. The movie clock stays with the DMA owner until release. WinMM submits four 5 ms mixer blocks per packet with a 200 ms gameplay target and a 240 ms movie target. A 200 ms movie target ran dry once in an isolated replay during a cluster of slow video-decode fields. The independent reference agreed across the complete active DMA capture to one signed-16 unit, including the tail. One concurrent full-solution compilation run recorded 21 observations of an empty physical output queue.
- The Stage 1 controller recording reaches the pink-crate encounter with two soldiers on the ground and another on the platform. The stock icon in the lower left does not count enemies. The optional PC profiler attributes retired guest instructions to canonical symbol entries. In VI 3571-3870 the leading entries were 0x800068E0 (9.04%), 0x800EA62C (7.51%), 0x800DFFDC (5.68%) and 0x801A6D98 (5.21%). No matching matrix entry justified a new HLE hook. AOT links local branch targets inside the same guest function with the dispatch and budget guards. The FIFO decoder reuses geometry storage and reads the selected texture coordinate. Vulkan uploads ordinary geometry directly and retains identical pipeline, viewport and scissor state across draws.
- Local evidence is under `build/dec064/`. The showroom comparison is in `media/showcase/dec064_cutscene_ab.png`. Original disc data, independent decoded audio, WinMM streams and generated shards stay local.

#### Matched arena measurements and auditable limits

Both executables used the same GVFJ08 revision 0 disc and controller recordings. The uncapped comparisons used Vulkan, a 3840×2160 Radeon swapchain, 1708×960 internal EFB and VSync off. Each row covers 150 consecutive VI intervals. Component times are means of the five aligned 30-field traces. FPS counts successful present returns over the same interval. VI p99 uses the nearest-rank percentile of the 150 wall-clock field intervals. FIFO and texture/copy/flush timings can overlap.

| Encounter and build | Total ms | PPC ms | FIFO ms | Vulkan flush ms | Texture copy ms | Texture bind ms | Audio ms | FPS | VI p99 ms | Fields above 16.67 ms |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Pink crate ×03, DEC-063 | 14.080 | 8.104 | 3.848 | 0.840 | 0.612 | 0.340 | 0.342 | 70.668 | 15.255 | 0 |
| Pink crate ×03, DEC-064 | 11.810 | 7.022 | 3.112 | 0.700 | 0.394 | 0.364 | 0.210 | 84.385 | 13.318 | 0 |
| Stone platforms ×04, DEC-063 | 15.762 | 8.346 | 4.520 | 1.164 | 0.916 | 0.384 | 0.432 | 63.212 | 18.612 | 8 |
| Stone platforms ×04, DEC-064 | 12.818 | 7.252 | 3.718 | 0.748 | 0.460 | 0.426 | 0.212 | 77.748 | 16.254 | 1 |

- VI 3721–3870 cover the three-soldier encounter. VI 6331–6480 cover the subsequent ×04 encounter reached by crossing the spike pit. Both runs issued 150 GX submissions and completed 150 presents. The ×04 counter identifies enemies remaining. The saved stone-platform image shows two soldiers clearly, and the proof of four simultaneously visible enemies remains open.
- With the limiter and VSync enabled at 60000/1001 Hz, the final pink-crate replay delivered 59.864 presents/s with zero audio underruns or drops in the window. The field completion p99 was 21.939 ms and the driver-return p99 was 29.080 ms. Physical panel scanout was not measured. The requested sub-10 ms throughput and uniformly spaced presentations remain open.
- The generated blocks retain instruction budgets, hook boundaries, store retirement and fallback semantics. Contiguous paired-single floating-point loads can share a checked MEM1 range. Display-list vertex reuse ends on a state change. Joined 3D strips retain their original boundaries and parity. Three native combat captures at VI 3700, 3800 and 3900 compared pixel-identically before and after display-list grouping. No new SDK HLE was needed.
- The opening ran with 20 ms WinMM packets on the 4K desktop. All 2,429 DMA descriptors latched, with zero underruns or drops through VI 4959. Across 3,890,160 active 48 kHz stereo frames the source and first-difference errors were at most one signed-16 unit. The independent disc decode has another 3,331 stereo frames after the last guest DMA frame, all silent. Physical WASAPI loopback of the headphones matched the submitted audible output to one sample unit and two first-difference units with zero interior silence over 2 ms. The raw recordings are private local verification inputs.
- The final 16 generated AOT shards compiled with MSVC /O2 /W4 /WX and both MSVC 2022 Release targets built cleanly. Local CI passed 327/327 with zero skips. The HLE audit checked 5,854 entry points with zero violations. The copyright, TODO and static-launcher checks passed. The comparison and arena captures are registered in media/showcase/MANIFEST.md.
- Reproduce via tools/vj_profile_desktop.py with arena, arena4, arena-paced or movie and a fresh output directory. VJ_PERF_PC_RANGE selects inclusive fields for a separate instrumented run. Exact timings, all 20 ranked PCs, signed-PCM residuals and per-aspect field counts reside in build/dec064/.

#### Stage 1 instruction profiles

The profiler assigned 327,435,851 retired instructions to the pink-crate window and 329,772,544 to the stone-platform window. The table ranks guest instruction counts. Wall-time component measurements came from separate runs with PC counting disabled.

| Rank | ×03 entry | Share | ×04 entry | Share |
|---:|---|---:|---|---:|
| 1 | 0x800068E0 | 9.11% | 0x800068E0 | 8.96% |
| 2 | 0x800EA62C | 7.54% | 0x800EA62C | 7.18% |
| 3 | 0x800DFFDC | 5.67% | 0x800DFFDC | 5.63% |
| 4 | 0x801A6D98 | 5.26% | 0x801A6D98 | 5.23% |
| 5 | 0x801A660C | 4.43% | 0x801A660C | 4.40% |
| 6 | 0x801A8378 | 3.50% | 0x801A8378 | 3.47% |
| 7 | 0x800DCC8C | 2.85% | 0x800D3AE0 | 2.67% |
| 8 | 0x800DC4E0 | 2.67% | 0x800DC4E0 | 2.66% |
| 9 | 0x800D3AE0 | 2.62% | 0x800DCC8C | 2.44% |
| 10 | 0x800DD12C | 2.38% | 0x800DD12C | 2.37% |
| 11 | 0x800EADC0 | 2.20% | 0x800EAA88 | 1.69% |
| 12 | 0x800060E0 | 1.80% | 0x800060E0 | 1.69% |
| 13 | 0x800EAA88 | 1.76% | 0x801A7578 | 1.66% |
| 14 | 0x801A7578 | 1.67% | 0x801A6DE4 | 1.64% |
| 15 | 0x801A6DE4 | 1.65% | 0x800EADC0 | 1.53% |
| 16 | 0x800E975C | 1.27% | 0x800E975C | 1.32% |
| 17 | 0x800EA800 | 1.13% | 0x800EA800 | 1.31% |
| 18 | 0x801ED12C | 1.05% | 0x801ED12C | 1.19% |
| 19 | 0x801A7718 | 1.04% | 0x801E9508 | 1.16% |
| 20 | 0x801E9508 | 1.03% | 0x801C82B8 | 1.04% |

On the final build, the 16,209 consecutive opening mixer blocks were bit-identical to the full WinMM submission across every 5 ms and 20 ms boundary. All 769 audible loopback windows had the same 64-sample device offset. Across the active stream the physical sample residual was at most one signed-16 unit and the step residual was at most two. See build/dec064/movie-last/source_endpoint.json and endpoint.json. The final 124 consecutive fields at each aspect also passed the eight-row spatial check. No wing had a longer dark gap than the center in any sampled row. See build/dec064/release-filmstrip-parity.json.

The final AOT/interpreter lockstep replay matched the guest trace through 20 prompt fields, 30 logo/movie fields and 60 consecutive Stage 1 fields, as well as the Stage 1 framebuffer. The local source-vs-mixer regression can be repeated with tools/vj_verify_movie_pcm.py, passing the capture CSV and an independent signed-16 stereo decode at the movie header rate.

### DEC-065 — Static comic launcher and opt-in Revival gameplay cheats

Accepted on 2026-12-05.

The native GDI window, BMP export and hit testing use the 1040×680 logical layout from `assets/ui/vj_launcher_redesign.svg`. The four independently persisted settings default to false. Localized text and disc status are rendered from the launcher model. When the configured path is empty the launcher probes the project directory for the image the runtime would select. Painting is event driven under DEC-004.

The existing VI retrace callback checks the mounted GameID and revision, DOL load state and the four settings. On GVFJ08 rev 0 the system slot at `0x80338F90` must refer to the fixed system object at `0x8026FB80`. Guest initialization at `0x800E2034` establishes this address. Stage setup at `0x80003454` puts Joe's object at `0x802C7100` in system slot `+0x1DF0`. The enforcer also checks Joe's `+0x84` and the room's `+0xCB4` pointers for aligned cached MEM1 addresses, matching room identifiers and the initialized stage handler bit (`+0xA8C & 0x00100000`). Two consecutive observations in the same room must show the stage clock (`+0xDC`) advancing by one. Pausing froze this clock while VI continued.

| Setting | Big-endian fields relative to the system object | Guest evidence and behavior |
|---|---|---|
| God Mode | u16 current `+0xEC`, maximum `+0xEE` | Guest initialization at `0x800D9234` and life restoration at `0x800D9FA0`. Copy the live maximum into current HP. |
| Infinite VFX | u16 current `+0xE8`, capacity `+0xEA` | The stage restore at `0x800D9FC0` uses this pair. The gauge upgrade at `0x800FA3B8` sets capacity with a 1,500-unit ceiling. |
| Infinite Credits | u32 V-Points `+0x100`, u16 lives `+0xFA` | The six-digit HUD at `0x800F9E74` and shop debit at `0x8011FDA8` identify V-Points. The life pickup and decrement at `0x800CB120` and `0x8011157C` identify lives. Fill to 999,999 and 99. |
| Unlock All | u32 clear flags `+0xD4` | OR the guest's mode, character, costume and character-clear reward bits (`0x000FF707`, reward code `0x80182860`–`0x801828E4`). Preserve other flags and the selected difficulty. Revival already offers Sweet on a fresh game. |

The local MCP replay matched boot, title and opening-theater values with all cheats enabled and disabled. At the Stage 1 combat HUD the enabled run had 10/10 HP, 500/500 VFX, 99 lives and 999,999 V-Points. With Start pressed, HP 3, VFX 77 and points 1,234 survived 20 paused steps. Resuming restored all three values. The disabled run retained HP 3 and points 1,234 after resuming, with VFX again under guest control. Its combat framebuffer matched the pre-change 854×480 image byte for byte. These observations cover the Stage 1 route.

Both MSVC 2022 Release executables rebuilt with /W4 and the existing AOT library, with zero warning or error diagnostics. Their launcher BMPs match byte for byte. Default local CI passed 327/327. Including manifest synchronization, it passed 328/328. Both runs had zero skips. The audit passed all 5,854 HLE entries, 73 phase anchors, repository hygiene and static-launcher checks. Logs and the enabled/disabled value samples are in `build/dec065/`. Raw guest evidence stays in the ignored `re_data/rea_evidence/dec065/` directory.

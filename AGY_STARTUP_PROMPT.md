# AGY CLI 启动提示词（Viewtiful Joe / 红侠乔伊）

> **开工前本地准备（1 分钟）**：
> 1. 把 `ngc-winport-template` 复制并改名为新项目目录（例如 `ViewtifulJoe`），将合法的《红侠乔伊》`.iso` / `.gcm` 放入项目根目录（确保已被 `.gitignore` 屏蔽）。
> 2. 将 `DECISIONS.md`、`CHECKPOINT.md`、`AGY_STARTUP_PROMPT.md` 放入项目根目录；将 `viewtiful-joe-core.md` 放入 `.agents/rules/viewtiful-joe-core.md`；将 `AGENTS.md` 放入根目录（若模板已有 `AGENTS.md`，请把本版内容追加合并，避免覆盖模板自带条目）。
> 3. 在新项目根目录打开 AGY CLI，直接复制下方「标准开盘指令」发送即可。

---

## 一、标准开盘指令（首次启动直接复制发送）

```text
本项目是一个新的 GameCube (NGC)《红侠乔伊（Viewtiful Joe）》原生 Windows C++20 静态重编译移植工程（纯净无版权资产前端，直接加载本地合法 ISO，GitHub CI 自动编译发布）。

请先完整读取根目录的 AGENTS.md、.agents/rules/viewtiful-joe-core.md、DECISIONS.md 和 CHECKPOINT.md，然后严格按以下顺序开工：

1. 启用并遵循全局技能 ngc-winport-kit（SKILL.md），且保持与原 ngc-winport-template 目录结构及核心文件零冲突；
2. 经我授权（可读写），先读取思源知识库「00 · 知识库使用说明」（20261019083247-e5hhrot）及历史 NGC 移植索引（20261115072023-m4s9fl5），吸收通用模式与避坑教训，但严禁照抄旧游戏的 0x80xxxxxx 内存地址；
3. 按 Swarm 4 角色与 Gemini 4（Google AI Pro）分层配比推进（Orchestrator 用 Gemini 4 Carbon High；Recomp/Runtime 与 GFX/汉化/启动器用 Gemini 4 Neon Medium-High；Audit/CI/思源/素材专员用 Gemini 4 Hydrogen Low-Medium），严格遵守 AGENTS.md 中的独占可写目录锁；
4. 先完成 Milestone 1：识别根目录 ISO 的 GameID/Revision（优先适配日版 Revival，兼容美/欧版并探测内置多语言），提取 main.dol / .rel 符号表与 FST 至 re_data/，接通 IsoStreamReader、常驻轻量内嵌调试 MCP（--mcp-stdio / --headless）与 Day-1 tools/ngc_audit.py（零非入口 HLE 审计），先跑通最小开机主循环与音频/标题画面；
5. 双 MCP 分工：日常开发与回归仅常驻游戏内嵌 --mcp-stdio；仅在排查疑难 PPC 函数（如 3D 投影矩阵、VFX 电影胶片遮罩、多语言文本表）时按需临时启用本地 REA MCP（morluto/rea，MIT），产物严格隔离在已被 .gitignore 屏蔽的 re_data/rea_evidence/，定位完即卸载以节省 Pro 额度；
6. 再依据 REUSE_MATRIX.md 从 PN03（只读授权）抽离双渲染后端（Vulkan 1.3 + D3D11）、3D/2D 分离真宽屏（含 VFX 电影胶片遮罩安全区钳位）、漫画风非侵入式高清汉化覆层（配色与原版一致）及先经图像引擎出静态稿再实现的【零动效】原生启动器 UI，填好 include/ngc_game_adapter.hpp 的 4 张适配卡；
7. 全程尽量使用自有代码，仅在遇到难题时参考 AGENTS.md 中的开源仓库并严格审查许可证；每个里程碑验证通过时，通过内嵌 MCP 自动保存高质量对比截图/实机素材至 media/showcase/ 并登记至 media/showcase/MANIFEST.md，留作最终介绍视频使用；
8. 严格执行 4 节点事件驱动 DECISIONS.md 核对与硬性 DoD（零 TODO/空桩、零版权泄漏、实机 MCP 验收通过）。

请先完成第 1-2 步及根目录 ISO 指纹探测，输出你的 Milestone 1 执行计划（无需等待我确认即可在计划后直接进入 Milestone 1 编码，除非发现严重阻塞或需要我确认启动器静态视觉稿）。
```

---

## 二、额度收尾与断点续跑快捷口令

- **临近 Pro 5 小时额度上限 / 准备暂停时发送**：
  ```text
  准备收尾：请立即停止开启新任务，关闭任何临时挂载的 REA MCP，按 AGENTS.md 额度收尾协议确保当前代码可编译、无版权文件残留（含 re_data/rea_evidence/ 未被误追踪），同步更新 DECISIONS.md、media/showcase/MANIFEST.md 与 CHECKPOINT.md，并输出下一轮的一句话恢复指令。
  ```
- **额度恢复后新开会话续跑时发送**：
  ```text
  请先读取 AGENTS.md、.agents/rules/viewtiful-joe-core.md、DECISIONS.md 和 CHECKPOINT.md，启用 ngc-winport-kit，按 CHECKPOINT.md 中的精确断点继续执行剩余任务。
  ```

---

## 三、阶段完成 / 整款游戏完工后的 Phase 5 自迭代指令

```text
按 ngc-winport-kit 的 Phase 5 自迭代清单收尾：
1. 检查并确保全部 DoD 通过、GitHub Actions 无版权 CI 绿灯，且 media/showcase/ 下的介绍视频素材与 MANIFEST.md 已整理完毕；
2. 把通用底层修复反哺回 ngc-winport-template（确保无《红侠乔伊》专属硬编码）；
3. 把新遇到的 Capcom/Clover 引擎、卡通渲染或音频变体写进 ngc-winport-kit 插件引用；
4. 在思源知识库晋升/分叉经验（新增本次《红侠乔伊》项目索引，保留反例、不覆盖旧条目）。
```

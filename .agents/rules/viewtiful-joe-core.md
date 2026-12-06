# Antigravity Workspace Rules — Viewtiful Joe (红侠乔伊)

> **放置路径**：请将本文件放入项目目录下的 `.agents/rules/viewtiful-joe-core.md`（专用文件名，避免覆盖 `ngc-winport-template` 自带的任何规则文件）。

## 强制开工顺序（继承自 NGC 移植最佳实践）

1. **加载全局技能与项目规则**：启用并遵循全局插件 `ngc-winport-kit`（`SKILL.md`），同时读取根目录 `AGENTS.md`、`DECISIONS.md` 与 `CHECKPOINT.md`。
2. **读取思源历史经验**：读取已授权的思源知识库 `00 · 知识库使用说明`（`20261019083247-e5hhrot`）及历史 NGC 移植索引（`20261115072023-m4s9fl5`）。吸收通用模式与避坑教训，但**严禁照抄旧游戏的 `0x80xxxxxx` 内存地址**。
3. **Day-1 骨架与最小闭环**：提取当前目录合法 ISO 的 `main.dol` / `.rel` 符号表与 FST 至 `re_data/`，接通 `IsoStreamReader`、内嵌调试 MCP（`--mcp-stdio` / `--headless`）与 `tools/ngc_audit.py`（零非入口 HLE 审计），优先跑通最小开机主循环与音频/标题画面。
4. **双后端复用与四张适配卡**：依据 `REUSE_MATRIX.md` 从 `PN03` 抽离引入双渲染后端（Vulkan 1.3 + D3D11）、真宽屏、GDI 高清文字覆层（双端安全区同步钳位）及零动效静态启动器 UI，填全 `include/ngc_game_adapter.hpp` 的 4 张适配卡。
5. **Phase 5 自我迭代收尾**：阶段完成或整款游戏收尾时，按 `ngc-winport-kit` 的 Phase 5 清单把通用底层修复反哺回 `ngc-winport-template`，把新遇到的 Capcom/Clover 引擎与音频变体写进插件引用，并在思源知识库新增本次项目索引（保留反例、不覆盖旧条目）。

## 《红侠乔伊》专项硬规则

- **双 MCP 分工与 REA 隔离红线**：
  - 日常开发与实机回归**仅常驻挂载轻量级游戏内嵌 `--mcp-stdio`**；
  - 仅在定位疑难 PPC 函数（如 3D 投影矩阵、VFX 电影胶片遮罩、多语言文本表与字体颜色读取）时，按需临时挂载 [morluto/rea](https://github.com/morluto/rea)（MIT），定位完立即卸载以节省 Google AI Pro 5 小时窗口上下文额度；
  - 若 Windows 下 REA 的 Ghidra 桥接出现环境异常，优先改用本机 IDA Pro 或回退模板符号脚本，严禁在工具桥接排错上陷入死循环；
  - REA 产出的证据与反编译伪代码仅写入已被 `.gitignore` 屏蔽的 `re_data/rea_evidence/`，严禁提交到 GitHub 仓库。
- **UI 零动效红线**：启动器 UI 必须先通过图像引擎产出静态漫画风视觉稿并经用户确认，再用原生 C++ 实现；**禁止任何动画、缓动、呼吸灯或转场效果**。
- **卡通渲染与 VFX 真宽屏红线**：3D 投影矩阵按目标宽高比真宽屏扩展，同时对 2D HUD、漫画分镜边框、VFX 电影胶片滤镜（Slow / Mach Speed / Zoom）执行独立安全区钳位与遮罩扩展，防止侧边露馅或描边断裂。
- **漫画风汉化红线**：中文字体必须选用贴近美漫/港漫质感的矢量高清字体，并严格采样还原原版字体主色、描边色与阴影配色；优先探测并保留/解锁镜像内置多语言，再叠加非侵入式汉化覆层。
- **视频素材自动沉淀**：每完成一个可见视觉里程碑（静态启动器、标题画面、4:3 vs 真宽屏、原版 vs 汉化对话、VFX 战斗实机），通过内嵌 MCP 自动保存无压缩高清截图或短录屏至 `media/showcase/`，并追加记录到 `media/showcase/MANIFEST.md`。
- **模板零冲突红线**：严禁删除或破坏 `ngc-winport-template` 原有的 `.gitignore`（确保 `.iso`/`.gcm`/`re_data/` 版权中间产物永不入库）及 CI 审计脚本；新增项目级脚本或配置优先以 `vj_` 或 `viewtiful-joe-` 命名隔离。

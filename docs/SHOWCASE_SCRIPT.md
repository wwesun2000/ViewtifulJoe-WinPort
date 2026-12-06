# Viewtiful Joe: Revival (GVFJ08) — 3-Minute Showcase Video Script / 3 分钟项目介绍视频分镜脚本

> **Target Duration**: `03:00` (180 seconds) · `1920x1080 @ 60fps`  
> **Asset Manifest**: `media/showcase/MANIFEST.md`  
> **Compliance**: Zero copyrighted game assets bundled; all gameplay captures are recorded live from the user's legally dumped `GVFJ08` disc image running on the native Windows x64 C++20 frontend.

## Storyboard Timeline / 分镜时间轴总览

| Timecode | Segment | Primary Visual Asset(s) | Visual Direction / 画面调度 |
| :--- | :--- | :--- | :--- |
| `00:00 – 00:20` | **1. Hook & Zero-Copyright Native Port** | `media/showcase/m2_title_screen.png` → `media/showcase/m1_launcher_mockup.jpg` | 开场胶片齿孔转场：展示 `1708x960` 原生标题画面，快速切入零版权纯前端架构徽章与项目标题。 |
| `00:20 – 00:50` | **2. Zero-Motion Static Comic Launcher (`DEC-004`)** | `media/showcase/m1_launcher_mockup.jpg` ↔ `media/showcase/m2_launcher_live.png` | 左右分屏对比：静态视觉定稿稿 vs 原生 Win32+GDI `--dump-launcher` 实拍；演示拖放 `.iso`/`.gcm` 探测 `GVFJ08` 与 Sweet Mode、简中/英/日三语瞬切及 `Ctrl+S` 保存。 |
| `00:50 – 01:35` | **3. DEC-022 True Widescreen & Dual-Backend Parity** | `media/showcase/m3_4x3_baseline.png` → `media/showcase/m3_16x9_true_widescreen.png` → `media/showcase/m3_16x9_d3d11_parity.png` | 滑块擦除对比：先对比 `4:3` 原版基准与 `16:9` Vulkan 1.3 真宽屏（两侧影院幕布与胶片齿孔自然延伸，2D 徽标无横向拉伸），再切换至 Direct3D 11 后端展示双后端像素级对等与 4:3 FMV 遮罩隔离。 |
| `01:35 – 02:15` | **4. Non-Invasive HD Comic Localization (`DEC-022`)** | `media/showcase/m4_l10n_original.png` → `media/showcase/m4_l10n_comic_zhcn.png` → `media/showcase/m4_l10n_progscan_zhcn.png` | 三段递进展示：原版日/英字体基准 → 保留原版艺术字标题（`StylizedArtSkip`）的非侵入式漫画高清覆层 → 逐行扫描引导界面实时 Shift-JIS 拦截与白/金/青原版配色简中替换（173 条三语外置字典）。 |
| `02:15 – 02:45` | **5. VFX Gameplay, Audio & Embedded `--mcp-stdio`** | `media/showcase/raw/m3_vfx_film_mask.mp4` + `media/showcase/raw/m5_full_showcase.mp4` | 实机战斗与 VFX 片段（Slow / Mach Speed / Zoom 胶片遮罩与 Cel 描边），画中画叠加 `--mcp-stdio` 自动化步进、`read_be_range` 与 `ci_local_verify.py` 全绿终端输出。 |
| `02:45 – 03:00` | **6. Closing Callout & Open-Source Roadmap** | `media/showcase/m2_title_screen.png` (end card) | 收尾信息卡：展示 C++20 / Vulkan 1.3 / D3D11 / 17 项自动化验证与零版权合规声明，引导开发者查阅 `README.md` 与 `docs/ARCHITECTURE.md`。 |

## Bilingual Voiceover Script / 中英双语旁白文案

### Segment 1 (`00:00 – 00:20`) — Opening Hook
- **ZH**: “二十年前的 GameCube 经典漫画动作神作《红侠乔伊：重燃》，如今以原生 Windows x64 C++20 静态重编译前端的形式重返高清银幕。零版权资产内置、零模拟器黑盒依赖，只需挂载你自己的合法光盘镜像即可原生运行。”
- **EN**: "Twenty years after its GameCube debut, *Viewtiful Joe: Revival* returns as a native Windows x64 C++20 static recompilation frontend—zero copyrighted assets bundled, powered directly by your own legally dumped disc image."

### Segment 2 (`00:20 – 00:50`) — Zero-Motion Static Comic Launcher
- **ZH**: “启动即进入专为本作打造的 `960x600` 零动效静态漫画风启动器。遵循 DEC-004 规范，纯原生 Win32 与 GDI 双缓冲渲染，无多余动画干扰；直接拖入 `.iso` 或 `.gcm` 镜像即可自动识别 `GVFJ08` 区域与甜蜜模式，并支持中、英、日三语界面与快捷键即时联动。”
- **EN**: "Boot straight into a crisp 960x600 zero-motion comic launcher built with pure Win32 and double-buffered GDI. Drag and drop your `.iso` or `.gcm` to auto-detect `GVFJ08` and Sweet Mode, switch between Chinese, English, and Japanese instantly, and save with `Ctrl+S`."

### Segment 3 (`00:50 – 01:35`) — True Widescreen & Vulkan/D3D11 Parity
- **ZH**: “画面渲染层面，我们在 Vulkan 1.3 与 Direct3D 11 双后端实现了 GX 管线状态对等。对比 `4:3` 原版基准与 `16:9` 真宽屏可以看到：3D 镜头视锥向两侧自然延展，影院幕布细节完整呈现，而 2D 徽标与 FMV 过场播片则严格锁定在 `4:3` 安全遮罩内，彻底告别拉伸与边缘穿帮。”
- **EN**: "Under the hood, Vulkan 1.3 and Direct3D 11 deliver feature-parity GX rendering. Compare the 4:3 baseline against 16:9 true widescreen: the 3D camera expands naturally on both sides while 2D HUD badges and HVQM4 FMVs stay cleanly isolated inside 4:3 safe masks without stretching."

### Segment 4 (`01:35 – 02:15`) — Non-Invasive HD Comic Localization
- **ZH**: “在本地化设计上，我们坚持非侵入式高清覆层原则：通过 `StylizedArtSkip` 策略原汁原味保留标题界面的经典艺术字，同时在逐行扫描引导、商店、菜单与系统提示处实时拦截 Shift-JIS 文本，并以 173 条外置三语词库和原版漫画配色渲染清晰的高清字体。”
- **EN**: "Our localization engine preserves iconic stylized title logos untouched via `StylizedArtSkip`, while intercepting live Shift-JIS prompts, menus, and dialogues through external 173-entry trilingual JSON dictionaries rendered in authentic comic-book palettes."

### Segment 5 (`02:15 – 02:45`) — VFX Gameplay & Self-Debug Engineering
- **ZH**: “进入实机战斗，慢动作、马赫加速与特写变焦的胶片遮罩与 Cel 描边流畅衔接。支撑这一切的，是内嵌式 `--mcp-stdio` 自调试协议与一键本地 CI 校验——15 项只读与控制工具配合 17 个自动化验证目标，让每一次提交都有据可查。”
- **EN**: "In live gameplay, Slow, Mach Speed, and Zoom film masks blend seamlessly with cel-shaded outlines—backed by an embedded 15-tool `--mcp-stdio` debug server and 17 automated C++20 and Python verification targets."

### Segment 6 (`02:45 – 03:00`) — Closing
- **ZH**: “Henshin-a-Go-Go, Baby! 欢迎前往仓库查阅双语文档与架构指南，一起探索 GameCube 静态重编译的现代工程实践。”
- **EN**: "Henshin-a-Go-Go, Baby! Explore the bilingual README and Architecture Guide in the repository to build and verify the port yourself."

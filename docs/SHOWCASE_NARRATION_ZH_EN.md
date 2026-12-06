# 《红侠乔伊：重燃》原生 Windows 移植版 — 3 分钟项目介绍双语口播全稿

> **成片时长**：`03:00`（180 秒）· `1920x1080 @ 60fps`  
> **分镜对齐**：`docs/SHOWCASE_SCRIPT.md` · `media/showcase/MANIFEST.md`  
> **字幕预览**：`docs/SHOWCASE_SUBTITLES_PREVIEW.srt`  
> **合规声明**：全片仅展示纯前端原生 C++20 架构与用户自有合法 `GVFJ08` 光盘镜像的实时实机画面，工程仓库零内置版权资产。

---

## Segment 1 (`00:00 – 00:20`) — 开场钩子与零版权原生前端

**对应镜头**：`SC-M2-01`（`media/showcase/m2_title_screen.png`）→ `SC-M1-01`（`media/showcase/m1_launcher_mockup.jpg`）  
**剪辑节奏**：35mm 电影胶片齿孔高速转场，1708x960 原生标题画面定格 3 秒后切入「C++20 / 零版权纯前端」工程徽章。

- **中文口播（ZH）**  
  “二十年前，GameCube 上的漫画动作神作《红侠乔伊：重燃》用慢动作、马赫加速和特写镜头惊艳了无数玩家。今天，它以原生 Windows x64 C++20 静态重编译前端的形式重返高清银幕——零版权资产内置、零模拟器黑盒依赖，只需挂载你自己的合法光盘镜像，就能在现代 PC 上原生开镜！”
- **英文口播（EN）**  
  "Twenty years ago, *Viewtiful Joe: Revival* stunned GameCube players with Slow, Mach Speed, and Zoom-In cinema action. Today, it returns as a native Windows x64 C++20 static recompilation frontend—zero copyrighted assets bundled, zero emulator black boxes. Just mount your own legally dumped disc image and roll film natively on modern PCs!"

---

## Segment 2 (`00:20 – 00:50`) — 零动效静态漫画启动器 (`DEC-004`)

**对应镜头**：`SC-M1-01`（`media/showcase/m1_launcher_mockup.jpg`）↔ `SC-M2-02`（`media/showcase/m2_launcher_live.png`）  
**剪辑节奏**：左右分屏对比静态视觉定稿稿与原生 Win32+GDI `--dump-launcher` 实拍，穿插拖放 `.iso` 自动识别 `GVFJ08` 与 Sweet Mode、三语瞬切及 `Ctrl+S` 保存。

- **中文口播（ZH）**  
  “打开程序，迎面而来的是专为本作打造的 `960x600` 漫画风静态启动器。它严格遵循 `DEC-004` 零动效规范，采用纯原生 Win32 与高 DPI 双缓冲绘制，告别花哨计时器与卡顿动画。把你的 `.iso` 或 `.gcm` 直接拖进窗口，启动器立刻自动探测 `GVFJ08` 日版重燃区域与甜蜜模式，并支持简中、英语、日语三语界面瞬切与 `Ctrl+S` 一键落盘。”
- **英文口播（EN）**  
  "Boot up into a razor-sharp 960x600 comic-panel launcher built with pure Win32 and High-DPI double-buffered GDI. Following our DEC-004 zero-motion rule, there are no timers or sluggish fades—just instant, crisp controls. Drag and drop your `.iso` or `.gcm` to auto-detect `GVFJ08` and Sweet Mode, toggle Chinese, English, or Japanese on the fly, and save with `Ctrl+S`."

---

## Segment 3 (`00:50 – 01:35`) — 真宽屏 3D/2D 分离与双后端对等 (`DEC-022`)

**对应镜头**：`SC-M3-01`（`media/showcase/m3_4x3_baseline.png`）→ `SC-M3-02`（`media/showcase/m3_16x9_true_widescreen.png`）→ `SC-M3-02b`（`media/showcase/m3_16x9_d3d11_parity.png`）  
**剪辑节奏**：竖向滑块擦除对比 `4:3` 基准与 `16:9` Vulkan 1.3 真宽屏，再切至 Direct3D 11 展示像素级对等与 4:3 FMV 遮罩隔离。

- **中文口播（ZH）**  
  “进入画面表现，我们在 Vulkan 1.3 与 Direct3D 11 双后端实现了 GX 图形管线的功能对等。拉开对比滑块可以看到：对比 `4:3` 原版视野，`16:9` 真宽屏让 3D 镜头视锥向两侧自然延展，影院幕布与胶片齿孔细节一览无余；与此同时，2D 界面徽标与 `.h4m` 过场影片仍严格锁定在居中 `4:3` 安全框内，彻底告别横向拉伸与边缘穿帮。老显卡用户也可无缝切换至 Direct3D 11，画质与帧率同样丝滑对等。”
- **英文口播（EN）**  
  "Under the hood, Vulkan 1.3 and Direct3D 11 deliver feature-parity GX rendering. Slide across the 4:3 baseline into 16:9 true widescreen: the 3D camera frustum expands naturally on both sides, revealing full theater curtains and film sprockets, while 2D HUD badges and `.h4m` cutscenes stay locked inside a centered 4:3 safe box with zero stretching. Older GPUs can switch seamlessly to Direct3D 11 with identical visual parity."

---

## Segment 4 (`01:35 – 02:15`) — 非侵入式高清漫画汉化 (`DEC-022`)

**对应镜头**：`SC-M4-01`（`media/showcase/m4_l10n_original.png`）→ `SC-M4-02`（`media/showcase/m4_l10n_comic_zhcn.png`）→ `SC-M4-03`（`media/showcase/m4_l10n_progscan_zhcn.png`）  
**剪辑节奏**：三段式递进展示：原版基准 → 保留经典标题艺术字 → 逐行扫描引导界面实时 Shift-JIS 拦截与简中高清漫画覆层。

- **中文口播（ZH）**  
  “本地化方面，我们坚持非侵入式高清覆层设计。借助 `StylizedArtSkip` 策略，标题画面的经典 3D 艺术字被原汁原味保留，不加任何违和贴片；而在逐行扫描引导、V-Watch 商店、敌役图鉴、系统提示与剧情对白处，引擎会实时拦截 Shift-JIS 文本，通过外置三语 JSON 词库与原版红、金、青、白漫画配色，渲染出 4K 下依旧锐利的粗描边高清字幕。”
- **英文口播（EN）**  
  "For localization, we follow a non-invasive HD overlay philosophy. Iconic 3D title logos stay completely untouched via `StylizedArtSkip`, while live Shift-JIS prompts, menus, V-Watch shop items, and story dialogues are intercepted in real time and rendered through external trilingual JSON packs using authentic red, gold, cyan, and warm-white comic ink palettes."

---

## Segment 5 (`02:15 – 02:45`) — VFX 实机战斗、64 路音频与内嵌 `--mcp-stdio`

**对应镜头**：`SC-M3-03`（`media/showcase/raw/m3_vfx_film_mask.mp4`）+ `SC-M5-01`（`media/showcase/raw/m5_full_showcase.mp4`）  
**剪辑节奏**：实机高燃战斗混剪（Slow 反弹飞弹、Mach Speed 烈焰连击、Zoom 特写终结），右下角画中画叠加 `--mcp-stdio` 自动化步进与全绿测试终端。

- **中文口播（ZH）**  
  “切入实机战斗：慢动作反弹飞弹、马赫极速点燃烈焰、特写聚光灯轰出终结一击，配合 64 路 Dolphin AX 变调音频与高清漫画粒子，每一帧都充满特摄张力。而在幕后支撑这一切的，是内嵌式 `--mcp-stdio` 自调试协议与全自动 CI 回归套件——从寄存器快照到像素级回归校验，每一次提交都有据可查。”
- **英文口播（EN）**  
  "Now into live combat: deflect missiles in Slow, ignite blazing Mach Speed flurries, and land dramatic Zoom-In finishers—backed by 64-voice pitch-shifted Dolphin AX audio and crisp HD comic particles. Behind the scenes, an embedded `--mcp-stdio` debug server and automated C++20/Python regression tests verify every single frame and commit."

---

## Segment 6 (`02:45 – 03:00`) — 收尾口号与开源指引

**对应镜头**：`SC-M2-01`（`media/showcase/m2_title_screen.png` 收尾信息卡）  
**剪辑节奏**：胶片定格收尾，浮现「C++20 · Vulkan 1.3 · Direct3D 11 · Zero Copyrighted Assets」与文档导航指引。

- **中文口播（ZH）**  
  “Henshin-a-Go-Go, Baby！欢迎查阅仓库中的 `README.md`、`docs/ARCHITECTURE.md` 与双语玩家指南，一起把更多经典主机名作带向原生高清 PC 时代！”
- **英文口播（EN）**  
  "Henshin-a-Go-Go, Baby! Check out `README.md`, `docs/ARCHITECTURE.md`, and the bilingual User Guide to explore the code and bring more classic console legends natively to HD PC!"

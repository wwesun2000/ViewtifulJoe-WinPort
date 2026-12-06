# Viewtiful Joe WinPort — Showcase Media Manifest (`media/showcase/MANIFEST.md`)

> 本清单用于在各里程碑验收阶段沉淀项目介绍视频素材（高画质对比截图、静态启动器实拍、实机片段索引）。
> **合规约束**：严禁在此目录或清单中混入任何原版 `.iso` / `.gcm` / `.dol` / 提取版权资源；大体积视频（`.mp4` / `.mkv` / `.avi` / `.mov`）与 `media/showcase/raw/` 已由 `.gitignore` 屏蔽，仅在本地保留并在此登记元数据，轻量级 PNG 对比截图可按需归档。

## 素材条目 Schema

| 字段 | 说明 |
| :--- | :--- |
| **ID** | 唯一编号（如 `SC-M1-01`） |
| **Milestone** | 所属里程碑（`M1` ~ `M5`） |
| **Category** | 分类：`Launcher` / `Boot-Title` / `Aspect-Compare` / `L10n-Compare` / `VFX-Gameplay` |
| **Status** | `Planned` / `Captured` / `Verified` |
| **Capture Method** | 采集方式（如 `--mcp-stdio screenshot`、`--dump-launcher`、OBS 本地录制） |
| **Asset Path** | 相对路径（如 `media/showcase/m1_boot_640x480.png` 或 `media/showcase/raw/m4_vfx_slow.mp4`） |
| **Resolution / Backend** | 分辨率与渲染后端（如 `1920x1080 / Vulkan 1.3` 或 `1920x1080 / D3D11`） |
| **Description** | 镜头说明与介绍视频解说要点 |

---

## 里程碑素材槽位

### Milestone 1 — Day-1 骨架、双后端与最小开机闭环
| ID | Category | Status | Capture Method | Asset Path | Resolution / Backend | Description |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `SC-M1-01` | `Launcher` | `Captured` | 图像引擎静态定稿（待用户签字） | `media/showcase/m1_launcher_mockup.jpg` | `960x600 target / Static UI` | 零动效静态漫画风启动器视觉定稿稿（含画质/后端/语言/真宽屏选项） |
| `SC-M1-02` | `Boot-Title` | `Captured` | `--mcp-stdio screenshot` | `media/showcase/m1_xfb_boot_smoke.png` | `640x480 / Vulkan & D3D11` | 双后端离线/无头帧缓冲呈现基线测试画面 |
| `SC-M1-03` | `Boot-Title` | `Verified` | `--mcp-stdio screenshot` | `media/showcase/raw/wave8_m1_4x3_vulkan.png` | `640x480 / Vulkan 1.3` | Wave 8 实机 4:3 无头开机帧缓冲基线。本地素材。 |
| `SC-M1-04` | `Boot-Title` | `Verified` | `--mcp-stdio screenshot` | `media/showcase/raw/wave8_m1_4x3_d3d11.png` | `640x480 / D3D11` | Wave 8 实机 4:3 无头开机帧缓冲基线。本地素材。 |

### Milestone 2 — 静态重编译开机与标题画面
| ID | Category | Status | Capture Method | Asset Path | Resolution / Backend | Description |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `SC-M2-01` | `Boot-Title` | `Verified` | `--mcp-stdio screenshot` | `media/showcase/m2_title_screen.png` | `1708x960 / Vulkan 1.3` | GVFJ08 主标题画面（保留原版艺术建模字体无冗余覆盖） |
| `SC-M2-02` | `Launcher` | `Verified` | `--dump-launcher` | `media/showcase/m2_launcher_live.png` | `960x600 / Native Win32` | 原生 C++ 零动效静态启动器实拍（完整左栏标签 + 简中漫画风格） |
| `SC-M2-03` | `Launcher` | `Verified` | `--dump-launcher` | `media/showcase/m2_launcher_en_live.png` | `960x600 / Native Win32` | 原生 C++ 零动效静态启动器实拍（English 本地化面板对照） |
| `SC-M2-04` | `Boot-Title` | `Verified` | `--mcp-stdio screenshot` | `media/showcase/raw/wave9/steady.png` | `2560x1440 / Vulkan 1.3` | Wave 9 窗口模式标题菜单及稳态测量画面。 |

### Milestone 3 — 真宽屏（3D/2D 分离）与 VFX 胶片遮罩
| ID | Category | Status | Capture Method | Asset Path | Resolution / Backend | Description |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `SC-M3-01` | `Aspect-Compare` | `Verified` | `--mcp-stdio screenshot` | `media/showcase/m3_4x3_baseline.png` | `1280x960 / Vulkan 1.3` | 4:3 原版视锥（Stage 1 影院幕布 + Captain Blue 徽标）基准对比帧 |
| `SC-M3-02` | `Aspect-Compare` | `Verified` | `--mcp-stdio screenshot` | `media/showcase/m3_16x9_true_widescreen.png` | `1708x960 / Vulkan 1.3` | 16:9 真宽屏（3D 视锥扩展两侧幕布与胶片齿孔，2D 徽标无拉伸） |
| `SC-M3-02b` | `Aspect-Compare` | `Verified` | `--mcp-stdio screenshot` | `media/showcase/m3_16x9_d3d11_parity.png` | `1708x960 / D3D11` | 16:9 真宽屏 D3D11 后端对等渲染对比（Stage 1 影院与 Captain Blue 徽标） |
| `SC-M3-03` | `VFX-Gameplay` | `Verified` | `--mcp-stdio screenshot` | `media/showcase/m3_stage1_16x9_vulkan.png` | `1920x1080 / Vulkan 1.3` | Stage 1 实机森林街道（GX_TG_SRTG 卡通着色 + pre-HUD GXCopyTex + 非拉伸 4:3 HUD） |
| `SC-M3-03b` | `VFX-Gameplay` | `Verified` | `--mcp-stdio screenshot` | `media/showcase/m3_stage1_vfx_parity.png` | `1920x1080 / D3D11` | Stage 1 实机森林街道 D3D11 对等渲染（与 Vulkan 1.3 逐像素色阶与描边对齐） |
| `SC-M3-04` | `Aspect-Compare` | `Verified` | `--mcp-stdio screenshot` | `media/showcase/m3_21x9_ultrawide_theater.png` | `2560x1080 / D3D11` | 21:9 超宽屏 Stage 1 影院（左翼扩展露出原版不可见的 EXIT 门牌，3D 无裁切） |
| `SC-M3-05` | `Aspect-Compare` | `Verified` | `--mcp-stdio screenshot` | `media/showcase/raw/wave8_forest_vulkan_16x9.png` | `854x480 / Vulkan 1.3` | Wave 8 森林街道 16:9 同帧接缝对照。本地素材。 |
| `SC-M3-05b` | `Aspect-Compare` | `Verified` | `--mcp-stdio screenshot` | `media/showcase/raw/wave8_forest_d3d11_16x9.png` | `854x480 / D3D11` | Wave 8 森林街道 16:9 同帧接缝对照。本地素材。 |
| `SC-M3-06` | `Aspect-Compare` | `Verified` | `--mcp-stdio screenshot` | `media/showcase/raw/wave8_forest_vulkan_21x9.png` | `1120x480 / Vulkan 1.3` | Wave 8 森林街道 21:9 同帧接缝对照。本地素材。 |
| `SC-M3-06b` | `Aspect-Compare` | `Verified` | `--mcp-stdio screenshot` | `media/showcase/raw/wave8_forest_d3d11_21x9.png` | `1120x480 / D3D11` | Wave 8 森林街道 21:9 同帧接缝对照。本地素材。 |
| `SC-M3-07` | `Aspect-Compare` | `Verified` | `--mcp-stdio screenshot` | `media/showcase/raw/wave9/forest_16x9.png` | `854x480 / Vulkan 1.3` | Wave 9 森林战斗接缝检查。左右平均亮度差为 3.948 和 2.935。 |
| `SC-M3-08` | `Aspect-Compare` | `Verified` | `--mcp-stdio screenshot` | `media/showcase/raw/wave9/forest_21x9.png` | `1120x480 / Vulkan 1.3` | Wave 9 森林战斗接缝检查。左右平均亮度差为 3.504 和 3.085。 |

### Milestone 4 — 漫画风非侵入式高清汉化
| ID | Category | Status | Capture Method | Asset Path | Resolution / Backend | Description |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `SC-M4-01` | `L10n-Compare` | `Verified` | `--mcp-stdio screenshot` | `media/showcase/m4_l10n_original.png` | `1708x960 / D3D11` | 原版日/英字体与配色基准（主菜单无覆层） |
| `SC-M4-02` | `L10n-Compare` | `Verified` | `--mcp-stdio screenshot` | `media/showcase/m4_l10n_comic_zhcn.png` | `1708x960 / D3D11` | 漫画风高清中文覆层对比（无遮挡旁注，保持红/银原版配色） |
| `SC-M4-03` | `L10n-Compare` | `Verified` | `--mcp-stdio screenshot` | `media/showcase/m4_l10n_progscan_zhcn.png` | `1920x1080 / D3D11` | 逐行扫描确认面板实时 Shift-JIS 拦截与暗色漫画底板简中高清覆层（青/金原版配色零叠字） |
| `SC-M4-04` | `L10n-Compare` | `Verified` | `--mcp-stdio screenshot` | `media/showcase/raw/wave8_vulkan_progscan.png` | `2560x1440 / Vulkan 1.3` | Wave 8 原位简中逐行扫描提示，原版黑底与白字，零文字覆层。本地素材。 |
| `SC-M4-05` | `L10n-Compare` | `Verified` | `--mcp-stdio screenshot` | `media/showcase/raw/wave8_d3d11_progscan.png` | `2560x1440 / D3D11` | Wave 8 原位简中逐行扫描 EFB 回读。DXGI 报告窗口遮挡。本地素材。 |
| `SC-M4-06` | `L10n-Compare` | `Verified` | `--mcp-stdio screenshot` | `media/showcase/raw/wave9/progscan.png` | `2560x1440 / Vulkan 1.3` | Wave 9 窗口模式简中逐行扫描提示，112 个翻译字形纹素，零文字覆层。 |

### Milestone 5 — 终审全流程实机展示
| ID | Category | Status | Capture Method | Asset Path | Resolution / Backend | Description |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `SC-M5-01` | `VFX-Gameplay` | `Verified` | `--mcp-stdio screenshot` | `media/showcase/m5_stage1_21x9_ultrawide.png` | `2560x1080 / D3D11` | 21:9 超宽屏实机战斗（3D 森林与右侧悬浮 V-Film 胶片无边扩展，顶部 LIFE/VFX 与左下角 04 保持 4:3 正圆比例） |
| `SC-M5-02` | `VFX-Gameplay` | `Verified` | `--mcp-stdio screenshot` + `vj_v14_vulkan_m5_showcase_assembler.py` | `media/showcase/m5_vulkan_stage1_showcase_2x2.png` | `996x624 (2x2) / Vulkan 1.3` | DEC-051 Vulkan 1.3 主力后端 Stage 1 实机 2×2 对比拼图（16:9 `x03` 锁定区 / `x03` 击破越过荆棘 / `x04` 推进战斗 / 21:9 超宽屏实机，3D 无边扩展且 2D HUD 无拉伸） |
| `SC-M5-03` | `VFX-Gameplay` | `Verified` | `--mcp-stdio step_frames` 逐帧计时 | `media/showcase/raw/dec058_stage1_frame_times.png` | `1280×720 图表 / Vulkan 1.3` | 同一 Stage 1 输入与 30 帧场景的前后对照，含 16.68 ms 参考线。图像仅包含测量数据。 |

## Wave 7 双后端 GPU 验证（2026-12-03）

| ID | 类型 | 状态 | 来源 | 分辨率 / 后端 | 说明 |
|---|---|---|---|---|---|
| SC-W7-GPU-VK | GPU-Smoke | Verified | `vj_gfx_smoke` | 640×360 / Vulkan 1.3 | 16:9 合成基准（`raw/wave7_gpu/gpu_smoke_16x9_vulkan.png`，本地忽略目录） |
| SC-W7-GPU-D3D | GPU-Smoke | Verified | `vj_gfx_smoke` | 640×360 / D3D11 | 16:9 合成基准（`raw/wave7_gpu/gpu_smoke_16x9_d3d11.png`，本地忽略目录） |
| SC-W7-FILM-VK | VFX-Transition | Verified | `--mcp-stdio screenshot` | 2562×1440 / Vulkan 1.3 | Stage 1 过渡帧（`raw/wave7_gpu/forest_16x9_vulkan.png`，本地忽略目录） |
| SC-W7-FILM-D3D | VFX-Transition | Verified | `--mcp-stdio screenshot` | 2562×1440 / D3D11 | Stage 1 过渡帧（`raw/wave7_gpu/forest_16x9_d3d11.png`，本地忽略目录） |

## Wave 11 基本块 AOT 实机对照（2026-12-05）

| ID | 类型 | 状态 | 来源 | 分辨率 / 后端 | 说明 |
|---|---|---|---|---|---|
| SC-W11-AOT-ST1 | Stage 1 3D | Verified | `--mcp-stdio screenshot` | 1708×960 / Vulkan 1.3 | 帧 3390 的无损截图，AOT ON/OFF 逐字节相同。前 60 帧窗口内 PPC 均值分别为 7.295 和 12.735 ms（本地忽略目录 `raw/wave11_v15/stage1_frame3390.png`）。 |

## Desktop EFB feedback regression (2026-12-05)

| Capture | Output | Context |
|---|---|---|
| Forest transition (`raw/stage1_feedback/forest_feedback_16x9.png`) | Vulkan 1708×960 | Full-EFB feedback during the Stage 1 forest fade (local gitignored raw capture) |
| Combat HUD (`raw/stage1_feedback/combat_16x9.png`) | Vulkan 1708×960 | Stage 1, generated AOT, centered LIFE and VFX (local gitignored raw capture) |
| Ultrawide combat HUD (`raw/stage1_feedback/combat_21x9.png`) | Vulkan 2240×960 | Same Stage 1 route at 21:9 (local gitignored raw capture) |

## Desktop frame pacing (2026-12-05, DEC-063)

| Capture | Output | Context |
|---|---|---|
| [Stage 1 combat timing](desktop_4k_stage1_pacing.png) | 1920×960 PNG | Matched 900-field controller replay on a 3840×2160 Radeon display at 60000/1001 Hz. The dip around VI 4203 includes the 268 ms field reported in DEC-063. Source traces are in the local `build/dec063/ref-stage` and `release-stage` directories. |


## Opening theater close-up (2026-12-05, DEC-064)

| Capture | Output | Context |
|---|---|---|
| [Sylvia and Joe, same-field comparison](dec064_cutscene_ab.png) | 1708 x 750 PNG | Same 16:9 game framebuffer at Stage 1 theater +3360 before and after correcting EFB feedback and the cinema bands. The lower panels show matching native-resolution crops. |
| [Stage 1 arena replay](dec064_stage1_arenas.png) | 1708 x 530 PNG | Two native Radeon framebuffer captures. The pink crate and the stone platforms identify the distinct encounters used for throughput measurements. |

## Static comic launcher (2026-12-05, DEC-065)

| Capture | Output | Context |
|---|---|---|
| [Revival comic launcher](dec065_launcher_redesign.png) | 1040×680 PNG | Native offscreen GDI dump from the generated-AOT Release, losslessly converted from 24-bit BMP. Simplified Chinese, local GVFJ08 disc detected, four cheats off. |

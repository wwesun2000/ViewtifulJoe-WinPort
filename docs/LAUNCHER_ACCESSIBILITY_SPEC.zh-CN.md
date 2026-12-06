# Viewtiful Joe WinPort — DEC-004 零动效启动器与 Windows 无障碍规范

[架构设计文档](ARCHITECTURE.md) · [启动器设计简报](../src/launcher/DESIGN_BRIEF.md) · [`vj_launcher_window.hpp`](../src/launcher/vj_launcher_window.hpp) · [`vj_launcher_accessibility_panel.hpp`](../src/launcher/vj_launcher_accessibility_panel.hpp) · [README](../README.md)

> **适用范围**：本规范详细定义 `960x600` 美漫风格静态 Win32 + GDI 启动器（`DEC-004`）、Per-Monitor DPI v2 物理像素缩放、高对比度漫画调色板、光敏频闪抑制及 VFX 按住/切换人体工学辅助模式。

## 1. DEC-004 零动效静态 UI 工程铁律

`src/launcher/` 目录下的全部界面代码严格执行**绝对静态零动效**原则：

- **零定时器、零动画**：不使用帧驱动循环、缓动曲线、悬停呼吸发光或透明度渐变过渡；`A11yStaticCompliance`（见 `vj_launcher_accessibility_panel.hpp`）显式声明 `zero_motion_static_only = true`、`uses_timers = false`、`uses_animations = false`。
- **自动化静态门禁**：`tools/ngc_audit.py --check-launcher-static` 扫描 `src/launcher/` 下所有 C/C++ 源文件，一旦检测到任何 Win32 定时器或窗口动画 API 即触发 CI 失败。
- **四态瞬时重绘模型**：所有交互控件仅通过纯色与 3px 黑色漫画描边在 `Normal`、`Hover`、`Focused`、`Pressed` 四态间瞬时切换（主色板：漫画墨黑 `#101014`、英雄深红 `#E62117`、VFX 金黄 `#FFD21E`、漫画纸白 `#FFFDF8`、深赛璐珞蓝 `#1B2036`、赛璐珞青 `#38C6F4`）。
- **无闪烁双缓冲 GDI 绘制**：离屏内存 DC 绘制后通过 `BitBlt` 一次性提交，并启用 `DT_NOPREFIX` 防止路径或文本中的 `&` 被误解析为助记符下划线。
- **完整键盘与离散滚轮操作**：
  - 焦点导航（`FocusNavDirection`）：支持 `Tab` / `Shift+Tab`、方向键（上下左右）、`Home`（首项）与 `End`（末项）。
  - 全局快捷键（`LauncherShortcut`）：`Ctrl+S`（保存配置）、`F5`（重新探测 ISO）、`Esc`（取消退出），并支持 `WM_DROPFILES` 拖放选择 ISO。
  - 离散滚轮翻页（`kWheelNotchDelta = 120`、`kDefaultHintWindowCols = 68`）：长提示文本按确定步长离散滚动，零惯性动画。

## 2. Per-Monitor DPI v2 物理像素缩放（`DpiMetrics`）

`DpiMetrics`（见 `src/launcher/vj_launcher_window.hpp`）将 `960x600` 逻辑画布在 `100 percent`（`96 DPI`）至 `400 percent`（`384 DPI`）区间内精确映射为 1:1 物理像素：

| DPI 数值 | 缩放倍率 | 逻辑画布 | 物理像素画布（`canvas_width_px` x `canvas_height_px`） |
| :---: | :---: | :---: | :---: |
| `96`（`kBaseDpi`） | `1.00x` | `960 x 600` | `960 x 600` |
| `120` | `1.25x` | `960 x 600` | `1200 x 750` |
| `144` | `1.50x` | `960 x 600` | `1440 x 900` |
| `192` | `2.00x` | `960 x 600` | `1920 x 1200` |
| `384`（`kMaxDpi`） | `4.00x` | `960 x 600` | `3840 x 2400` |

- `DpiMetrics::scale()` 采用整数四舍五入并对非零线宽保留 1 px 下限，确保分数缩放屏上 3px 漫画描边清晰锐利。
- `DpiMetrics::unscale()` 将物理鼠标坐标逆映射回 `960x600` 逻辑空间供 `LauncherModel::hit_test()` 命中检测。

## 3. 高对比度漫画调色板与字幕缩放（`VjLauncherAccessibilityPanel`）

`VjLauncherAccessibilityPanel`（见 `src/launcher/vj_launcher_accessibility_panel.hpp`）完全不依赖 Win32 头文件，支持无头单测与确定性 JSON 持久化：

- **字幕缩放（`subtitle_scale_percent`）**：限幅在 `[100, 150]` 百分比区间（`kMinSubtitleScalePct = 100`、`kMaxSubtitleScalePct = 150`），通过 `subtitle_scale_factor()`（`1.00f`..`1.50f`）传递给高清漫画汉化覆层。
- **漫画气泡高对比度预设（`A11yContrastPreset`）**：
  - `StandardComic`：经典漫画纸白（`#FFFDF8`）配墨黑字体（`#101014`）与 2px 描边（`wcag_contrast >= 18.0`）。
  - `HighContrastDarkInk`：高对比度深墨底配亮色字体，可叠加 `bold_comic_outline` 加粗描边。
  - `HighContrastYellowOnBlack`：纯黑底配高亮 VFX 金黄文字，面向低视力场景优化可读性。
- **WCAG 对比度计算**：`compute_wcag_contrast(rgba_a, rgba_b)` 基于 sRGB 线性化相对亮度计算对比度比值，确保各预设满足 AAA 级清晰度要求。

## 4. 光敏频闪抑制（`A11yFlashDampenLevel`）

针对战斗中的高亮度闪烁（VFX 燃尽解除变身闪光、Zoom 特写聚光灯爆发及 Boss 命中频闪），通过 `dampen_strobe_flash(float raw_flash_01)` 分级限幅：

| 抑制等级（`A11yFlashDampenLevel`） | 行为说明 |
| :--- | :--- |
| `Off` | 保持原版亮度增益（`1.00x`）。 |
| `Moderate` | 限制峰值频闪亮度增益（`max_strobe_luma_gain()`），缓和全屏瞬时亮度突变。 |
| `StrictPhotosensitive` | 启用严格光敏上限，大幅压低全屏闪光峰值而不影响战斗判定可读性。 |

## 5. VFX 按住与切换人体工学模式（`A11yVfxAssistMode`）

原版 GameCube 玩法需长时间按住扳机键（`L` 慢速、`R` 音速、`Z` 特写），容易造成手指疲劳。`A11yVfxAssistMode` 提供四种可选人体工学方案：

- **`HoldStandard`**：还原原版长按触发方式。
- **`ToggleSlow`**：短按切换 Slow（`L`）开关，Mach Speed 维持长按。
- **`ToggleMachSpeed`**：短按切换 Mach Speed（`R`）开关，Slow 维持长按。
- **`ToggleAllVfx`**：Slow、Mach Speed 与 Zoom 均支持独立短按切换，并在触发 Burnout 燃尽时自动复位。

所有无障碍偏好均通过 `serialize_json()` / `save_to_file()` 写入用户本地配置，严禁向受 Git 追踪的 `*.template.json` 模板文件写入任何本地路径。

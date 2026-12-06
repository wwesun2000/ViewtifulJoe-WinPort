# 《红侠乔伊：重燃》（`GVFJ08`）— 真宽屏、Sobel 漫画描边与 Vulkan / D3D11 着色器架构指南

> **语言切换**：[English](GRAPHICAL_ENHANCEMENTS_AND_SHADERS.md) · 简体中文  
> **源码参考**：[双后端对等性说明](gfx_backend_parity_notes.md) · [GX 渲染协调器](../src/gfx/vj_gx_render_coordinator.hpp) · [宽屏与裁剪保护器](../src/gfx/vj_widescreen_scissor_guard.hpp)

本文档系统阐述原生 Windows x64 C++20 渲染前端如何在 `4:3`、`16:9` 与 `21:9` 多种显示比例下完整保留《红侠乔伊》标志性的美漫赛璐璐画风，并确保 **Vulkan 1.3** 与 **Direct3D 11** 双后端的像素级功能对等。

## 1. 真宽屏：3D 透视扩展与 2D 正交居中隔离

[vj_widescreen_scissor_guard.hpp](../src/gfx/vj_widescreen_scissor_guard.hpp)（`vj::gfx::VjWidescreenScissorGuard`）在应用画幅适配前先通过 `classify_projection()` 识别 GameCube 传入的 `4x4` 投影矩阵类型：

| 投影类型 | 适配策略（`adapt_projection`） | 实际画面效果 |
| :--- | :--- | :--- |
| **3D 透视投影（`Perspective3D`）** | 将 `m[0][0]` 除以 `widescreen_expand_factor()`（`16:9` 为 `1.333x`，`21:9` 为 `1.75x`） | 真 **Hor+** 水平视野扩展，两侧影院幕布与舞台几何自然延伸 |
| **2D 正交投影（`Ortho2D`）** | 围绕画面中心对称拓宽左右裁剪边界（`compute_centered_hud_ortho()`，如 `16:9` 映射为 `[-106.67, 746.67]`） | 严格维持 `hud_pixel_aspect_ratio == 1.0f`，2D 徽标与文字零横向拉伸 |
| **HVQM4 过场影片（FMV）** | 通过 `compute_fmv_43_rect(surface_w, surface_h)` 锁定居中 `4:3` 视口 | 在 `16:9` / `21:9` 屏幕上以干净的居中 `4:3` 遮罩播放过场动画 |
| **2D VFX 胶片遮罩** | 通过 `adapt_scissor_box()` 安全钳制 `640x480` 裁剪框 | 彻底杜绝宽屏边缘穿帮与负坐标裁剪越界（`PARITY-06`） |

## 2. `1x` ～ `6x` 倍率自适应 Sobel 赛璐璐墨线描边

当内部 EFB 渲染倍率从原生 `1x`（`480p`）提升至 `6x`（超高清 `4K+`）时，若不进行倍率补偿，单像素屏幕空间描边会显著变细。`VjGxRenderCoordinator`（[vj_gx_render_coordinator.hpp](../src/gfx/vj_gx_render_coordinator.hpp)）通过 `set_internal_scale(1..6)` 统一协同后处理管线：

1. **分辨率自适应边缘核**：按 `internal_scale`（`1x` ～ `6x`）等比调整 Sobel 边缘采样步长，确保角色与场景的粗黑漫画墨线在 `1080p`、`1440p` 与 `4K` 下保持一致的视觉张力。
2. **帧前统一渲染包**：`prepare_pre_present_frame()` 在单次确定性调度中依次推进镜头导演（`CameraDirectorModel`，含特写视场收缩与受击顿帧震屏）、漫画粒子池投影（`ComicParticlePool`）、高清纹理替换回退（`VjHdAssetsBridge`）以及后处理/VFX 覆层规划。
3. **抗锯齿协同**：支持 `MSAA`（`2x` / `4x` / `8x`）与可选 `FXAA`（`FxaaConstantsCPU`，32 字节 `alignas(16)` UBO），平滑锯齿的同时不糊化漫画硬边。

## 3. Flipper TEV 到 HLSL / SPIR-V 双后端对等

**Vulkan 1.3** 与 **Direct3D 11** 双后端严格遵循 [gfx_backend_parity_notes.md](gfx_backend_parity_notes.md) 中已锁定的对等验收矩阵：

- **正面绕序锁定（`PARITY-02`）**：Vulkan 严格保留 `VK_FRONT_FACE_COUNTER_CLOCKWISE` 搭配负高度视口（`-vh`），与 D3D11 的 `FrontCounterClockwise = TRUE` 搭配 `+vh` 形成严格镜像，保证 2D 日文字体与 3D 模型绕序完全一致。
- **16 字节对齐 UBO 契约**：`GXSceneConstantsCPU`（`192` 字节、`alignas(16)`）在 HLSL 与 GLSL 450 / SPIR-V 中以完全一致的布局打包投影/模型视图矩阵、`uTevColor0`、`uKonstColor`（`PARITY-05`）及 Flipper BP `0xF3` Alpha 比较状态（`PARITY-03`）。
- **混合、深度与写掩码对等（`PARITY-04`、`PARITY-08`、`PARITY-09`）**：动态管线/混合缓存对 8 种 `GXBlendFactor`、`GX_BM_SUBTRACT`、8 种 `ZMODE` 深度比较函数及 4 位色/Alpha 写掩码（`0x0`、`0x7`、`0x8`、`0xF`）实现双端一致映射。
- **HLSL 保留字净洁校验**：`verify_cel_shader_hygiene()` 确保所有动态生成的 HLSL 代码绝不使用 `pass`、`in`、`out`、`sample` 作为变量或参数名，避免 D3DCompile 编译报错。

## 4. 慢动作 / 极速 / 特写 VFX 胶片覆层

三大核心 VFX 能力同步联动 3D 调色与 2D 漫画胶片边框：

- **慢动作（Slow）**：叠加冷色调电影胶片边框与颗粒调色，同时保持 3D 轮廓锐利与 HUD 读数清晰。
- **极速（Mach Speed）**：激活炽热暖色调色与残影粒子轨迹，与 `ComicParticlePool` 爆发特效紧密配合。
- **特写镜头（Zoom In）**：通过 `CameraDirectorModel` 平滑收窄 3D 视场角，并以居中漫画聚光遮罩突出焦点动作且不扭曲 2D 界面。

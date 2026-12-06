# Viewtiful Joe Revival (`GVFJ08`) — Direct3D 11 & Vulkan 1.3 Dual-Backend Parity Notes

## 1. PARITY-01..07 Resolution Matrix (Phase 1 & 2)

| ID | Severity | Status | D3D11 (`vj_d3d11_host.cpp`) | Vulkan 1.3 (`vj_vulkan_host.cpp`) | Verification & Notes |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **PARITY-01** | Critical | Fixed | Clamps `batch.viewport[4..5]` into `D3D11_VIEWPORT.MinDepth/MaxDepth` with `[0, 1]` fallback when `max <= min`. | Clamps `batch.viewport[4..5]` into `VkViewport.minDepth/maxDepth` with identical `[0, 1]` fallback. | Exact 1:1 depth range propagation across both hosts. |
| **PARITY-02** | Critical | **Locked (Live-Verified)** | `D3D11_RASTERIZER_DESC.FrontCounterClockwise = TRUE` with `+vh` viewport. | **Preserved** `VK_FRONT_FACE_COUNTER_CLOCKWISE` (prebuilt & dynamic pipeline cache) with `-vh` viewport. | **Do not revert to `VK_FRONT_FACE_CLOCKWISE`**. Live hardware capture `m1d_f11.bmp` confirmed `VK_FRONT_FACE_COUNTER_CLOCKWISE` is required for Japanese font/2D rendering on GVFJ08 because projection Y-flip and `-vh` invert consistently on screen. |
| **PARITY-03** | High | Fixed | Packs Flipper BP `0xF3` (`GXAlphaCompareState`) into `uEnableAlphaTest` (bit 31 flag + 24-bit BP `0xF3`) + legacy `uAlphaRef`; `kGxTevHlsl` evaluates all 8 compare funcs × 4 logic ops. Always-fail batches are culled CPU-side. | Identical `pack_alpha_compare_ubo()` into `GXSceneConstantsCPU` (`uEnableAlphaTest` + `uAlphaRef`); backward-compatible with precompiled SPIR-V in `ngc_vulkan_shaders.hpp` (`uEnableAlphaTest != 0 && a < uAlphaRef`), plus companion GLSL 450 shader below for full 8×4 evaluation when SPIR-V is rebuilt. | Zero UBO size change (remains 192 bytes). Late-Z is naturally enforced by shader `discard` when `AlphaCompare` is active (`ZCompLoc == false`). |
| **PARITY-04** | High | Fixed | Dynamic per-device `ID3D11BlendState` cache keyed by `(blend_type, blend_subtract, blend_logic_en, blend_logic_op, blend_src, blend_dst, color_update, alpha_update)` with fast paths for opaque/alpha/additive; cleaned up in `shutdown()`. | Dynamic `Impl::gx_dyn_pipelines` cache keyed by `(cull, depth, blend_key)` with fast paths for prebuilt `gx_pipelines[c][d][0..2]`; supports full Flipper `0..7` src/dst factors, `GX_BM_SUBTRACT` (`VK_BLEND_OP_REVERSE_SUBTRACT`), and safe logic-op emulation (`CLEAR`/`NOOP`/`INV`/`COPY`) without requiring `VkPhysicalDeviceFeatures::logicOp`; cleaned up in `destroy_offscreen_efb()`. | Both hosts map all 8 Flipper `GXBlendFactor` modes and `GX_BM_SUBTRACT` identically. |
| **PARITY-05** | High | Fixed | Copies `batch.konst_color[4]` directly into `GXSceneConstantsCPU::uKonstColor[4]`. | Copies `batch.konst_color[4]` directly into `GXSceneConstantsCPU::uKonstColor[4]`. | Replaces hardcoded `{1,1,1,1}` with decoded BP `0xE0..0xE7` (bit 23) + BP `0xF6` stage-0 Konst color. |
| **PARITY-06** | Medium | Verified Aligned | Clip-safe `left/top/right/bottom` clamping against `[0, efb_width_]` and `[0, efb_height_]` with `right >= left`, `bottom >= top`. | Identical clip-safe `sc_left/sc_top/sc_right/sc_bottom` clamping with `sc_w = max(0, right - left)`, `sc_h = max(0, bottom - top)`. | Eliminates negative-origin shift and `std::clamp` UB when `sc_x == efb_width_`. |
| **PARITY-07** | Medium | Fixed | Consumes `convert_gc_xfb_yuy2_to_rgba8` from `vj_host_common.hpp`. | Consumes `convert_gc_xfb_yuy2_to_rgba8` from `vj_host_common.hpp`. | Odd-width `x + 1 < width` and integer-overflow bounds guards verified. |

## 2. Phase 3 Parity Acceptance Table (`CMODE0` / `ZMODE` / `DEC-022` FMV Mask / `GXCopyTex`)

| ID | Severity | Status | D3D11 (`vj_d3d11_host.cpp`) | Vulkan 1.3 (`vj_vulkan_host.cpp`) | Acceptance Criterion |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **PARITY-08** | Critical | **Locked & Verified** | `RenderTargetWriteMask`: `color_update` -> `R\|G\|B` (`0x7`), `alpha_update` -> `A` (`0x8`), encoded in `make_gx_blend_key` bits 13–14. | `VkPipelineColorBlendAttachmentState::colorWriteMask`: `color_update` -> `R\|G\|B` (`0x7`), `alpha_update` -> `A` (`0x8`), encoded in identical `make_gx_blend_key` bits 13–14. | Exact 4-bit write-mask parity (`0x0`, `0x7`, `0x8`, `0xF`) across shadow/alpha-only VFX passes. |
| **PARITY-09** | High | **Locked & Verified** | `get_or_create_d3d11_depth_state` maps Flipper `z_func` (`0..7`) + `z_write` to `D3D11_COMPARISON_FUNC` (`1 + z_func`) with fast paths for `NEVER`/disabled/`LEQUAL`. | `get_or_create_gx_pipeline` maps Flipper `z_func` (`0..7`) + `z_write` to `VkCompareOp` (`gx_zfunc_to_vk`) with identical key layout and fast paths. | Dynamic Z-compare parity across cel-shading passes and VFX depth-only pre-passes. |
| **PARITY-10** | High | **Verified (`DEC-022`)** | `compute_surface_mask_viewport()` clears output target to film-mask black and binds `rs_fullscreen_scissor_` tightly around centered 4:3 rect for `PrerenderedFmvMovie`/`FixedAspectCard2D`; 3D gameplay uses full `16:9`/`21:9` output viewport. | Output render pass clears full `output_width_ x output_height_` render area to black `{0,0,0,1}` and binds `VkViewport` + tight 4:3 `VkRect2D` scissor via `compute_masked_4_3_viewport()` for `display_as_43` XFB/FMV frames (including `capture_framebuffer_rgba8`); 3D gameplay expands full widescreen. | Zero 3D stretching; crisp symmetric pillarbox bars (240 px on 16:9 1080p, 540 px on 21:9 1080p) with zero bleed outside 4:3 content. |
| **PARITY-11** | High | **Verified** | `register_efb_copy_target()` + `invalidate_efb_copy_texture_cache()` tracks `tex_srv_vaddr_` and evicts stale SRVs on `GXCopyTex` refresh. | `Impl::tex_cache_vaddr` automatically retires and evicts any stale cached texture + descriptor set sharing the same `data_vaddr` when `GXCopyTex` updates content/hash/format, preventing multi-frame residue. | Zero stale EFB copy texture ghosting across Slow/Mach/Zoom screen-copy effects. |

## 3. `GXSceneConstantsCPU` 192-Byte UBO Alignment Contract

Both Direct3D 11 (`cbuffer GXSceneConstants : register(b0)`) and Vulkan 1.3 (dynamic UBO at `kGxUboStride = 256` bytes) share the exact 192-byte CPU struct (`static_assert(sizeof(GXSceneConstantsCPU) == 192u)`):

| Byte Offset | Size | Field | Alignment / Usage |
| :--- | :--- | :--- | :--- |
| `0` | 64 | `uProjection[4][4]` | 64-byte aligned, row-major 4×4 projection matrix |
| `64` | 64 | `uModelView[4][4]` | 64-byte aligned, identity (object transform applied in GX FIFO) |
| `128` | 16 | `uTevColor0[4]` | 16-byte aligned, resolved TEV color register |
| `144` | 16 | `uKonstColor[4]` | 16-byte aligned, resolved stage-0 Konst `kcolor` RGBA |
| `160` | 8 | `uViewportSize[2]` | EFB/output viewport dimensions |
| `168` | 4 | `uEnableAlphaTest` | `0` = off; `1` = legacy `a < uAlphaRef`; bit 31 (`0x80000000`) set = packed BP `0xF3` (`ref0 \| ref1<<8 \| comp0<<16 \| comp1<<19 \| op<<22`) |
| `172` | 4 | `uAlphaRef` | Normalized `[0, 1]` threshold fallback for legacy SPIR-V (`2.0f` for always-fail) |
| `176` | 4 | `uTevMode` | Stage-0 TEV combiner mode (`0..7` + `8..9` Konst blend modes) |
| `180` | 4 | `uTevScale` | TEV RGB output scale (`0.5`, `1.0`, `2.0`, `4.0`) |
| `184` | 4 | `uStage1Mode` | Stage-1 texture blend mode (`0..3`) |
| `188` | 4 | `uPad0` | 16-byte struct tail padding (total = `192` bytes, padded to `256` in Vulkan dynamic UBO) |

## 4. Companion Vulkan GLSL 450 Fragment Shader (Drop-In Upgrade for `ngc_vulkan_shaders.hpp`)

Existing precompiled SPIR-V in `include/ngc_vulkan_shaders.hpp` continues to work unmodified via the `uEnableAlphaTest != 0u && outColor.a < uAlphaRef` fallback path. When rebuilding SPIR-V offline with `glslangValidator -V`, use the companion GLSL fragment shader below for full 8×4 Flipper `AlphaCompare` and Konst-mode parity with D3D11 `kGxTevHlsl`:

```glsl
#version 450

layout(set = 0, binding = 0, std140) uniform GXSceneConstants {
    mat4  uProjection;
    mat4  uModelView;
    vec4  uTevColor0;
    vec4  uKonstColor;
    vec2  uViewportSize;
    uint  uEnableAlphaTest;
    float uAlphaRef;
    uint  uTevMode;
    float uTevScale;
    uint  uStage1Mode;
    float uPad0;
};

layout(set = 0, binding = 1) uniform sampler2D uTex0;
layout(set = 0, binding = 2) uniform sampler2D uTex1;

layout(location = 0) in vec4 vColor0;
layout(location = 1) in vec2 vUv0;

layout(location = 0) out vec4 oColor;

bool evalGxCompare(uint val, uint cmp, uint refv) {
    if (cmp == 0u) return false;
    if (cmp == 1u) return val < refv;
    if (cmp == 2u) return val == refv;
    if (cmp == 3u) return val <= refv;
    if (cmp == 4u) return val > refv;
    if (cmp == 5u) return val != refv;
    if (cmp == 6u) return val >= refv;
    return true;
}

bool evalGxAlphaCompare(float alpha01, uint packed) {
    uint a8    = uint(round(clamp(alpha01, 0.0, 1.0) * 255.0));
    uint ref0  = packed & 0xFFu;
    uint ref1  = (packed >> 8u) & 0xFFu;
    uint comp0 = (packed >> 16u) & 7u;
    uint comp1 = (packed >> 19u) & 7u;
    uint op    = (packed >> 22u) & 3u;
    bool r0    = evalGxCompare(a8, comp0, ref0);
    bool r1    = evalGxCompare(a8, comp1, ref1);
    if (op == 0u) return r0 && r1;
    if (op == 1u) return r0 || r1;
    if (op == 2u) return r0 != r1;
    return r0 == r1;
}

void main() {
    vec4 outColor;
    if (uTevMode == 4u) {
        outColor = vColor0;
    } else if (uTevMode == 7u) {
        outColor = uTevColor0;
    } else {
        vec4 texColor = texture(uTex0, vUv0);
        if (uTevMode == 3u) {
            outColor = texColor;
        } else if (uTevMode == 1u) {
            outColor = vec4(mix(vColor0.rgb, texColor.rgb, texColor.a), vColor0.a);
        } else if (uTevMode == 2u) {
            outColor = vec4(mix(vColor0.rgb, vec3(1.0), texColor.rgb), vColor0.a * texColor.a);
        } else if (uTevMode == 5u) {
            outColor = texColor * uTevColor0;
        } else if (uTevMode == 6u) {
            outColor = vec4(mix(vColor0.rgb, uTevColor0.rgb, texColor.rgb), vColor0.a * texColor.a);
        } else if (uTevMode == 8u) {
            outColor = texColor * uKonstColor;
        } else if (uTevMode == 9u) {
            outColor = vec4(mix(vColor0.rgb, uKonstColor.rgb, texColor.rgb), vColor0.a * uKonstColor.a);
        } else {
            outColor = texColor * vColor0;
        }
    }
    if (uStage1Mode != 0u) {
        vec4 tex1 = texture(uTex1, vUv0);
        if (uStage1Mode == 1u) {
            outColor.a *= tex1.a;
        } else if (uStage1Mode == 2u) {
            outColor *= tex1;
        } else {
            outColor.rgb *= tex1.rgb;
        }
    }
    outColor.rgb *= uTevScale;
    if ((uEnableAlphaTest & 0x80000000u) != 0u) {
        if (!evalGxAlphaCompare(outColor.a, uEnableAlphaTest)) {
            discard;
        }
    } else if (uEnableAlphaTest != 0u && outColor.a < uAlphaRef) {
        discard;
    }
    oColor = outColor;
}
```

## 5. Parity Self-Check Checklist

- [x] `vj_vulkan_host.cpp` preserves `VK_FRONT_FACE_COUNTER_CLOCKWISE` for both prebuilt `gx_pipelines` and dynamic `gx_dyn_pipelines`.
- [x] `CMODE0` `colorWriteMask` and `ZMODE` `depthCompareOp` preserved identically across D3D11 and Vulkan 1.3.
- [x] `DEC-022` 4:3 FMV/fixed-card pillarbox clear + tight scissor isolation aligned across D3D11 and Vulkan 1.3 without stretching 3D gameplay.
- [x] `GXCopyTex` same-`vaddr` stale texture/descriptor cache eviction prevents multi-frame residue in Vulkan 1.3.
- [x] `sizeof(GXSceneConstantsCPU) == 192u` verified unchanged; `kGxUboStride == 256u` preserved.
- [x] Zero unfinished placeholder comments; clean under C++20 `-Wall -Wextra -Wpedantic -Werror` and MSVC `/std:c++20 /W4`.

## 6. Phase 4 (`work37`) Vulkan 1.3 Pipeline Matrix, SPIR-V & Synchronization Audit

### 6.1 Dynamic `PipelineKey` Bit-Layout & D3D11 1:1 Matrix Alignment (`PARITY-12`)

`Win32VulkanHost::make_pipeline_key(cull_idx, depth_idx, batch)` now unifies every Flipper GX pipeline dimension into a collision-free 26-bit key synchronized 1:1 with `Win32D3D11Host`:

| Bit Range | Field | Encoding / Parity Mapping |
| :--- | :--- | :--- |
| `0` | `blend_type` | `0` = opaque, `1` = Flipper `GX_BM_BLEND` |
| `1` | `blend_subtract` | `1` = Flipper `GX_BM_SUBTRACT` (`VK_BLEND_OP_REVERSE_SUBTRACT` with `ONE`/`ONE`) |
| `2` | `blend_logic_en` | `1` = LogicOp emulation (`CLEAR`/`NOOP`/`INV`/`COPY`) without `logicOp` feature |
| `3..5` | `blend_src` | Flipper `GXBlendFactor` `0..7` -> `gx_blend_factor_to_vk_color/alpha(..., true)` |
| `6..8` | `blend_dst` | Flipper `GXBlendFactor` `0..7` -> `gx_blend_factor_to_vk_color/alpha(..., false)` |
| `9..12` | `blend_logic_op` | Flipper `GXLogicOp` `0..15` |
| `13..14` | `color_update` / `alpha_update` | `colorWriteMask`: `R\|G\|B` (`0x7`) and `A` (`0x8`), exact 4-bit `CMODE0` parity |
| `15..17` | `z_func` (normalized to `3` when `!z_enable`) | Flipper `GXCompare` `0..7` -> `VkCompareOp` (`gx_zfunc_to_vk_compare_op`) |
| `18` | `cel_outline` | `Win32VulkanHost::is_cel_outline_pass(batch)` (`proj_type==0 && cull_mode==1 && z_enable && (blend_type==0 \|\| blend_subtract) && (tev_mode==4 \|\| tev_mode==7 \|\| !has_texture)`) |
| `20..21` | `depth_idx` | `0` = Z-off, `1` = Z-read-only, `2` = Z-read/write |
| `24..25` | `cull_idx` | `0` = `NONE`, `1` = `FRONT`, `2` = `BACK` |

- **Cel-Shading Inverted-Hull Depth Bias (`PARITY-12`)**: Previously, front-culled opaque Cel outline batches fell into the prebuilt `gx_pipelines[1][di][0]` fast path without depth bias. `Win32VulkanHost::can_use_prebuilt_pipeline(batch)` now explicitly bypasses the prebuilt fast path whenever `is_cel_outline_pass(batch)` is true, routing those batches into `gx_dyn_pipelines` with `rs.depthBiasEnable = VK_TRUE`, `rs.depthBiasConstantFactor = -8.0f`, `rs.depthBiasSlopeFactor = -0.5f` (exact match to D3D11 `rs_cull_front_outline_` `DepthBias = -8`, `SlopeScaledDepthBias = -0.5f`). Alpha-blended front-culled VFX spheres remain excluded from outline bias.
- **`VK_FRONT_FACE_COUNTER_CLOCKWISE` Lock Verified**: Both prebuilt `gx_pipelines[3][3][3]` and dynamic `gx_dyn_pipelines` unconditionally preserve `rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE` (required for GVFJ08 live Japanese font & 2D/3D winding under negative viewport height `-vh`).

### 6.2 SPIR-V Shader & UBO Binding Consistency Audit

- **Descriptor Layout Parity**: `gx_dsl` binds `binding 0` (`VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC`, `VERTEX | FRAGMENT`, 192-byte `GXSceneConstantsCPU` at 256-byte dynamic stride), `binding 1` (`uTex0`, `FRAGMENT`), and `binding 2` (`uTex1`, `FRAGMENT`). `fxaa_dsl` binds `binding 0` (`FxaaConstantsCPU`, `FRAGMENT`) and `binding 1` (resolved EFB sampler, `FRAGMENT`).
- **Vertex Input Parity**: `GXVertex` bindings match `location 0` (`pos`, `R32G32B32_SFLOAT`, offset `0`), `location 2` (`color0`, `R32G32B32A32_SFLOAT`, offset `24`), and `location 3` (`uv0`, `R32G32_SFLOAT`, offset `40`), with `stride = sizeof(GXVertex)`.
- **Konst & AlphaCompare Compatibility**: `batch.konst_color[4]` is copied verbatim to `GXSceneConstantsCPU::uKonstColor[4]` for TEV modes `8` and `9`, and `pack_alpha_compare_constants()` sets bit 31 + packed BP `0xF3` alongside legacy `uAlphaRef` so both existing precompiled SPIR-V (`ngc_vulkan_shaders.hpp`) and rebuilt Section 4 GLSL 450 SPIR-V execute consistently without UBO ABI changes.

### 6.3 `capture_framebuffer_rgba8` Barriers, Swapchain Recreation & Resource Lifecycle Audit

- **Image Layout & Readback Synchronization Fixed**:
  - `capture_render_pass` (both `create_headless_output()` and `create_swapchain_and_views()`) now declares an explicit outgoing `VkSubpassDependency` (`0 -> VK_SUBPASS_EXTERNAL`, `COLOR_ATTACHMENT_OUTPUT_BIT -> TRANSFER_BIT`, `COLOR_ATTACHMENT_WRITE_BIT -> TRANSFER_READ_BIT`).
  - `present_render_pass` now declares an incoming `VkSubpassDependency` (`VK_SUBPASS_EXTERNAL -> 0`, `COLOR_ATTACHMENT_OUTPUT_BIT -> COLOR_ATTACHMENT_OUTPUT_BIT`, `0 -> COLOR_ATTACHMENT_WRITE_BIT`).
  - Both headless (`headless_img`) and windowed (`cap_img`) paths in `capture_framebuffer_rgba8()` now issue an explicit `cmd_barrier_image` (`TRANSFER_SRC_OPTIMAL -> TRANSFER_SRC_OPTIMAL`, `COLOR_ATTACHMENT_WRITE_BIT -> TRANSFER_READ_BIT`) immediately prior to `vkCmdCopyImageToBuffer`, eliminating W->R validation hazards.
- **Swapchain Recreation Hardened**:
  - `create_swapchain_and_views()` now rejects minimized `0x0` surfaces (`maxImageExtent == 0` or `currentExtent == 0`), clamps custom extents against `[minImageExtent, maxImageExtent]`, and validates image-view/framebuffer/semaphore creation with rollback via `destroy_swapchain_and_views()`.
  - `recreate_swapchain_for_resize()` resets `frame_submitted = false` after `vkDeviceWaitIdle` and restores previous `output_width_`/`output_height_` if recreation fails transiently.
  - `render_frame()` guards against a null `swapchain` before calling `vkAcquireNextImageKHR`, attempting safe lazy recreation.
- **Resource Lifecycle & EFB CopyTex Parity**:
  - `discard_pending_uploads()` frees queued staging buffers if `ensure_frame_dyn_buffers()` or `vkBeginCommandBuffer()` fails mid-frame.
  - `tex_desc_cache` enforces `kMaxCachedDescSets` (`8192`) bounding, and `shutdown()` clears all texture/descriptor/overlay caches and `efb_copy_vaddrs_`.
  - Added `register_efb_copy_target()`, `invalidate_efb_copy_texture_cache()`, and `set_presentation_surface()` on `Win32VulkanHost` for 1:1 API parity with `Win32D3D11Host`.

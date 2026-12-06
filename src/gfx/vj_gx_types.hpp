#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace vj {

constexpr uint16_t kGvfj08DefaultEfbWidth  = 512u;
constexpr uint16_t kGvfj08DefaultEfbHeight = 448u;

enum GXPrimitive : uint8_t {
    GX_QUADS         = 0x80,
    GX_TRIANGLES     = 0x90,
    GX_TRIANGLESTRIP = 0x98,
    GX_TRIANGLEFAN   = 0xA0,
    GX_LINES         = 0xA8,
    GX_LINESTRIP     = 0xB0,
    GX_POINTS        = 0xB8
};

enum GXTexFmt : uint32_t {
    GX_TF_I4     = 0x0,
    GX_TF_I8     = 0x1,
    GX_TF_IA4    = 0x2,
    GX_TF_IA8    = 0x3,
    GX_TF_RGB565 = 0x4,
    GX_TF_RGB5A3 = 0x5,
    GX_TF_RGBA8  = 0x6,
    GX_TF_C4     = 0x8,
    GX_TF_C8     = 0x9,
    GX_TF_C14X2  = 0xA,
    GX_TF_CMPR   = 0xE
};

enum GXCompareFunc : uint8_t {
    GX_CMP_NEVER   = 0u,
    GX_CMP_LESS    = 1u,
    GX_CMP_EQUAL   = 2u,
    GX_CMP_LEQUAL  = 3u,
    GX_CMP_GREATER = 4u,
    GX_CMP_NEQUAL  = 5u,
    GX_CMP_GEQUAL  = 6u,
    GX_CMP_ALWAYS  = 7u
};

enum GXAlphaCombineOp : uint8_t {
    GX_AOP_AND  = 0u,
    GX_AOP_OR   = 1u,
    GX_AOP_XOR  = 2u,
    GX_AOP_XNOR = 3u
};

// Flipper BP 0xF3 (TEV_ALPHAFUNC) decoded state
struct GXAlphaCompareState {
    uint8_t comp0 = GX_CMP_ALWAYS;
    uint8_t ref0  = 0u;
    uint8_t op    = GX_AOP_AND;
    uint8_t comp1 = GX_CMP_ALWAYS;
    uint8_t ref1  = 0u;

    [[nodiscard]] constexpr bool is_always_pass() const noexcept {
        if (op == GX_AOP_AND)  return (comp0 == GX_CMP_ALWAYS) && (comp1 == GX_CMP_ALWAYS);
        if (op == GX_AOP_OR)   return (comp0 == GX_CMP_ALWAYS) || (comp1 == GX_CMP_ALWAYS);
        if (op == GX_AOP_XNOR) return (comp0 == GX_CMP_ALWAYS) && (comp1 == GX_CMP_ALWAYS);
        return false;
    }

    [[nodiscard]] constexpr bool is_always_fail() const noexcept {
        if (op == GX_AOP_AND) return (comp0 == GX_CMP_NEVER) || (comp1 == GX_CMP_NEVER);
        if (op == GX_AOP_OR)  return (comp0 == GX_CMP_NEVER) && (comp1 == GX_CMP_NEVER);
        if (op == GX_AOP_XOR) return (comp0 == GX_CMP_ALWAYS && comp1 == GX_CMP_ALWAYS) ||
                                     (comp0 == GX_CMP_NEVER && comp1 == GX_CMP_NEVER);
        return false;
    }
};

// Matches SPIR-V & D3D11 HLSL vertex input stride (48 bytes)
struct GXVertex {
    float pos[3]    = {0.0f, 0.0f, 0.0f};
    float nrm[3]    = {0.0f, 0.0f, 1.0f};
    float color0[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    float uv0[2]    = {0.0f, 0.0f};
};

struct GXBoundTexture {
    uint32_t data_vaddr   = 0u;
    uint16_t width        = 0u;
    uint16_t height       = 0u;
    uint32_t format       = GX_TF_RGBA8;
    uint8_t  wrap_s       = 1u; // 0=CLAMP, 1=REPEAT, 2=MIRROR
    uint8_t  wrap_t       = 1u;
    uint32_t tlut_name    = 0u;
    uint32_t max_aniso    = 16u;
    uint64_t content_hash = 0u; // Optional caller-supplied content hash for GPU texture cache key
};

struct GXTlutSlot {
    uint32_t data_vaddr  = 0u;
    uint32_t format      = 1u; // 0=IA8, 1=RGB565, 2=RGB5A3
    uint16_t num_entries = 0u;
    uint64_t content_hash = 0u;
};

struct GXDrawBatch {
    uint32_t            index_offset   = 0u;
    uint32_t            index_count    = 0u;
    float               proj_mtx[4][4]{};
    uint32_t            proj_type      = 0u; // 0=Perspective, 1=Orthographic
    float               tev_color[4]   = {1.0f, 1.0f, 1.0f, 1.0f};
    float               konst_color[4] = {1.0f, 1.0f, 1.0f, 1.0f}; // Resolved stage-0 Konst RGBA
    float               konst_colors[4][4] = {
        {1.0f, 1.0f, 1.0f, 1.0f},
        {1.0f, 1.0f, 1.0f, 1.0f},
        {1.0f, 1.0f, 1.0f, 1.0f},
        {1.0f, 1.0f, 1.0f, 1.0f}
    };
    uint8_t             tev_ksel_c0    = 12u; // GX_TEV_KCSEL_K0
    uint8_t             tev_ksel_a0    = 28u; // GX_TEV_KASEL_K0_A
    bool                has_texture    = false;
    GXBoundTexture      texture{};
    GXTlutSlot          tlut{};
    bool                has_stage1_tex = false;
    uint32_t            stage1_op      = 0u; // 0=none, 1=mul alpha, 2=modulate rgba, 3=mul rgb
    GXBoundTexture      stage1_texture{};
    GXTlutSlot          stage1_tlut{};
    bool                z_enable       = true;
    bool                z_write        = true;
    uint32_t            z_func         = 3u;   // BP 0x40 bits 1..3 (0=NEVER..3=LEQUAL..7=ALWAYS)
    bool                z_comp_loc     = true; // BP 0x43 bit 6: true=before tex (early-Z), false=after tex (late-Z)
    uint32_t            blend_type     = 0u;   // BP 0x41 bit 0: 0=opaque, 1=blend
    uint32_t            blend_src      = 4u;   // BP 0x41 bits 8..10
    uint32_t            blend_dst      = 5u;   // BP 0x41 bits 5..7
    bool                blend_subtract = false;// BP 0x41 bit 11 (GX_BM_SUBTRACT)
    bool                blend_logic_en = false;// BP 0x41 bit 1  (GX_BM_LOGIC)
    uint32_t            blend_logic_op = 3u;   // BP 0x41 bits 12..15 (default GX_LO_COPY=3)
    bool                color_update   = true; // BP 0x41 bit 3  (GXSetColorUpdate)
    bool                alpha_update   = true; // BP 0x41 bit 4  (GXSetAlphaUpdate)
    GXAlphaCompareState alpha_compare{};       // BP 0xF3 (TEV_ALPHAFUNC)
    uint32_t            cull_mode      = 0u;   // 0=none, 1=front, 2=back, 3=all
    uint32_t            tev_mode       = 0u;   // 0=modulate, 1=decal, 2=blend, 3=replace, 4=passclr, 5..7=tev_color variants
    float               tev_scale      = 1.0f;
    float               viewport[6]    = {0.0f, 0.0f, 512.0f, 448.0f, 0.0f, 1.0f};
    uint32_t            scissor[4]     = {0u, 0u, 512u, 448u};
};

struct GXOverlayTextItem {
    float       x     = 0.0f;
    float       y     = 0.0f;
    float       scale = 1.0f;
    uint32_t    rgba  = 0xFFFFFFFFu;
    std::string text;
};

// Decoupled per-frame render packet submitted to Vulkan 1.3 or Direct3D 11 host
struct GXFrameData {
    std::vector<GXVertex>          vertices;
    std::vector<uint32_t>          indices;
    std::vector<GXDrawBatch>       draw_batches;
    std::vector<GXOverlayTextItem> overlay_texts;
    uint8_t                        clear_rgba[4]    = {8u, 12u, 22u, 255u};
    uint16_t                       disp_copy_src[4] = {0u, 0u, kGvfj08DefaultEfbWidth, kGvfj08DefaultEfbHeight};
    uint32_t                       disp_copy_gamma  = 0u;

    void clear() {
        vertices.clear();
        indices.clear();
        draw_batches.clear();
        overlay_texts.clear();
    }
};

// Optional callback used by backends to decode GameCube tiled textures to linear RGBA8
using TextureDecodeFn = std::function<std::vector<uint8_t>(const GXBoundTexture&, const GXTlutSlot&)>;

} // namespace vj

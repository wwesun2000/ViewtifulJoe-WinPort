#include "vj_d3d11_host.hpp"
#include "ngc_logger.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include "vj_win32_host_window.inl"
#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <dxgi.h>
#include <wrl/client.h>
#endif

namespace vj {

namespace {

#ifdef _WIN32
constexpr size_t kSceneConstantStride = 256u;
constexpr UINT kSceneConstantRange = static_cast<UINT>(kSceneConstantStride / 16u);

bool ensure_dynamic_buffer(ID3D11Device* device, void*& buffer, size_t& capacity,
                           size_t requested, size_t minimum, size_t limit, UINT bind_flags) {
    if (requested > limit) return false;
    if (buffer && capacity >= requested) return true;
    const size_t bytes = grown_stream_capacity(requested, capacity, minimum, limit);
    D3D11_BUFFER_DESC desc{};
    desc.ByteWidth = static_cast<UINT>(bytes);
    desc.Usage = D3D11_USAGE_DYNAMIC;
    desc.BindFlags = bind_flags;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    ID3D11Buffer* replacement = nullptr;
    if (FAILED(device->CreateBuffer(&desc, nullptr, &replacement))) return false;
    if (buffer) static_cast<ID3D11Buffer*>(buffer)->Release();
    buffer = replacement;
    capacity = bytes;
    return true;
}

bool write_discard(ID3D11DeviceContext* ctx, void* buffer, const void* data, size_t size) {
    auto* resource = static_cast<ID3D11Buffer*>(buffer);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(ctx->Map(resource, 0u, D3D11_MAP_WRITE_DISCARD, 0u, &mapped))) return false;
    std::memcpy(mapped.pData, data, size);
    ctx->Unmap(resource, 0u);
    return true;
}

#endif

static const char* kGxTevHlsl = R"HLSL(
cbuffer GXSceneConstants : register(b0) {
    row_major float4x4 uProjection;
    row_major float4x4 uModelView;
    float4   uTevColor0;
    float4   uKonstColor;
    float2   uViewportSize;
    uint     uEnableAlphaTest;
    float    uAlphaRef;
    uint     uTevMode;
    float    uTevScale;
    uint     uStage1Mode;
    float    uPad0;
};

struct VSInput {
    float3 position : POSITION;
    float3 normal   : NORMAL;
    float4 color0   : COLOR0;
    float2 uv0      : TEXCOORD0;
};

struct PSInput {
    float4 position : SV_POSITION;
    float4 color0   : COLOR0;
    float2 uv0      : TEXCOORD0;
};

Texture2D    uTex0     : register(t0);
SamplerState uSampler  : register(s0);
Texture2D    uTex1     : register(t1);
SamplerState uSampler1 : register(s1);

PSInput VSMain(VSInput input) {
    PSInput o;
    float4 viewPos = mul(uModelView, float4(input.position, 1.0f));
    float4 clipPos = mul(uProjection, viewPos);
    clipPos.z = clipPos.z + clipPos.w;
    o.position = clipPos;
    o.color0 = input.color0;
    o.uv0 = input.uv0;
    return o;
}

float4 PSMain(PSInput input) : SV_TARGET {
    float4 outColor;
    if (uTevMode == 4u) {
        outColor = input.color0;
    } else if (uTevMode == 7u) {
        outColor = uTevColor0;
    } else {
        float4 texColor = uTex0.Sample(uSampler, input.uv0);
        if (uTevMode == 3u) {
            outColor = texColor;
        } else if (uTevMode == 1u) {
            outColor = float4(lerp(input.color0.rgb, texColor.rgb, texColor.a), input.color0.a);
        } else if (uTevMode == 2u) {
            outColor = float4(lerp(input.color0.rgb, float3(1.0f, 1.0f, 1.0f), texColor.rgb), input.color0.a * texColor.a);
        } else if (uTevMode == 5u) {
            outColor = texColor * uTevColor0;
        } else if (uTevMode == 6u) {
            outColor = float4(lerp(input.color0.rgb, uTevColor0.rgb, texColor.rgb), input.color0.a * texColor.a);
        } else if (uTevMode == 8u) {
            outColor = texColor * uKonstColor;
        } else if (uTevMode == 9u) {
            outColor = float4(lerp(input.color0.rgb, uKonstColor.rgb, texColor.rgb), input.color0.a * uKonstColor.a);
        } else {
            outColor = texColor * input.color0;
        }
    }
    if (uStage1Mode != 0u) {
        float2 uv1 = (uStage1Mode == 4u) ? float2(saturate(input.color0.r), 0.5f) : input.uv0;
        float4 tex1 = uTex1.Sample(uSampler1, uv1);
        if (uStage1Mode == 1u) {
            outColor.a *= tex1.a;
        } else if (uStage1Mode == 2u) {
            outColor *= tex1;
        } else {
            outColor.rgb *= tex1.rgb;
        }
    }
    outColor.rgb *= uTevScale;
    if ((uEnableAlphaTest & (1u << 31u)) != 0u) {
        uint a8    = (uint)round(saturate(outColor.a) * 255.0f);
        uint ref0  = uEnableAlphaTest & 0xFFu;
        uint ref1  = (uEnableAlphaTest >> 8u) & 0xFFu;
        uint comp0 = (uEnableAlphaTest >> 16u) & 7u;
        uint comp1 = (uEnableAlphaTest >> 19u) & 7u;
        uint op    = (uEnableAlphaTest >> 22u) & 3u;
        bool r0 = (comp0 == 7u) ? true :
                  (comp0 == 0u) ? false :
                  (comp0 == 1u) ? (a8 < ref0) :
                  (comp0 == 2u) ? (a8 == ref0) :
                  (comp0 == 3u) ? (a8 <= ref0) :
                  (comp0 == 4u) ? (a8 > ref0) :
                  (comp0 == 5u) ? (a8 != ref0) : (a8 >= ref0);
        bool r1 = (comp1 == 7u) ? true :
                  (comp1 == 0u) ? false :
                  (comp1 == 1u) ? (a8 < ref1) :
                  (comp1 == 2u) ? (a8 == ref1) :
                  (comp1 == 3u) ? (a8 <= ref1) :
                  (comp1 == 4u) ? (a8 > ref1) :
                  (comp1 == 5u) ? (a8 != ref1) : (a8 >= ref1);
        bool alpha_pass = (op == 0u) ? (r0 && r1) :
                          (op == 1u) ? (r0 || r1) :
                          (op == 2u) ? (r0 != r1) : (r0 == r1);
        if (!alpha_pass) {
            discard;
        }
    } else if (uEnableAlphaTest != 0u && outColor.a < uAlphaRef) {
        discard;
    }
    return outColor;
}
)HLSL";

static const char* kFxaaPostHlsl = R"HLSL(
Texture2D    uSceneTex : register(t0);
SamplerState uLinear   : register(s0);

cbuffer FxaaConstants : register(b0) {
    float2 uInvScreenSize;
    float  uSubpixQuality;
    float  uEdgeThreshold;
    float  uBrightness;
    float  uGamma;
    float2 uPad;
};

struct FxaaVSOut {
    float4 pos : SV_POSITION;
    float2 uv  : TEXCOORD0;
};

FxaaVSOut VSFullscreenQuad(uint vid : SV_VertexID) {
    FxaaVSOut o;
    float2 uv = float2((vid << 1) & 2, vid & 2);
    o.pos = float4(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, 0.0f, 1.0f);
    o.uv  = uv;
    return o;
}

float3 ApplyDisplayGrade(float3 rgb) {
    float3 graded = saturate(rgb);
    if (abs(uGamma - 1.0f) > 0.001f) {
        graded = pow(max(graded, float3(0.0f, 0.0f, 0.0f)), 1.0f / max(uGamma, 0.25f));
    }
    return saturate(graded * uBrightness);
}

float4 PSBlitMain(float4 pos : SV_POSITION, float2 uv : TEXCOORD0) : SV_TARGET {
    return float4(ApplyDisplayGrade(uSceneTex.Sample(uLinear, uv).rgb), 1.0);
}

float4 PSFxaaMain(float4 pos : SV_POSITION, float2 uv : TEXCOORD0) : SV_TARGET {
    float3 rgbM  = uSceneTex.Sample(uLinear, uv).rgb;
    float3 rgbNW = uSceneTex.Sample(uLinear, uv + float2(-1.0, -1.0) * uInvScreenSize).rgb;
    float3 rgbNE = uSceneTex.Sample(uLinear, uv + float2( 1.0, -1.0) * uInvScreenSize).rgb;
    float3 rgbSW = uSceneTex.Sample(uLinear, uv + float2(-1.0,  1.0) * uInvScreenSize).rgb;
    float3 rgbSE = uSceneTex.Sample(uLinear, uv + float2( 1.0,  1.0) * uInvScreenSize).rgb;
    float3 lumaWeights = float3(0.299, 0.587, 0.114);
    float lumaM  = dot(rgbM,  lumaWeights);
    float lumaNW = dot(rgbNW, lumaWeights);
    float lumaNE = dot(rgbNE, lumaWeights);
    float lumaSW = dot(rgbSW, lumaWeights);
    float lumaSE = dot(rgbSE, lumaWeights);
    float lumaMin = min(lumaM, min(min(lumaNW, lumaNE), min(lumaSW, lumaSE)));
    float lumaMax = max(lumaM, max(max(lumaNW, lumaNE), max(lumaSW, lumaSE)));
    if ((lumaMax - lumaMin) < max(0.0312, lumaMax * uEdgeThreshold)) {
        return float4(ApplyDisplayGrade(rgbM), 1.0);
    }
    float2 dir = float2(-((lumaNW + lumaNE) - (lumaSW + lumaSE)),
                         ((lumaNW + lumaSW) - (lumaNE + lumaSE)));
    float dirReduce = max((lumaNW + lumaNE + lumaSW + lumaSE) * (0.25 * (1.0 / 8.0)), 1.0 / 128.0);
    float rcpDirMin = 1.0 / (min(abs(dir.x), abs(dir.y)) + dirReduce);
    dir = clamp(dir * rcpDirMin, float2(-8.0, -8.0), float2(8.0, 8.0)) * uInvScreenSize;
    float3 rgbA = 0.5 * (uSceneTex.Sample(uLinear, uv + dir * (1.0/3.0 - 0.5)).rgb +
                         uSceneTex.Sample(uLinear, uv + dir * (2.0/3.0 - 0.5)).rgb);
    float3 rgbB = rgbA * 0.5 + 0.25 * (uSceneTex.Sample(uLinear, uv + dir * -0.5).rgb +
                                       uSceneTex.Sample(uLinear, uv + dir *  0.5).rgb);
    float lumaB = dot(rgbB, lumaWeights);
    float3 outRgb = ((lumaB < lumaMin) || (lumaB > lumaMax)) ? rgbA : rgbB;
    outRgb = lerp(rgbM, outRgb, saturate(uSubpixQuality));
    return float4(ApplyDisplayGrade(outRgb), 1.0);
}
)HLSL";


inline uint32_t make_gx_blend_key(const GXDrawBatch& b) noexcept {
    return (b.blend_type & 1u) |
           ((b.blend_subtract ? 1u : 0u) << 1u) |
           ((b.blend_logic_en ? 1u : 0u) << 2u) |
           ((b.blend_src & 7u) << 3u) |
           ((b.blend_dst & 7u) << 6u) |
           ((b.blend_logic_op & 0xFu) << 9u) |
           ((b.color_update ? 1u : 0u) << 13u) |
           ((b.alpha_update ? 1u : 0u) << 14u);
}

#ifdef _WIN32
inline D3D11_BLEND gx_blend_to_d3d11_color(uint32_t factor, bool is_src) noexcept {
    switch (factor & 7u) {
        case 0u: return D3D11_BLEND_ZERO;
        case 1u: return D3D11_BLEND_ONE;
        case 2u: return is_src ? D3D11_BLEND_DEST_COLOR : D3D11_BLEND_SRC_COLOR;
        case 3u: return is_src ? D3D11_BLEND_INV_DEST_COLOR : D3D11_BLEND_INV_SRC_COLOR;
        case 4u: return D3D11_BLEND_SRC_ALPHA;
        case 5u: return D3D11_BLEND_INV_SRC_ALPHA;
        case 6u: return D3D11_BLEND_DEST_ALPHA;
        case 7u: return D3D11_BLEND_INV_DEST_ALPHA;
        default: return D3D11_BLEND_ONE;
    }
}

inline D3D11_BLEND gx_blend_to_d3d11_alpha(uint32_t factor, bool is_src) noexcept {
    switch (factor & 7u) {
        case 0u: return D3D11_BLEND_ZERO;
        case 1u: return D3D11_BLEND_ONE;
        case 2u: return is_src ? D3D11_BLEND_DEST_ALPHA : D3D11_BLEND_SRC_ALPHA;
        case 3u: return is_src ? D3D11_BLEND_INV_DEST_ALPHA : D3D11_BLEND_INV_SRC_ALPHA;
        case 4u: return D3D11_BLEND_SRC_ALPHA;
        case 5u: return D3D11_BLEND_INV_SRC_ALPHA;
        case 6u: return D3D11_BLEND_DEST_ALPHA;
        case 7u: return D3D11_BLEND_INV_DEST_ALPHA;
        default: return D3D11_BLEND_ONE;
    }
}

std::mutex g_d3d11_blend_cache_mutex;
std::unordered_map<void*, std::unordered_map<uint32_t, ID3D11BlendState*>> g_d3d11_blend_cache;
std::unordered_map<void*, std::unordered_map<uint32_t, ID3D11DepthStencilState*>> g_d3d11_depth_cache;

void release_d3d11_blend_cache_for_device(void* dev_ptr) {
    if (!dev_ptr) return;
    std::lock_guard<std::mutex> lock(g_d3d11_blend_cache_mutex);
    if (auto it = g_d3d11_blend_cache.find(dev_ptr); it != g_d3d11_blend_cache.end()) {
        for (auto& kv : it->second) {
            if (kv.second) kv.second->Release();
        }
        g_d3d11_blend_cache.erase(it);
    }
    if (auto it = g_d3d11_depth_cache.find(dev_ptr); it != g_d3d11_depth_cache.end()) {
        for (auto& kv : it->second) {
            if (kv.second) kv.second->Release();
        }
        g_d3d11_depth_cache.erase(it);
    }
}

void* get_or_create_d3d11_blend_state(
    ID3D11Device* dev,
    ID3D11Device1* logic_device,
    const GXDrawBatch& batch,
    void* fallback_opaque,
    void* fallback_alpha,
    void* fallback_additive
) {
    if (batch.color_update && batch.alpha_update && !batch.blend_subtract && !batch.blend_logic_en) {
        if (batch.blend_type == 0u) return fallback_opaque;
        if (batch.blend_src == 4u && batch.blend_dst == 5u) return fallback_alpha;
        if (batch.blend_src == 4u && batch.blend_dst == 1u) return fallback_additive;
    }
    if (!dev) return (batch.blend_type == 0u) ? fallback_opaque : fallback_alpha;

    const uint32_t key = make_gx_blend_key(batch);
    {
        std::lock_guard<std::mutex> lock(g_d3d11_blend_cache_mutex);
        auto& dev_map = g_d3d11_blend_cache[dev];
        if (auto it = dev_map.find(key); it != dev_map.end()) {
            return it->second;
        }
    }

    D3D11_BLEND_DESC bd{};
    const UINT8 wmask = static_cast<UINT8>(
        (batch.color_update ? (D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE) : 0u) |
        (batch.alpha_update ? D3D11_COLOR_WRITE_ENABLE_ALPHA : 0u));
    bd.RenderTarget[0].RenderTargetWriteMask = wmask;
    if (batch.blend_subtract) {
        bd.RenderTarget[0].BlendEnable    = TRUE;
        bd.RenderTarget[0].SrcBlend       = D3D11_BLEND_ONE;
        bd.RenderTarget[0].DestBlend      = D3D11_BLEND_ONE;
        bd.RenderTarget[0].BlendOp        = D3D11_BLEND_OP_REV_SUBTRACT;
        bd.RenderTarget[0].SrcBlendAlpha  = D3D11_BLEND_ONE;
        bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
        bd.RenderTarget[0].BlendOpAlpha   = D3D11_BLEND_OP_REV_SUBTRACT;
    } else if (batch.blend_type != 0u) {
        bd.RenderTarget[0].BlendEnable    = TRUE;
        bd.RenderTarget[0].SrcBlend       = gx_blend_to_d3d11_color(batch.blend_src, true);
        bd.RenderTarget[0].DestBlend      = gx_blend_to_d3d11_color(batch.blend_dst, false);
        bd.RenderTarget[0].BlendOp        = D3D11_BLEND_OP_ADD;
        bd.RenderTarget[0].SrcBlendAlpha  = gx_blend_to_d3d11_alpha(batch.blend_src, true);
        bd.RenderTarget[0].DestBlendAlpha = gx_blend_to_d3d11_alpha(batch.blend_dst, false);
        bd.RenderTarget[0].BlendOpAlpha   = D3D11_BLEND_OP_ADD;
    } else if (batch.blend_logic_en) {
        const uint32_t lop = batch.blend_logic_op & 0xFu;
        if (lop == 0u) { // GX_LO_CLEAR
            bd.RenderTarget[0].BlendEnable    = TRUE;
            bd.RenderTarget[0].SrcBlend       = D3D11_BLEND_ZERO;
            bd.RenderTarget[0].DestBlend      = D3D11_BLEND_ZERO;
            bd.RenderTarget[0].BlendOp        = D3D11_BLEND_OP_ADD;
            bd.RenderTarget[0].SrcBlendAlpha  = D3D11_BLEND_ZERO;
            bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;
            bd.RenderTarget[0].BlendOpAlpha   = D3D11_BLEND_OP_ADD;
        } else if (lop == 5u) { // GX_LO_NOOP
            bd.RenderTarget[0].BlendEnable    = TRUE;
            bd.RenderTarget[0].SrcBlend       = D3D11_BLEND_ZERO;
            bd.RenderTarget[0].DestBlend      = D3D11_BLEND_ONE;
            bd.RenderTarget[0].BlendOp        = D3D11_BLEND_OP_ADD;
            bd.RenderTarget[0].SrcBlendAlpha  = D3D11_BLEND_ZERO;
            bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
            bd.RenderTarget[0].BlendOpAlpha   = D3D11_BLEND_OP_ADD;
        } else if (lop == 10u) { // GX_LO_INV
            bd.RenderTarget[0].BlendEnable    = TRUE;
            bd.RenderTarget[0].SrcBlend       = D3D11_BLEND_INV_DEST_COLOR;
            bd.RenderTarget[0].DestBlend      = D3D11_BLEND_ZERO;
            bd.RenderTarget[0].BlendOp        = D3D11_BLEND_OP_ADD;
            bd.RenderTarget[0].SrcBlendAlpha  = D3D11_BLEND_INV_DEST_ALPHA;
            bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;
            bd.RenderTarget[0].BlendOpAlpha   = D3D11_BLEND_OP_ADD;
        } else {
            bd.RenderTarget[0].BlendEnable = FALSE;
        }
    } else {
        bd.RenderTarget[0].BlendEnable = FALSE;
    }

    ID3D11BlendState* bs = nullptr;
    if (logic_device && gx_uses_logic_op(batch)) {
        static constexpr D3D11_LOGIC_OP kLogicOps[] = {
            D3D11_LOGIC_OP_CLEAR, D3D11_LOGIC_OP_AND, D3D11_LOGIC_OP_AND_REVERSE, D3D11_LOGIC_OP_COPY,
            D3D11_LOGIC_OP_AND_INVERTED, D3D11_LOGIC_OP_NOOP, D3D11_LOGIC_OP_XOR, D3D11_LOGIC_OP_OR,
            D3D11_LOGIC_OP_NOR, D3D11_LOGIC_OP_EQUIV, D3D11_LOGIC_OP_INVERT, D3D11_LOGIC_OP_OR_REVERSE,
            D3D11_LOGIC_OP_COPY_INVERTED, D3D11_LOGIC_OP_OR_INVERTED, D3D11_LOGIC_OP_NAND, D3D11_LOGIC_OP_SET
        };
        D3D11_BLEND_DESC1 desc{};
        desc.RenderTarget[0].LogicOpEnable = TRUE;
        desc.RenderTarget[0].LogicOp = kLogicOps[batch.blend_logic_op & 15u];
        desc.RenderTarget[0].RenderTargetWriteMask = wmask;
        ID3D11BlendState1* state = nullptr;
        if (SUCCEEDED(logic_device->CreateBlendState1(&desc, &state))) bs = state;
    }
    if (!bs && FAILED(dev->CreateBlendState(&bd, &bs))) return nullptr;
    std::lock_guard<std::mutex> lock(g_d3d11_blend_cache_mutex);
    auto& dev_map = g_d3d11_blend_cache[dev];
    if (auto it = dev_map.find(key); it != dev_map.end()) {
        bs->Release();
        return it->second;
    }
    dev_map[key] = bs;
    return bs;
}

void* get_or_create_d3d11_depth_state(
    ID3D11Device* dev,
    const GXDrawBatch& batch,
    void* dss_none,
    void* dss_rw,
    void* dss_ro
) {
    if (!batch.z_enable) return dss_none;
    if ((batch.z_func & 7u) == 3u) return batch.z_write ? dss_rw : dss_ro;
    if (!dev) return batch.z_write ? dss_rw : dss_ro;

    const uint32_t key = ((batch.z_write ? 1u : 0u) << 3u) | (batch.z_func & 7u);
    {
        std::lock_guard<std::mutex> lock(g_d3d11_blend_cache_mutex);
        auto& dev_map = g_d3d11_depth_cache[dev];
        if (auto it = dev_map.find(key); it != dev_map.end()) {
            return it->second;
        }
    }

    D3D11_DEPTH_STENCIL_DESC dsd{};
    dsd.DepthEnable    = TRUE;
    dsd.DepthWriteMask = batch.z_write ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
    dsd.DepthFunc      = static_cast<D3D11_COMPARISON_FUNC>(1u + (batch.z_func & 7u));
    ID3D11DepthStencilState* dss = nullptr;
    if (FAILED(dev->CreateDepthStencilState(&dsd, &dss)) || !dss) {
        return batch.z_write ? dss_rw : dss_ro;
    }
    std::lock_guard<std::mutex> lock(g_d3d11_blend_cache_mutex);
    auto& dev_map = g_d3d11_depth_cache[dev];
    if (auto it = dev_map.find(key); it != dev_map.end()) {
        dss->Release();
        return it->second;
    }
    dev_map[key] = dss;
    return dss;
}

template <typename T>
void safe_release(void*& ptr) noexcept {
    if (ptr) {
        static_cast<T*>(ptr)->Release();
        ptr = nullptr;
    }
}

D3D11_TEXTURE_ADDRESS_MODE wrap_to_d3d11(uint32_t w) noexcept {
    if (w == 0u) return D3D11_TEXTURE_ADDRESS_CLAMP;
    if (w == 2u) return D3D11_TEXTURE_ADDRESS_MIRROR;
    return D3D11_TEXTURE_ADDRESS_WRAP;
}

D3D11_VIEWPORT to_d3d_viewport(const HostViewportRect& r) noexcept {
    D3D11_VIEWPORT vp{};
    vp.TopLeftX = r.x;
    vp.TopLeftY = r.y;
    vp.Width    = r.width;
    vp.Height   = r.height;
    vp.MinDepth = 0.0f;
    vp.MaxDepth = 1.0f;
    return vp;
}

LRESULT CALLBACK VjD3D11WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* host = reinterpret_cast<Win32D3D11Host*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_CLOSE:
            if (host) host->mark_close_requested();
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            if (host) host->mark_close_requested();
            return 0;
        case WM_SIZE:
            if (host && wParam != SIZE_MINIMIZED) {
                const uint32_t nw = LOWORD(lParam);
                const uint32_t nh = HIWORD(lParam);
                if (nw > 0u && nh > 0u) {
                    host->handle_window_resize(nw, nh);
                }
            }
            return 0;
        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE && (GetKeyState(VK_SHIFT) & 0x8000) != 0) {
                if (host) host->mark_close_requested();
                DestroyWindow(hwnd);
                return 0;
            }
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}
#endif

} // namespace

const char* Win32D3D11Host::gx_tev_hlsl_source() noexcept { return kGxTevHlsl; }
const char* Win32D3D11Host::fxaa_post_hlsl_source() noexcept { return kFxaaPostHlsl; }

uint32_t Win32D3D11Host::make_blend_state_key(const GXDrawBatch& batch) noexcept {
    return make_gx_blend_key(batch);
}

Win32D3D11Host::D3D11BlendRoute Win32D3D11Host::classify_blend_route(const GXDrawBatch& batch) noexcept {
    if (batch.blend_subtract) {
        return D3D11BlendRoute::Subtract;
    }
    if (batch.blend_type != 0u) {
        if (batch.color_update && batch.alpha_update && !batch.blend_logic_en) {
            if (batch.blend_src == 4u && batch.blend_dst == 5u) return D3D11BlendRoute::AlphaStandard;
            if (batch.blend_src == 4u && batch.blend_dst == 1u) return D3D11BlendRoute::Additive;
        }
        return D3D11BlendRoute::CustomBlend;
    }
    if (batch.blend_logic_en) {
        const uint32_t lop = batch.blend_logic_op & 0xFu;
        if (lop == 0u)  return D3D11BlendRoute::LogicClear;
        if (lop == 5u)  return D3D11BlendRoute::LogicNoop;
        if (lop == 10u) return D3D11BlendRoute::LogicInv;
    }
    return D3D11BlendRoute::Opaque;
}

uint8_t Win32D3D11Host::compute_color_write_mask(const GXDrawBatch& batch) noexcept {
    return static_cast<uint8_t>(
        (batch.color_update ? 0x07u : 0x00u) |
        (batch.alpha_update ? 0x08u : 0x00u)
    );
}

uint32_t Win32D3D11Host::make_depth_state_key(const GXDrawBatch& batch) noexcept {
    if (!batch.z_enable) {
        return 0u;
    }
    return 0x100u |
           ((batch.z_write ? 1u : 0u) << 3u) |
           ((batch.z_comp_loc ? 1u : 0u) << 4u) |
           (batch.z_func & 7u);
}

void Win32D3D11Host::pack_alpha_compare_constants(
    const GXAlphaCompareState& ac,
    uint32_t& out_enable,
    float& out_ref
) noexcept {
    pack_alpha_compare_ubo(ac, out_enable, out_ref);
}

bool Win32D3D11Host::is_cel_outline_pass(const GXDrawBatch& batch) noexcept {
    // Inverted-hull cel-shading outlines render 3D perspective geometry with GX_CULL_FRONT (1),
    // opaque or subtractive solid/passclr/tev_color ink shading (excluding alpha-blended VFX spheres).
    const bool solid_or_sub = (batch.blend_type == 0u) || batch.blend_subtract;
    return (batch.proj_type == 0u) &&
           (batch.cull_mode == 1u) &&
           batch.z_enable &&
           solid_or_sub &&
           (batch.tev_mode == 4u || batch.tev_mode == 7u || !batch.has_texture);
}

MaskedPillarboxViewport Win32D3D11Host::compute_surface_mask_viewport(
    PresentationSurfaceKind surface,
    AspectRatioMode mode,
    uint32_t target_w,
    uint32_t target_h
) noexcept {
    if (surface == PresentationSurfaceKind::PrerenderedFmvMovie ||
        surface == PresentationSurfaceKind::FixedAspectCard2D) {
        return compute_masked_4_3_viewport(target_w, target_h, kBase43AspectRatio);
    }
    MaskedPillarboxViewport out{};
    out.content_vp          = compute_output_viewport_rect(mode, target_w, target_h);
    out.has_pillarbox_masks = false;
    out.content_aspect      = ngc::resolve_target_aspect_ratio(mode);
    out.scissor[0]          = static_cast<uint32_t>((std::max)(0.0f, out.content_vp.x));
    out.scissor[1]          = static_cast<uint32_t>((std::max)(0.0f, out.content_vp.y));
    out.scissor[2]          = static_cast<uint32_t>((std::max)(1.0f, out.content_vp.width));
    out.scissor[3]          = static_cast<uint32_t>((std::max)(1.0f, out.content_vp.height));
    return out;
}

void Win32D3D11Host::register_efb_copy_target(uint32_t dest_vaddr) {
    if (dest_vaddr != 0u) {
        efb_copy_vaddrs_.insert(dest_vaddr);
    }
}

void Win32D3D11Host::invalidate_efb_copy_texture_cache(uint32_t dest_vaddr) {
    ++efb_copy_invalidations_;
    ++efb_copy_generation_;
    if (dest_vaddr != 0u) {
        efb_copy_vaddrs_.insert(dest_vaddr);
    }
#ifdef _WIN32
    if (tex_srv_cache_.empty()) {
        return;
    }
    for (auto it = tex_srv_cache_.begin(); it != tex_srv_cache_.end(); ) {
        const uint32_t va = it->second.vaddr;
        const bool match = (dest_vaddr != 0u)
            ? (va == dest_vaddr)
            : (va != 0u && efb_copy_vaddrs_.find(va) != efb_copy_vaddrs_.end());
        if (match) {
            static_cast<ID3D11ShaderResourceView*>(it->second.view)->Release();
            tex_srv_bytes_ -= it->second.bytes;
            it = tex_srv_cache_.erase(it);
        } else {
            ++it;
        }
    }
#else
    (void)dest_vaddr;
#endif
}

Win32D3D11Host::~Win32D3D11Host() {
    shutdown();
}

void Win32D3D11Host::shutdown() {
#ifdef _WIN32
    for (auto& kv : tex_srv_cache_) {
        static_cast<ID3D11ShaderResourceView*>(kv.second.view)->Release();
    }
    tex_srv_cache_.clear();
    tex_srv_bytes_ = 0u;

    for (auto& kv : text_srv_cache_) {
        if (kv.second) static_cast<ID3D11ShaderResourceView*>(kv.second)->Release();
    }
    text_srv_cache_.clear();
    text_srv_lru_.clear();
    text_size_cache_.clear();

    safe_release<ID3D11ShaderResourceView>(xfb_srv_);
    safe_release<ID3D11Texture2D>(xfb_tex_);
    xfb_tex_w_ = 0u;
    xfb_tex_h_ = 0u;

    safe_release<ID3D11RasterizerState>(rs_fullscreen_scissor_);
    safe_release<ID3D11RasterizerState>(rs_fullscreen_);
    safe_release<ID3D11RasterizerState>(rs_cull_back_);
    safe_release<ID3D11RasterizerState>(rs_cull_front_outline_);
    safe_release<ID3D11RasterizerState>(rs_cull_front_);
    safe_release<ID3D11RasterizerState>(rs_cull_none_);
    safe_release<ID3D11DepthStencilState>(dss_depth_none_);
    safe_release<ID3D11DepthStencilState>(dss_depth_ro_);
    safe_release<ID3D11DepthStencilState>(dss_depth_rw_);
    safe_release<ID3D11BlendState>(blend_additive_);
    safe_release<ID3D11BlendState>(blend_alpha_);
    safe_release<ID3D11BlendState>(blend_opaque_);
    release_d3d11_blend_cache_for_device(d3d_device_);
    safe_release<ID3D11SamplerState>(sampler_linear_clamp_);
    for (void*& s : samplers_) {
        if (s == sampler_aniso_) sampler_aniso_ = nullptr;
        safe_release<ID3D11SamplerState>(s);
    }
    safe_release<ID3D11SamplerState>(sampler_aniso_);
    safe_release<ID3D11ShaderResourceView>(default_white_srv_);
    safe_release<ID3D11Buffer>(fxaa_cb_);
    safe_release<ID3D11PixelShader>(blit_ps_);
    safe_release<ID3D11PixelShader>(fxaa_ps_);
    safe_release<ID3D11VertexShader>(fxaa_vs_);
    safe_release<ID3D11Buffer>(scene_cb_);
    safe_release<ID3D11Buffer>(scene_stream_);
    safe_release<ID3D11DeviceContext1>(d3d_context1_);
    safe_release<ID3D11Device1>(d3d_logic_device_);
    dynamic_vb_bytes_ = dynamic_ib_bytes_ = scene_stream_bytes_ = 0u;
    resize_pending_ = false;
    last_present_occluded_ = false;
    window_present_observed_ = false;
    completed_output_frames_ = 0u;
    gpu_texture_hits_ = gpu_texture_misses_ = 0u;
    adapter_name_.clear();
    hardware_accelerated_ = false;
    safe_release<ID3D11Buffer>(dynamic_ib_);
    safe_release<ID3D11Buffer>(dynamic_vb_);
    safe_release<ID3D11InputLayout>(input_layout_);
    safe_release<ID3D11PixelShader>(ps_);
    safe_release<ID3D11VertexShader>(vs_);
    safe_release<ID3D11ShaderResourceView>(efb_resolved_srv_);
    safe_release<ID3D11Texture2D>(efb_resolved_tex_);
    safe_release<ID3D11Texture2D>(readback_staging_tex_);
    readback_staging_w_ = 0u;
    readback_staging_h_ = 0u;
    safe_release<ID3D11DepthStencilView>(msaa_dsv_);
    safe_release<ID3D11RenderTargetView>(msaa_rtv_);
    safe_release<ID3D11Texture2D>(efb_depth_tex_);
    safe_release<ID3D11Texture2D>(efb_color_tex_);
    safe_release<ID3D11RenderTargetView>(output_rtv_);
    safe_release<ID3D11Texture2D>(output_tex_);
    safe_release<IDXGISwapChain>(swap_chain_);
    safe_release<ID3D11DeviceContext>(d3d_context_);
    safe_release<ID3D11Device>(d3d_device_);

    if (hwnd_) {
        DestroyWindow(static_cast<HWND>(hwnd_));
        hwnd_ = nullptr;
    }
#endif
    initialized_ = false;
}

GpuHostDiagnostics Win32D3D11Host::gpu_diagnostics() const {
    GpuHostDiagnostics diag{};
    diag.adapter_name = adapter_name_;
    diag.hardware_accelerated = hardware_accelerated_;
    diag.msaa_samples = efb_msaa_samples_;
    diag.texture_hits = gpu_texture_hits_;
    diag.texture_misses = gpu_texture_misses_;
    diag.last_draw_batches = last_rendered_batches_;
    diag.last_triangles = last_rendered_triangles_;
#ifdef _WIN32
    diag.texture_cache_bytes = tex_srv_bytes_;
    std::lock_guard<std::mutex> lock(g_d3d11_blend_cache_mutex);
    if (const auto it = g_d3d11_blend_cache.find(d3d_device_); it != g_d3d11_blend_cache.end()) {
        diag.cached_pipeline_states += it->second.size();
    }
    if (const auto it = g_d3d11_depth_cache.find(d3d_device_); it != g_d3d11_depth_cache.end()) {
        diag.cached_pipeline_states += it->second.size();
    }
    if (initialized_) diag.cached_pipeline_states += 12u; // built-in blend, depth and rasterizer states
#endif
    return diag;
}

void Win32D3D11Host::handle_window_resize(uint32_t width, uint32_t height) {
#ifdef _WIN32
    if (!headless_ && swap_chain_ && width > 0u && height > 0u) {
        pending_resize_w_ = width;
        pending_resize_h_ = height;
        resize_pending_ = !output_rtv_ || width != output_width_ || height != output_height_;
    }
#else
    (void)width;
    (void)height;
#endif
}

#ifdef _WIN32
bool Win32D3D11Host::apply_pending_window_resize() {
    if (!resize_pending_) return output_rtv_ != nullptr;
    if (IsIconic(static_cast<HWND>(hwnd_))) return false;
    auto* dev = static_cast<ID3D11Device*>(d3d_device_);
    auto* ctx = static_cast<ID3D11DeviceContext*>(d3d_context_);
    auto* sc = static_cast<IDXGISwapChain*>(swap_chain_);
    const uint32_t width = pending_resize_w_;
    const uint32_t height = pending_resize_h_;

    ctx->OMSetRenderTargets(0u, nullptr, nullptr);
    safe_release<ID3D11RenderTargetView>(output_rtv_);
    const auto result = sc->ResizeBuffers(0u, width, height, DXGI_FORMAT_UNKNOWN, 0u);

    // Recover the current render target even if DXGI could not apply the new size.
    ID3D11Texture2D* back_buffer = nullptr;
    if (FAILED(sc->GetBuffer(0u, IID_PPV_ARGS(&back_buffer)))) return false;
    ID3D11RenderTargetView* view = nullptr;
    const auto view_result = dev->CreateRenderTargetView(back_buffer, nullptr, &view);
    D3D11_TEXTURE2D_DESC desc{};
    back_buffer->GetDesc(&desc);
    back_buffer->Release();
    if (FAILED(view_result)) return false;
    output_rtv_ = view;
    output_width_ = desc.Width;
    output_height_ = desc.Height;
    resize_pending_ = FAILED(result);
    return true;
}
#endif

bool Win32D3D11Host::initialize(std::string& err_msg, bool headless, bool hidden_window) {
#ifdef _WIN32
    shutdown();
    headless_        = headless;
    close_requested_ = false;

    D3D_FEATURE_LEVEL feature_level = D3D_FEATURE_LEVEL_11_0;
    ID3D11Device* dev = nullptr;
    ID3D11DeviceContext* ctx = nullptr;

    if (headless_) {
        output_width_  = (std::max)(64u, cfg_.render_width);
        output_height_ = (std::max)(64u, cfg_.render_height);

        HRESULT hr = D3D11CreateDevice(
            nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0u,
            &feature_level, 1u, D3D11_SDK_VERSION,
            &dev, nullptr, &ctx
        );
        if (FAILED(hr)) {
            hr = D3D11CreateDevice(
                nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0u,
                &feature_level, 1u, D3D11_SDK_VERSION,
                &dev, nullptr, &ctx
            );
        }
        if (FAILED(hr) || !dev || !ctx) {
            err_msg = "D3D11CreateDevice (headless HW/WARP) failed.";
            return false;
        }
        d3d_device_  = dev;
        d3d_context_ = ctx;

        D3D11_TEXTURE2D_DESC od{};
        od.Width            = output_width_;
        od.Height           = output_height_;
        od.MipLevels        = 1u;
        od.ArraySize        = 1u;
        od.Format           = DXGI_FORMAT_R8G8B8A8_UNORM;
        od.SampleDesc.Count = 1u;
        od.Usage            = D3D11_USAGE_DEFAULT;
        od.BindFlags        = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;

        ID3D11Texture2D* out_tex = nullptr;
        if (FAILED(dev->CreateTexture2D(&od, nullptr, &out_tex)) || !out_tex) {
            err_msg = "Failed to create headless D3D11 output texture.";
            shutdown();
            return false;
        }
        output_tex_ = out_tex;
        ID3D11RenderTargetView* out_rtv = nullptr;
        if (FAILED(dev->CreateRenderTargetView(out_tex, nullptr, &out_rtv)) || !out_rtv) {
            err_msg = "Failed to create headless D3D11 output RTV.";
            shutdown();
            return false;
        }
        output_rtv_ = out_rtv;
    } else {
        uint32_t sc_w = cfg_.render_width;
        uint32_t sc_h = cfg_.render_height;
        HWND hwnd = create_vj_win32_window(
            cfg_, hidden_window, L"VJ_D3D11_WndClass", VjD3D11WndProc, this, sc_w, sc_h);
        if (!hwnd) {
            err_msg = "Failed to create Win32 window for D3D11.";
            return false;
        }
        hwnd_ = hwnd;

        DXGI_SWAP_CHAIN_DESC sd{};
        sd.BufferCount                        = 2u;
        sd.BufferDesc.Width                   = (std::max)(1u, sc_w);
        sd.BufferDesc.Height                  = (std::max)(1u, sc_h);
        sd.BufferDesc.Format                  = DXGI_FORMAT_R8G8B8A8_UNORM;
        sd.BufferDesc.RefreshRate.Numerator   = 60u;
        sd.BufferDesc.RefreshRate.Denominator = 1u;
        sd.BufferUsage                        = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sd.OutputWindow                       = hwnd;
        sd.SampleDesc.Count                   = 1u;
        sd.Windowed                           = (cfg_.window_mode != WindowMode::ExclusiveFullscreen);

        IDXGISwapChain* sc = nullptr;
        HRESULT hr = D3D11CreateDeviceAndSwapChain(
            nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0u,
            &feature_level, 1u, D3D11_SDK_VERSION,
            &sd, &sc, &dev, nullptr, &ctx
        );
        if (FAILED(hr)) {
            hr = D3D11CreateDeviceAndSwapChain(
                nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0u,
                &feature_level, 1u, D3D11_SDK_VERSION,
                &sd, &sc, &dev, nullptr, &ctx
            );
        }
        if (FAILED(hr) || !dev || !ctx || !sc) {
            err_msg = "D3D11CreateDeviceAndSwapChain failed.";
            shutdown();
            return false;
        }
        d3d_device_  = dev;
        d3d_context_ = ctx;
        swap_chain_  = sc;

        ID3D11Texture2D* back_buf = nullptr;
        if (FAILED(sc->GetBuffer(0u, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&back_buf))) || !back_buf) {
            err_msg = "Failed to acquire DXGI swapchain backbuffer.";
            shutdown();
            return false;
        }
        ID3D11RenderTargetView* rtv = nullptr;
        dev->CreateRenderTargetView(back_buf, nullptr, &rtv);
        D3D11_TEXTURE2D_DESC bd{};
        back_buf->GetDesc(&bd);
        output_width_  = (std::max)(1u, static_cast<uint32_t>(bd.Width));
        output_height_ = (std::max)(1u, static_cast<uint32_t>(bd.Height));
        back_buf->Release();
        output_rtv_ = rtv;
    }

    IDXGIDevice* dxgi_device = nullptr;
    IDXGIAdapter* adapter = nullptr;
    if (SUCCEEDED(dev->QueryInterface(IID_PPV_ARGS(&dxgi_device)))) {
        if (SUCCEEDED(dxgi_device->GetAdapter(&adapter))) {
            IDXGIAdapter1* adapter1 = nullptr;
            DXGI_ADAPTER_DESC1 desc{};
            if (SUCCEEDED(adapter->QueryInterface(IID_PPV_ARGS(&adapter1)))) {
                if (SUCCEEDED(adapter1->GetDesc1(&desc))) {
                    hardware_accelerated_ = (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) == 0u;
                    char label[512]{};
                    WideCharToMultiByte(CP_UTF8, 0u, desc.Description, -1, label, sizeof(label), nullptr, nullptr);
                    adapter_name_ = label;
                }
                adapter1->Release();
            }
            adapter->Release();
        }
        dxgi_device->Release();
    }

    if (!create_offscreen_efb_and_fxaa(err_msg) || !create_pipeline_resources(err_msg)) {
        shutdown();
        return false;
    }

    active_ortho_bounds_ = compute_frame_symmetric_2d_ortho(cfg_.aspect_ratio, active_ortho_proj_);
    initialized_ = true;

    auto& lg = ngc::global_logger();
    if (lg.should_log(ngc::LogLevel::Info)) {
        lg.logf(ngc::LogLevel::Info, "gfx.d3d11",
                "Initialized D3D11 host (headless=%d, out=%ux%u, efb=%ux%u, msaa=%ux)",
                headless_ ? 1 : 0, output_width_, output_height_, efb_width_, efb_height_, efb_msaa_samples_);
    }
    return true;
#else
    (void)headless;
    (void)hidden_window;
    err_msg = "Direct3D 11 is only supported on Windows.";
    return false;
#endif
}

#ifdef _WIN32
bool Win32D3D11Host::create_offscreen_efb_and_fxaa(std::string& err_msg) {
    auto* dev = static_cast<ID3D11Device*>(d3d_device_);
    compute_efb_dimensions(cfg_, output_height_, efb_width_, efb_height_);

    UINT req_samples = 1u;
    if (cfg_.msaa_mode == AntiAliasingMode::MSAA_2x) req_samples = 2u;
    else if (cfg_.msaa_mode == AntiAliasingMode::MSAA_4x) req_samples = 4u;
    else if (cfg_.msaa_mode == AntiAliasingMode::MSAA_8x) req_samples = 8u;

    UINT chosen_samples = 1u;
    for (UINT s = req_samples; s >= 1u; s >>= 1u) {
        UINT ql = 0u;
        if (SUCCEEDED(dev->CheckMultisampleQualityLevels(DXGI_FORMAT_R8G8B8A8_UNORM, s, &ql)) && ql > 0u) {
            chosen_samples = s;
            break;
        }
        if (s == 1u) break;
    }
    efb_msaa_samples_ = chosen_samples;

    D3D11_TEXTURE2D_DESC cd{};
    cd.Width            = efb_width_;
    cd.Height           = efb_height_;
    cd.MipLevels        = 1u;
    cd.ArraySize        = 1u;
    cd.Format           = DXGI_FORMAT_R8G8B8A8_UNORM;
    cd.SampleDesc.Count = chosen_samples;
    cd.Usage            = D3D11_USAGE_DEFAULT;
    cd.BindFlags        = D3D11_BIND_RENDER_TARGET | ((chosen_samples == 1u) ? D3D11_BIND_SHADER_RESOURCE : 0u);

    ID3D11Texture2D* color_tex = nullptr;
    if (FAILED(dev->CreateTexture2D(&cd, nullptr, &color_tex)) || !color_tex) {
        err_msg = "Failed to create D3D11 EFB color texture.";
        return false;
    }
    efb_color_tex_ = color_tex;

    ID3D11RenderTargetView* rtv = nullptr;
    if (FAILED(dev->CreateRenderTargetView(color_tex, nullptr, &rtv)) || !rtv) {
        err_msg = "Failed to create D3D11 EFB RTV.";
        return false;
    }
    msaa_rtv_ = rtv;

    if (chosen_samples > 1u) {
        D3D11_TEXTURE2D_DESC rd = cd;
        rd.SampleDesc.Count = 1u;
        rd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        ID3D11Texture2D* res_tex = nullptr;
        if (FAILED(dev->CreateTexture2D(&rd, nullptr, &res_tex)) || !res_tex) {
            err_msg = "Failed to create D3D11 EFB resolve texture.";
            return false;
        }
        efb_resolved_tex_ = res_tex;
        ID3D11ShaderResourceView* res_srv = nullptr;
        if (FAILED(dev->CreateShaderResourceView(res_tex, nullptr, &res_srv)) || !res_srv) {
            err_msg = "Failed to create D3D11 EFB resolve SRV.";
            return false;
        }
        efb_resolved_srv_ = res_srv;
    } else {
        ID3D11ShaderResourceView* res_srv = nullptr;
        if (FAILED(dev->CreateShaderResourceView(color_tex, nullptr, &res_srv)) || !res_srv) {
            err_msg = "Failed to create D3D11 EFB SRV.";
            return false;
        }
        efb_resolved_srv_ = res_srv;
    }

    D3D11_TEXTURE2D_DESC dd{};
    dd.Width            = efb_width_;
    dd.Height           = efb_height_;
    dd.MipLevels        = 1u;
    dd.ArraySize        = 1u;
    dd.Format           = DXGI_FORMAT_D24_UNORM_S8_UINT;
    dd.SampleDesc.Count = chosen_samples;
    dd.Usage            = D3D11_USAGE_DEFAULT;
    dd.BindFlags        = D3D11_BIND_DEPTH_STENCIL;

    ID3D11Texture2D* depth_tex = nullptr;
    if (FAILED(dev->CreateTexture2D(&dd, nullptr, &depth_tex)) || !depth_tex) {
        err_msg = "Failed to create D3D11 EFB depth texture.";
        return false;
    }
    efb_depth_tex_ = depth_tex;

    ID3D11DepthStencilView* dsv = nullptr;
    if (FAILED(dev->CreateDepthStencilView(depth_tex, nullptr, &dsv)) || !dsv) {
        err_msg = "Failed to create D3D11 EFB DSV.";
        return false;
    }
    msaa_dsv_ = dsv;

    // Compile FXAA / Blit shaders
    ID3DBlob* blob = nullptr;
    ID3DBlob* err  = nullptr;
    if (FAILED(D3DCompile(kFxaaPostHlsl, std::strlen(kFxaaPostHlsl), "FXAA.hlsl", nullptr, nullptr,
                          "VSFullscreenQuad", "vs_5_0", 0u, 0u, &blob, &err)) || !blob) {
        if (err) err->Release();
        err_msg = "Failed to compile FXAA vertex shader.";
        return false;
    }
    ID3D11VertexShader* fvs = nullptr;
    dev->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &fvs);
    fxaa_vs_ = fvs;
    blob->Release();
    if (err) { err->Release(); err = nullptr; }

    if (SUCCEEDED(D3DCompile(kFxaaPostHlsl, std::strlen(kFxaaPostHlsl), "FXAA.hlsl", nullptr, nullptr,
                             "PSFxaaMain", "ps_5_0", 0u, 0u, &blob, &err)) && blob) {
        ID3D11PixelShader* fps = nullptr;
        dev->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &fps);
        fxaa_ps_ = fps;
        blob->Release();
    }
    if (err) { err->Release(); err = nullptr; }

    if (FAILED(D3DCompile(kFxaaPostHlsl, std::strlen(kFxaaPostHlsl), "FXAA.hlsl", nullptr, nullptr,
                          "PSBlitMain", "ps_5_0", 0u, 0u, &blob, &err)) || !blob) {
        if (err) err->Release();
        err_msg = "Failed to compile Blit pixel shader.";
        return false;
    }
    ID3D11PixelShader* bps = nullptr;
    dev->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &bps);
    blit_ps_ = bps;
    blob->Release();
    if (err) { err->Release(); err = nullptr; }

    D3D11_BUFFER_DESC fcbd{};
    fcbd.ByteWidth = static_cast<UINT>((sizeof(FxaaConstantsCPU) + 15u) & ~15u);
    fcbd.Usage     = D3D11_USAGE_DEFAULT;
    fcbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    ID3D11Buffer* fcb = nullptr;
    dev->CreateBuffer(&fcbd, nullptr, &fcb);
    fxaa_cb_ = fcb;

    return (fxaa_vs_ != nullptr && blit_ps_ != nullptr && fxaa_cb_ != nullptr);
}

bool Win32D3D11Host::create_pipeline_resources(std::string& err_msg) {
    auto* dev = static_cast<ID3D11Device*>(d3d_device_);

    ID3DBlob* vs_blob = nullptr;
    ID3DBlob* ps_blob = nullptr;
    ID3DBlob* err_blob = nullptr;
    if (FAILED(D3DCompile(kGxTevHlsl, std::strlen(kGxTevHlsl), "GXTev.hlsl", nullptr, nullptr,
                          "VSMain", "vs_5_0", 0u, 0u, &vs_blob, &err_blob)) || !vs_blob) {
        if (err_blob) err_blob->Release();
        err_msg = "Failed to compile GX TEV vertex shader.";
        return false;
    }
    ID3D11VertexShader* vs = nullptr;
    dev->CreateVertexShader(vs_blob->GetBufferPointer(), vs_blob->GetBufferSize(), nullptr, &vs);
    vs_ = vs;

    D3D11_INPUT_ELEMENT_DESC ied[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT,    0,  0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT,    0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR",    0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,       0, 40, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    ID3D11InputLayout* il = nullptr;
    dev->CreateInputLayout(ied, 4u, vs_blob->GetBufferPointer(), vs_blob->GetBufferSize(), &il);
    input_layout_ = il;
    vs_blob->Release();
    if (err_blob) { err_blob->Release(); err_blob = nullptr; }

    if (FAILED(D3DCompile(kGxTevHlsl, std::strlen(kGxTevHlsl), "GXTev.hlsl", nullptr, nullptr,
                          "PSMain", "ps_5_0", 0u, 0u, &ps_blob, &err_blob)) || !ps_blob) {
        if (err_blob) err_blob->Release();
        err_msg = "Failed to compile GX TEV pixel shader.";
        return false;
    }
    ID3D11PixelShader* ps = nullptr;
    dev->CreatePixelShader(ps_blob->GetBufferPointer(), ps_blob->GetBufferSize(), nullptr, &ps);
    ps_ = ps;
    ps_blob->Release();
    if (err_blob) { err_blob->Release(); err_blob = nullptr; }

    D3D11_FEATURE_DATA_D3D11_OPTIONS options{};
    ID3D11DeviceContext1* ctx1 = nullptr;
    if (SUCCEEDED(dev->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS, &options, sizeof(options))) &&
        options.ConstantBufferOffsetting) {
        static_cast<ID3D11DeviceContext*>(d3d_context_)->QueryInterface(IID_PPV_ARGS(&ctx1));
    }
    d3d_context1_ = ctx1;
    D3D11_FEATURE_DATA_FORMAT_SUPPORT2 format_support{DXGI_FORMAT_R8G8B8A8_UNORM, 0u};
    if (options.OutputMergerLogicOp &&
        SUCCEEDED(dev->CheckFeatureSupport(D3D11_FEATURE_FORMAT_SUPPORT2, &format_support, sizeof(format_support))) &&
        (format_support.OutFormatSupport2 & D3D11_FORMAT_SUPPORT2_OUTPUT_MERGER_LOGIC_OP)) {
        ID3D11Device1* logic_device = nullptr;
        if (SUCCEEDED(dev->QueryInterface(IID_PPV_ARGS(&logic_device)))) d3d_logic_device_ = logic_device;
    }

    size_t fallback_cb_bytes = 0u;
    if (!ensure_dynamic_buffer(dev, scene_cb_, fallback_cb_bytes, sizeof(GXSceneConstantsCPU),
                               sizeof(GXSceneConstantsCPU), sizeof(GXSceneConstantsCPU), D3D11_BIND_CONSTANT_BUFFER)) {
        err_msg = "Failed to create D3D11 GX constant buffer.";
        return false;
    }

    // 1x1 default white texture
    uint32_t white_px = 0xFFFFFFFFu;
    D3D11_TEXTURE2D_DESC wtd{};
    wtd.Width            = 1u;
    wtd.Height           = 1u;
    wtd.MipLevels        = 1u;
    wtd.ArraySize        = 1u;
    wtd.Format           = DXGI_FORMAT_R8G8B8A8_UNORM;
    wtd.SampleDesc.Count = 1u;
    wtd.Usage            = D3D11_USAGE_IMMUTABLE;
    wtd.BindFlags        = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA wsrd{&white_px, 4u, 0u};
    ID3D11Texture2D* wtex = nullptr;
    if (SUCCEEDED(dev->CreateTexture2D(&wtd, &wsrd, &wtex)) && wtex) {
        ID3D11ShaderResourceView* wsrv = nullptr;
        dev->CreateShaderResourceView(wtex, nullptr, &wsrv);
        default_white_srv_ = wsrv;
        wtex->Release();
    }

    // 9 wrap combinations [wrap_s * 3 + wrap_t] + linear clamp sampler
    for (uint32_t ws = 0u; ws < 3u; ++ws) {
        for (uint32_t wt = 0u; wt < 3u; ++wt) {
            D3D11_SAMPLER_DESC sd{};
            sd.Filter         = (cfg_.anisotropic_filtering > 1u) ? D3D11_FILTER_ANISOTROPIC : D3D11_FILTER_MIN_MAG_MIP_LINEAR;
            sd.AddressU       = wrap_to_d3d11(ws);
            sd.AddressV       = wrap_to_d3d11(wt);
            sd.AddressW       = D3D11_TEXTURE_ADDRESS_CLAMP;
            sd.MaxAnisotropy  = std::clamp(cfg_.anisotropic_filtering, 1u, 16u);
            sd.ComparisonFunc = D3D11_COMPARISON_NEVER;
            sd.MaxLOD         = D3D11_FLOAT32_MAX;
            ID3D11SamplerState* ss = nullptr;
            dev->CreateSamplerState(&sd, &ss);
            samplers_[ws * 3u + wt] = ss;
        }
    }
    sampler_aniso_ = samplers_[4]; // REPEAT x REPEAT

    D3D11_SAMPLER_DESC lcsd{};
    lcsd.Filter         = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    lcsd.AddressU       = D3D11_TEXTURE_ADDRESS_CLAMP;
    lcsd.AddressV       = D3D11_TEXTURE_ADDRESS_CLAMP;
    lcsd.AddressW       = D3D11_TEXTURE_ADDRESS_CLAMP;
    lcsd.MaxAnisotropy  = 1u;
    lcsd.ComparisonFunc = D3D11_COMPARISON_NEVER;
    lcsd.MaxLOD         = D3D11_FLOAT32_MAX;
    ID3D11SamplerState* lcs = nullptr;
    dev->CreateSamplerState(&lcsd, &lcs);
    sampler_linear_clamp_ = lcs;

    // Blend states
    D3D11_BLEND_DESC bd{};
    bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    ID3D11BlendState* bs_op = nullptr;
    dev->CreateBlendState(&bd, &bs_op);
    blend_opaque_ = bs_op;

    bd.RenderTarget[0].BlendEnable    = TRUE;
    bd.RenderTarget[0].SrcBlend       = D3D11_BLEND_SRC_ALPHA;
    bd.RenderTarget[0].DestBlend      = D3D11_BLEND_INV_SRC_ALPHA;
    bd.RenderTarget[0].BlendOp        = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].SrcBlendAlpha  = D3D11_BLEND_ONE;
    bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    bd.RenderTarget[0].BlendOpAlpha   = D3D11_BLEND_OP_ADD;
    ID3D11BlendState* bs_al = nullptr;
    dev->CreateBlendState(&bd, &bs_al);
    blend_alpha_ = bs_al;

    bd.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
    ID3D11BlendState* bs_ad = nullptr;
    dev->CreateBlendState(&bd, &bs_ad);
    blend_additive_ = bs_ad;

    // Depth-stencil states
    D3D11_DEPTH_STENCIL_DESC dsd{};
    dsd.DepthEnable    = TRUE;
    dsd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    dsd.DepthFunc      = D3D11_COMPARISON_LESS_EQUAL;
    ID3D11DepthStencilState* dss_rw = nullptr;
    dev->CreateDepthStencilState(&dsd, &dss_rw);
    dss_depth_rw_ = dss_rw;

    dsd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    ID3D11DepthStencilState* dss_ro = nullptr;
    dev->CreateDepthStencilState(&dsd, &dss_ro);
    dss_depth_ro_ = dss_ro;

    dsd.DepthEnable = FALSE;
    ID3D11DepthStencilState* dss_no = nullptr;
    dev->CreateDepthStencilState(&dsd, &dss_no);
    dss_depth_none_ = dss_no;

    // Rasterizer states (GC GX hardware: screen-space CCW is front)
    D3D11_RASTERIZER_DESC rsd{};
    rsd.FillMode              = D3D11_FILL_SOLID;
    rsd.CullMode              = D3D11_CULL_NONE;
    rsd.FrontCounterClockwise = TRUE;
    rsd.ScissorEnable         = TRUE;
    rsd.DepthClipEnable       = TRUE;
    rsd.MultisampleEnable     = (efb_msaa_samples_ > 1u) ? TRUE : FALSE;
    ID3D11RasterizerState* rs_none = nullptr;
    dev->CreateRasterizerState(&rsd, &rs_none);
    rs_cull_none_ = rs_none;

    rsd.CullMode = D3D11_CULL_FRONT;
    ID3D11RasterizerState* rs_front = nullptr;
    dev->CreateRasterizerState(&rsd, &rs_front);
    rs_cull_front_ = rs_front;

    // Cel-shading inverted-hull outline state: subtle negative depth bias prevents outline z-fighting
    D3D11_RASTERIZER_DESC rsd_outline = rsd;
    rsd_outline.DepthBias             = -8;
    rsd_outline.SlopeScaledDepthBias  = -0.5f;
    rsd_outline.AntialiasedLineEnable = TRUE;
    ID3D11RasterizerState* rs_front_outline = nullptr;
    dev->CreateRasterizerState(&rsd_outline, &rs_front_outline);
    rs_cull_front_outline_ = rs_front_outline;

    rsd.CullMode = D3D11_CULL_BACK;
    ID3D11RasterizerState* rs_back = nullptr;
    dev->CreateRasterizerState(&rsd, &rs_back);
    rs_cull_back_ = rs_back;

    rsd.CullMode          = D3D11_CULL_NONE;
    rsd.ScissorEnable     = FALSE;
    rsd.MultisampleEnable = FALSE;
    ID3D11RasterizerState* rs_fs = nullptr;
    dev->CreateRasterizerState(&rsd, &rs_fs);
    rs_fullscreen_ = rs_fs;

    rsd.ScissorEnable = TRUE;
    ID3D11RasterizerState* rs_fs_sc = nullptr;
    dev->CreateRasterizerState(&rsd, &rs_fs_sc);
    rs_fullscreen_scissor_ = rs_fs_sc;

    return (vs_ && ps_ && input_layout_ && scene_cb_ && default_white_srv_);
}
#endif

bool Win32D3D11Host::pump_messages() {
#ifdef _WIN32
    if (headless_) {
        return !close_requested_;
    }
    return pump_win32_window_messages(static_cast<HWND>(hwnd_), close_requested_);
#else
    return !close_requested_;
#endif
}

void Win32D3D11Host::begin_frame(float clear_r, float clear_g, float clear_b) {
    // Re-assert symmetric 2D ortho bounds on every frame
    active_ortho_bounds_      = compute_frame_symmetric_2d_ortho(cfg_.aspect_ratio, active_ortho_proj_);
    frame_open_               = initialized_;
    frame_failed_             = false;
    last_disp_gamma_          = 0u;
    frame_resolved_           = false;
    xfb_submitted_this_frame_ = false;
    last_rendered_batches_    = 0u;
    last_rendered_triangles_  = 0u;

#ifdef _WIN32
    if (!initialized_ || !d3d_context_ || !msaa_rtv_ || !msaa_dsv_) return;
    if (resize_pending_) (void)apply_pending_window_resize();
    auto* ctx = static_cast<ID3D11DeviceContext*>(d3d_context_);
    const float clear_col[4] = {clear_r, clear_g, clear_b, 1.0f};
    ctx->ClearRenderTargetView(static_cast<ID3D11RenderTargetView*>(msaa_rtv_), clear_col);
    ctx->ClearDepthStencilView(static_cast<ID3D11DepthStencilView*>(msaa_dsv_), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0u);
    if (output_rtv_) {
        const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        ctx->ClearRenderTargetView(static_cast<ID3D11RenderTargetView*>(output_rtv_), black);
    }
#else
    (void)clear_r; (void)clear_g; (void)clear_b;
#endif
}

bool Win32D3D11Host::submit_xfb_rgba8(uint32_t width, uint32_t height, const uint8_t* rgba8_pixels, bool display_as_43) {
#ifdef _WIN32
    if (!initialized_ || !d3d_device_ || !d3d_context_ || !rgba8_pixels || width == 0u || height == 0u) {
        return false;
    }
    auto* dev = static_cast<ID3D11Device*>(d3d_device_);
    auto* ctx = static_cast<ID3D11DeviceContext*>(d3d_context_);

    if (!xfb_tex_ || xfb_tex_w_ != width || xfb_tex_h_ != height) {
        safe_release<ID3D11ShaderResourceView>(xfb_srv_);
        safe_release<ID3D11Texture2D>(xfb_tex_);
        D3D11_TEXTURE2D_DESC td{};
        td.Width            = width;
        td.Height           = height;
        td.MipLevels        = 1u;
        td.ArraySize        = 1u;
        td.Format           = DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc.Count = 1u;
        td.Usage            = D3D11_USAGE_DEFAULT;
        td.BindFlags        = D3D11_BIND_SHADER_RESOURCE;
        ID3D11Texture2D* tex = nullptr;
        if (FAILED(dev->CreateTexture2D(&td, nullptr, &tex)) || !tex) {
            return false;
        }
        ID3D11ShaderResourceView* srv = nullptr;
        if (FAILED(dev->CreateShaderResourceView(tex, nullptr, &srv)) || !srv) {
            tex->Release();
            return false;
        }
        xfb_tex_   = tex;
        xfb_srv_   = srv;
        xfb_tex_w_ = width;
        xfb_tex_h_ = height;
    }

    ctx->UpdateSubresource(static_cast<ID3D11Resource*>(xfb_tex_), 0u, nullptr, rgba8_pixels, width * 4u, 0u);

    // Draw fullscreen textured quad onto EFB preserving aspect ratio without distortion
    auto* rtv = static_cast<ID3D11RenderTargetView*>(msaa_rtv_);
    auto* dsv = static_cast<ID3D11DepthStencilView*>(msaa_dsv_);
    ctx->OMSetRenderTargets(1u, &rtv, dsv);

    const HostViewportRect eb = compute_xfb_efb_rect(efb_width_, efb_height_, width, height, display_as_43);
    const D3D11_VIEWPORT vp = to_d3d_viewport(eb);
    ctx->RSSetViewports(1u, &vp);
    if (display_as_43 && rs_fullscreen_scissor_) {
        active_surface_ = PresentationSurfaceKind::PrerenderedFmvMovie;
        D3D11_RECT srect{};
        srect.left   = static_cast<LONG>((std::max)(0.0f, eb.x));
        srect.top    = static_cast<LONG>((std::max)(0.0f, eb.y));
        srect.right  = static_cast<LONG>((std::min)(static_cast<float>(efb_width_), eb.x + eb.width + 0.5f));
        srect.bottom = static_cast<LONG>((std::min)(static_cast<float>(efb_height_), eb.y + eb.height + 0.5f));
        ctx->RSSetScissorRects(1u, &srect);
        ctx->RSSetState(static_cast<ID3D11RasterizerState*>(rs_fullscreen_scissor_));
    } else if (rs_fullscreen_) {
        ctx->RSSetState(static_cast<ID3D11RasterizerState*>(rs_fullscreen_));
    }

    const float blend_factor[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    if (blend_opaque_)   ctx->OMSetBlendState(static_cast<ID3D11BlendState*>(blend_opaque_), blend_factor, 0xFFFFFFFFu);
    if (dss_depth_none_) ctx->OMSetDepthStencilState(static_cast<ID3D11DepthStencilState*>(dss_depth_none_), 0u);

    FxaaConstantsCPU fc{};
    fc.uInvScreenSize[0] = 1.0f / static_cast<float>(width);
    fc.uInvScreenSize[1] = 1.0f / static_cast<float>(height);
    fc.uBrightness       = 1.0f;
    fc.uGamma            = 1.0f;
    auto* fcb = static_cast<ID3D11Buffer*>(fxaa_cb_);
    ctx->UpdateSubresource(fcb, 0u, nullptr, &fc, 0u, 0u);
    ctx->PSSetConstantBuffers(0u, 1u, &fcb);

    auto* srv = static_cast<ID3D11ShaderResourceView*>(xfb_srv_);
    auto* ss  = static_cast<ID3D11SamplerState*>(sampler_linear_clamp_);
    ctx->IASetInputLayout(nullptr);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->VSSetShader(static_cast<ID3D11VertexShader*>(fxaa_vs_), nullptr, 0u);
    ctx->PSSetShader(static_cast<ID3D11PixelShader*>(blit_ps_), nullptr, 0u);
    ctx->PSSetShaderResources(0u, 1u, &srv);
    ctx->PSSetSamplers(0u, 1u, &ss);
    ctx->Draw(3u, 0u);

    ID3D11ShaderResourceView* null_srv = nullptr;
    ctx->PSSetShaderResources(0u, 1u, &null_srv);
    xfb_submitted_this_frame_ = true;
    return true;
#else
    (void)width; (void)height; (void)rgba8_pixels; (void)display_as_43;
    return false;
#endif
}

bool Win32D3D11Host::submit_xfb_yuy2(uint32_t width, uint32_t height, const uint8_t* yuy2_be,
                                     size_t src_byte_len, uint32_t src_stride_bytes, bool display_as_43) {
    std::vector<uint8_t> rgba;
    if (!convert_gc_xfb_yuy2_to_rgba8(yuy2_be, src_byte_len, width, height, rgba, src_stride_bytes)) {
        return false;
    }
    return submit_xfb_rgba8(width, height, rgba.data(), display_as_43);
}

#ifdef _WIN32
void* Win32D3D11Host::get_or_create_texture_srv(
    const GXBoundTexture& tex,
    const GXTlutSlot& tlut,
    const TextureDecodeFn& decode_fn
) {
    if (!d3d_device_ || tex.width == 0u || tex.height == 0u || !decode_fn) {
        return default_white_srv_;
    }
    const uint64_t key = compute_texture_cache_key(tex, tlut);
    if (auto it = tex_srv_cache_.find(key); it != tex_srv_cache_.end()) {
        it->second.last_use = ++cache_lru_tick_;
        ++gpu_texture_hits_;
        return it->second.view;
    }

    ++gpu_texture_misses_;
    const size_t expected = static_cast<size_t>(tex.width) * tex.height * 4u;
    if (expected > kGpuTextureCacheBudgetBytes) return default_white_srv_;
    const std::vector<uint8_t> rgba = decode_fn(tex, tlut);
    if (rgba.size() < expected) return default_white_srv_;

    while (!tex_srv_cache_.empty() &&
           (tex_srv_cache_.size() >= kMaxGpuCachedTextures || tex_srv_bytes_ + expected > kGpuTextureCacheBudgetBytes)) {
        const auto oldest = std::min_element(tex_srv_cache_.begin(), tex_srv_cache_.end(),
            [](const auto& lhs, const auto& rhs) { return lhs.second.last_use < rhs.second.last_use; });
        static_cast<ID3D11ShaderResourceView*>(oldest->second.view)->Release();
        tex_srv_bytes_ -= oldest->second.bytes;
        tex_srv_cache_.erase(oldest);
    }

    auto* dev = static_cast<ID3D11Device*>(d3d_device_);
    D3D11_TEXTURE2D_DESC td{};
    td.Width            = tex.width;
    td.Height           = tex.height;
    td.MipLevels        = 1u;
    td.ArraySize        = 1u;
    td.Format           = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1u;
    td.Usage            = D3D11_USAGE_IMMUTABLE;
    td.BindFlags        = D3D11_BIND_SHADER_RESOURCE;

    D3D11_SUBRESOURCE_DATA srd{rgba.data(), static_cast<UINT>(tex.width * 4u), 0u};
    ID3D11Texture2D* d3d_tex = nullptr;
    if (FAILED(dev->CreateTexture2D(&td, &srd, &d3d_tex)) || !d3d_tex) {
        return default_white_srv_;
    }
    ID3D11ShaderResourceView* srv = nullptr;
    dev->CreateShaderResourceView(d3d_tex, nullptr, &srv);
    d3d_tex->Release();
    if (!srv) return default_white_srv_;

    tex_srv_cache_.emplace(key, CachedSrv{srv, ++cache_lru_tick_, tex.data_vaddr, expected});
    tex_srv_bytes_ += expected;
    return srv;
}

void* Win32D3D11Host::get_or_create_text_srv(const std::string& utf8_text, int& out_w, int& out_h) {
    if (auto it = text_srv_cache_.find(utf8_text); it != text_srv_cache_.end()) {
        text_srv_lru_[utf8_text] = ++cache_lru_tick_;
        const auto sz = text_size_cache_[utf8_text];
        out_w = sz.first;
        out_h = sz.second;
        return it->second;
    }
    if (!d3d_device_ || utf8_text.empty()) return nullptr;

    l10n::ComicTextStyle style{};
    style.bake_fill_color = false; // Allow vertex color tinting while preserving dark comic ink outline
    l10n::RasterizedText bmp{};
    if (!l10n::rasterize_utf8_text_rgba8(utf8_text, style, bmp) || bmp.width <= 0 || bmp.height <= 0) {
        return nullptr;
    }

    if (text_srv_cache_.size() >= kMaxGpuCachedTexts) {
        auto oldest = text_srv_cache_.begin();
        uint64_t oldest_tick = ~0ULL;
        for (auto it = text_srv_cache_.begin(); it != text_srv_cache_.end(); ++it) {
            const uint64_t t = text_srv_lru_[it->first];
            if (t < oldest_tick) {
                oldest_tick = t;
                oldest = it;
            }
        }
        if (oldest != text_srv_cache_.end()) {
            if (oldest->second) static_cast<ID3D11ShaderResourceView*>(oldest->second)->Release();
            text_srv_lru_.erase(oldest->first);
            text_size_cache_.erase(oldest->first);
            text_srv_cache_.erase(oldest);
        }
    }

    auto* dev = static_cast<ID3D11Device*>(d3d_device_);
    D3D11_TEXTURE2D_DESC td{};
    td.Width            = static_cast<UINT>(bmp.width);
    td.Height           = static_cast<UINT>(bmp.height);
    td.MipLevels        = 1u;
    td.ArraySize        = 1u;
    td.Format           = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1u;
    td.Usage            = D3D11_USAGE_IMMUTABLE;
    td.BindFlags        = D3D11_BIND_SHADER_RESOURCE;

    D3D11_SUBRESOURCE_DATA srd{bmp.rgba8.data(), static_cast<UINT>(bmp.width * 4), 0u};
    ID3D11Texture2D* tex = nullptr;
    if (FAILED(dev->CreateTexture2D(&td, &srd, &tex)) || !tex) return nullptr;
    ID3D11ShaderResourceView* srv = nullptr;
    dev->CreateShaderResourceView(tex, nullptr, &srv);
    tex->Release();
    if (!srv) return nullptr;

    text_srv_cache_[utf8_text]  = srv;
    text_srv_lru_[utf8_text]    = ++cache_lru_tick_;
    text_size_cache_[utf8_text] = {bmp.width, bmp.height};
    out_w = bmp.width;
    out_h = bmp.height;
    return srv;
}

void Win32D3D11Host::resolve_efb() {
    if (!d3d_context_) return;
    auto* ctx = static_cast<ID3D11DeviceContext*>(d3d_context_);
    ID3D11ShaderResourceView* null_srv = nullptr;
    ID3D11RenderTargetView*   null_rtv = nullptr;
    ctx->PSSetShaderResources(0u, 1u, &null_srv);
    ctx->OMSetRenderTargets(1u, &null_rtv, nullptr);

    if (efb_msaa_samples_ > 1u && efb_resolved_tex_ && efb_color_tex_) {
        ctx->ResolveSubresource(
            static_cast<ID3D11Resource*>(efb_resolved_tex_), 0u,
            static_cast<ID3D11Resource*>(efb_color_tex_), 0u,
            DXGI_FORMAT_R8G8B8A8_UNORM
        );
    }

}

void Win32D3D11Host::resolve_and_postprocess_to_output() {
    if (!d3d_context_ || !output_rtv_ || !efb_resolved_srv_ || !fxaa_vs_ || !blit_ps_) return;
    resolve_efb();
    auto* ctx = static_cast<ID3D11DeviceContext*>(d3d_context_);
    ID3D11ShaderResourceView* null_srv = nullptr;
    auto* out_rtv = static_cast<ID3D11RenderTargetView*>(output_rtv_);
    ctx->OMSetRenderTargets(1u, &out_rtv, nullptr);

    const MaskedPillarboxViewport mask_vp = compute_surface_mask_viewport(
        active_surface_, cfg_.aspect_ratio, output_width_, output_height_);
    if (mask_vp.has_pillarbox_masks) {
        const float film_black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        ctx->ClearRenderTargetView(out_rtv, film_black);
    }
    const D3D11_VIEWPORT out_vp = to_d3d_viewport(mask_vp.content_vp);
    ctx->RSSetViewports(1u, &out_vp);
    if (mask_vp.has_pillarbox_masks && rs_fullscreen_scissor_) {
        D3D11_RECT srect{};
        srect.left   = static_cast<LONG>(mask_vp.scissor[0]);
        srect.top    = static_cast<LONG>(mask_vp.scissor[1]);
        srect.right  = static_cast<LONG>(mask_vp.scissor[0] + mask_vp.scissor[2]);
        srect.bottom = static_cast<LONG>(mask_vp.scissor[1] + mask_vp.scissor[3]);
        ctx->RSSetScissorRects(1u, &srect);
        ctx->RSSetState(static_cast<ID3D11RasterizerState*>(rs_fullscreen_scissor_));
    } else if (rs_fullscreen_) {
        ctx->RSSetState(static_cast<ID3D11RasterizerState*>(rs_fullscreen_));
    }

    const float blend_factor[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    if (blend_opaque_)   ctx->OMSetBlendState(static_cast<ID3D11BlendState*>(blend_opaque_), blend_factor, 0xFFFFFFFFu);
    if (dss_depth_none_) ctx->OMSetDepthStencilState(static_cast<ID3D11DepthStencilState*>(dss_depth_none_), 0u);

    const bool use_fxaa = (cfg_.enable_fxaa || cfg_.msaa_mode == AntiAliasingMode::FXAA) && (fxaa_ps_ != nullptr);
    auto* fcb = static_cast<ID3D11Buffer*>(fxaa_cb_);
    if (fcb) {
        FxaaConstantsCPU fc{};
        fc.uInvScreenSize[0] = 1.0f / static_cast<float>((std::max)(1u, efb_width_));
        fc.uInvScreenSize[1] = 1.0f / static_cast<float>((std::max)(1u, efb_height_));
        fc.uSubpixQuality    = fxaa_subpix_quality();
        fc.uEdgeThreshold    = fxaa_edge_threshold();
        fc.uBrightness       = std::clamp(cfg_.brightness, 0.50f, 2.00f);
        fc.uGamma            = resolve_disp_gamma_value(last_disp_gamma_);
        ctx->UpdateSubresource(fcb, 0u, nullptr, &fc, 0u, 0u);
        ctx->PSSetConstantBuffers(0u, 1u, &fcb);
    }

    auto* srv = static_cast<ID3D11ShaderResourceView*>(efb_resolved_srv_);
    auto* ss  = static_cast<ID3D11SamplerState*>(sampler_linear_clamp_);
    ctx->IASetInputLayout(nullptr);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->VSSetShader(static_cast<ID3D11VertexShader*>(fxaa_vs_), nullptr, 0u);
    ctx->PSSetShader(static_cast<ID3D11PixelShader*>(use_fxaa ? fxaa_ps_ : blit_ps_), nullptr, 0u);
    ctx->PSSetShaderResources(0u, 1u, &srv);
    if (ss) ctx->PSSetSamplers(0u, 1u, &ss);
    ctx->Draw(3u, 0u);
    ctx->PSSetShaderResources(0u, 1u, &null_srv);
}

void Win32D3D11Host::render_overlay_texts_to_output(const GXFrameData& frame) {
    const auto& overlays = frame.overlay_texts;
    if (overlays.empty() || !d3d_context_ || !output_rtv_ || !vs_ || !ps_ || !input_layout_ || !scene_cb_) {
        return;
    }

    std::vector<GXVertex> ov_verts;
    std::vector<uint32_t> ov_indices;
    struct OvDrawItem { Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv; uint32_t idx_off; };
    std::vector<OvDrawItem> ov_items;
    ov_verts.reserve(overlays.size() * 8u);
    ov_indices.reserve(overlays.size() * 12u);
    ov_items.reserve(overlays.size() * 2u);

    auto push_quad = [&](void* tsrv, float x, float y, float w, float h, float r, float g, float b, float a) {
        if (ov_verts.size() + 4u > kHostMaxDynamicVertices || ov_indices.size() + 6u > kHostMaxDynamicIndices) return;
        const uint32_t vbase = static_cast<uint32_t>(ov_verts.size());
        const uint32_t ibase = static_cast<uint32_t>(ov_indices.size());
        ov_verts.push_back({{x,     y,     0.1f}, {0, 0, 1}, {r, g, b, a}, {0.0f, 0.0f}});
        ov_verts.push_back({{x + w, y,     0.1f}, {0, 0, 1}, {r, g, b, a}, {1.0f, 0.0f}});
        ov_verts.push_back({{x + w, y + h, 0.1f}, {0, 0, 1}, {r, g, b, a}, {1.0f, 1.0f}});
        ov_verts.push_back({{x,     y + h, 0.1f}, {0, 0, 1}, {r, g, b, a}, {0.0f, 1.0f}});
        ov_indices.push_back(vbase + 0u); ov_indices.push_back(vbase + 1u); ov_indices.push_back(vbase + 2u);
        ov_indices.push_back(vbase + 0u); ov_indices.push_back(vbase + 2u); ov_indices.push_back(vbase + 3u);
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view(static_cast<ID3D11ShaderResourceView*>(tsrv));
        ov_items.push_back({std::move(view), ibase});
    };

    const float src_x = static_cast<float>(frame.disp_copy_src[0]);
    const float src_y = static_cast<float>(frame.disp_copy_src[1]);
    const float src_w = static_cast<float>((std::max)(16u, static_cast<uint32_t>(frame.disp_copy_src[2])));
    const float src_h = static_cast<float>((std::max)(16u, static_cast<uint32_t>(frame.disp_copy_src[3])));

    for (const auto& item : overlays) {
        int tw = 0, th = 0;
        void* tsrv = get_or_create_text_srv(item.text, tw, th);
        if (!tsrv || tw <= 0 || th <= 0) continue;
        const float w = static_cast<float>(tw) * item.scale;
        const float h = static_cast<float>(th) * item.scale;
        const ClampedTextPlacement cl = clamp_overlay_text_rect(item.x, item.y, w, h, src_x, src_y, src_w, src_h);
        const float r = ((item.rgba >> 24u) & 0xFFu) / 255.0f;
        const float g = ((item.rgba >> 16u) & 0xFFu) / 255.0f;
        const float b = ((item.rgba >> 8u)  & 0xFFu) / 255.0f;
        const float a = (item.rgba & 0xFFu) / 255.0f;
        if (default_white_srv_) {
            const float pad_x = 14.0f;
            const float pad_y = 12.0f;
            const float bx = (std::max)(src_x, cl.x - pad_x);
            const float by = (std::max)(src_y, cl.y - pad_y);
            const float br = (std::min)(src_x + src_w, cl.x + cl.w + pad_x);
            const float bb = (std::min)(src_y + src_h, cl.y + cl.h + pad_y);
            push_quad(default_white_srv_, bx, by, (std::max)(1.0f, br - bx), (std::max)(1.0f, bb - by), 0.04f, 0.05f, 0.09f, a * 0.90f);
        }
        push_quad(tsrv, cl.x + 1.5f, cl.y + 1.5f, cl.w, cl.h, 0.0f, 0.0f, 0.0f, a * 0.85f);
        push_quad(tsrv, cl.x, cl.y, cl.w, cl.h, r, g, b, a);
    }
    if (ov_items.empty()) return;

    auto* ctx = static_cast<ID3D11DeviceContext*>(d3d_context_);
    if (!stream_geometry(ov_verts.data(), ov_verts.size(), ov_indices.data(), ov_indices.size())) return;

    auto* out_rtv = static_cast<ID3D11RenderTargetView*>(output_rtv_);
    ctx->OMSetRenderTargets(1u, &out_rtv, nullptr);
    const HostViewportRect out_rect = compute_output_viewport_rect(cfg_.aspect_ratio, output_width_, output_height_);
    const D3D11_VIEWPORT out_vp = to_d3d_viewport(out_rect);
    ctx->RSSetViewports(1u, &out_vp);
    if (rs_fullscreen_) ctx->RSSetState(static_cast<ID3D11RasterizerState*>(rs_fullscreen_));

    UINT stride = sizeof(GXVertex);
    UINT offset = 0u;
    auto* vb = static_cast<ID3D11Buffer*>(dynamic_vb_);
    auto* ib = static_cast<ID3D11Buffer*>(dynamic_ib_);
    auto* cb = static_cast<ID3D11Buffer*>(scene_cb_);
    ctx->IASetInputLayout(static_cast<ID3D11InputLayout*>(input_layout_));
    ctx->IASetVertexBuffers(0u, 1u, &vb, &stride, &offset);
    ctx->IASetIndexBuffer(ib, DXGI_FORMAT_R32_UINT, 0u);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->VSSetShader(static_cast<ID3D11VertexShader*>(vs_), nullptr, 0u);
    ctx->PSSetShader(static_cast<ID3D11PixelShader*>(ps_), nullptr, 0u);

    GXSceneConstantsCPU cdata{};
    fill_centered_43_overlay_ortho_rect(cdata.uProjection, src_x, src_y, src_w, src_h, out_rect.width, out_rect.height);
    cdata.uModelView[0][0] = cdata.uModelView[1][1] = cdata.uModelView[2][2] = cdata.uModelView[3][3] = 1.0f;
    cdata.uTevColor0[0] = cdata.uTevColor0[1] = cdata.uTevColor0[2] = cdata.uTevColor0[3] = 1.0f;
    cdata.uKonstColor[0] = cdata.uKonstColor[1] = cdata.uKonstColor[2] = cdata.uKonstColor[3] = 1.0f;
    cdata.uViewportSize[0] = out_rect.width;
    cdata.uViewportSize[1] = out_rect.height;
    cdata.uEnableAlphaTest = 0u;
    cdata.uAlphaRef        = 0.01f;
    cdata.uTevMode         = 0u; // Modulate texture * vertex color
    cdata.uTevScale        = 1.0f;
    cdata.uStage1Mode      = 0u;
    if (!write_discard(ctx, cb, &cdata, sizeof(cdata))) return;
    ctx->VSSetConstantBuffers(0u, 1u, &cb);
    ctx->PSSetConstantBuffers(0u, 1u, &cb);

    const float blend_factor[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    if (blend_alpha_)    ctx->OMSetBlendState(static_cast<ID3D11BlendState*>(blend_alpha_), blend_factor, 0xFFFFFFFFu);
    if (dss_depth_none_) ctx->OMSetDepthStencilState(static_cast<ID3D11DepthStencilState*>(dss_depth_none_), 0u);
    auto* ss = static_cast<ID3D11SamplerState*>(sampler_linear_clamp_);
    if (ss) ctx->PSSetSamplers(0u, 1u, &ss);

    for (const auto& oi : ov_items) {
        auto* srv = oi.srv.Get();
        ctx->PSSetShaderResources(0u, 1u, &srv);
        ctx->DrawIndexed(6u, oi.idx_off, 0);
    }
    ID3D11ShaderResourceView* null_srv = nullptr;
    ctx->PSSetShaderResources(0u, 1u, &null_srv);
}
#endif

#ifdef _WIN32
bool Win32D3D11Host::stream_geometry(const GXVertex* vertices, size_t vertex_count,
                                     const uint32_t* indices, size_t index_count) {
    auto* dev = static_cast<ID3D11Device*>(d3d_device_);
    auto* ctx = static_cast<ID3D11DeviceContext*>(d3d_context_);
    const size_t vb_bytes = vertex_count * sizeof(GXVertex);
    const size_t ib_bytes = index_count * sizeof(uint32_t);
    return ensure_dynamic_buffer(dev, dynamic_vb_, dynamic_vb_bytes_, vb_bytes, 65536u * sizeof(GXVertex),
                                 kHostMaxDynamicVertices * sizeof(GXVertex), D3D11_BIND_VERTEX_BUFFER) &&
           ensure_dynamic_buffer(dev, dynamic_ib_, dynamic_ib_bytes_, ib_bytes, 196608u * sizeof(uint32_t),
                                 kHostMaxDynamicIndices * sizeof(uint32_t), D3D11_BIND_INDEX_BUFFER) &&
           write_discard(ctx, dynamic_vb_, vertices, vb_bytes) && write_discard(ctx, dynamic_ib_, indices, ib_bytes);
}
#endif

void Win32D3D11Host::render_frame(const GXFrameData& frame, const TextureDecodeFn& decode_fn) {
    frame_failed_ = !render_frame_impl(frame, decode_fn, false);
}

bool Win32D3D11Host::render_efb_and_capture(const GXFrameData& frame, const TextureDecodeFn& decode_fn,
                                           uint32_t& out_w, uint32_t& out_h, std::vector<uint8_t>& out_rgba) {
    return render_frame_impl(frame, decode_fn, true) && capture_framebuffer_impl(out_w, out_h, out_rgba, true);
}

bool Win32D3D11Host::render_frame_impl(const GXFrameData& frame, const TextureDecodeFn& decode_fn, bool efb_only) {
#ifdef _WIN32
    if (!initialized_ || !d3d_context_ || !msaa_rtv_ || !msaa_dsv_) return false;
    if (!efb_only && !headless_ && (IsIconic(static_cast<HWND>(hwnd_)) || !output_rtv_)) return false;
    if (!efb_only) last_disp_gamma_ = frame.disp_copy_gamma;
    last_rendered_batches_ = last_rendered_triangles_ = 0u;

    auto* ctx = static_cast<ID3D11DeviceContext*>(d3d_context_);
    if (efb_only) {
        float clear[4]{};
        for (size_t channel = 0u; channel < 4u; ++channel) {
            clear[channel] = static_cast<float>(frame.clear_rgba[channel]) / 255.0f;
        }
        ctx->ClearRenderTargetView(static_cast<ID3D11RenderTargetView*>(msaa_rtv_), clear);
        ctx->ClearDepthStencilView(static_cast<ID3D11DepthStencilView*>(msaa_dsv_), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0u);
    }
    const float src_x = static_cast<float>(frame.disp_copy_src[0]);
    const float src_y = static_cast<float>(frame.disp_copy_src[1]);
    const float src_w = static_cast<float>((std::max)(16u, static_cast<uint32_t>(frame.disp_copy_src[2])));
    const float src_h = static_cast<float>((std::max)(16u, static_cast<uint32_t>(frame.disp_copy_src[3])));

    if (!frame.vertices.empty() && !frame.indices.empty() && !frame.draw_batches.empty()) {
        const size_t v_count = (std::min)(frame.vertices.size(), kHostMaxDynamicVertices);
        const size_t i_count = (std::min)(frame.indices.size(), kHostMaxDynamicIndices);

        if (!stream_geometry(frame.vertices.data(), v_count, frame.indices.data(), i_count)) return false;

        auto* dev = static_cast<ID3D11Device*>(d3d_device_);
        auto* ctx1 = static_cast<ID3D11DeviceContext1*>(d3d_context1_);
        D3D11_MAPPED_SUBRESOURCE scene_map{};
        const size_t scene_bytes = frame.draw_batches.size() * kSceneConstantStride;
        constexpr size_t kMaxSceneStreamBytes = kHostMaxDynamicIndices / 3u * kSceneConstantStride;
        if (ctx1 && ensure_dynamic_buffer(dev, scene_stream_, scene_stream_bytes_, scene_bytes,
                                          64u * kSceneConstantStride, kMaxSceneStreamBytes, D3D11_BIND_CONSTANT_BUFFER) &&
            SUCCEEDED(ctx->Map(static_cast<ID3D11Buffer*>(scene_stream_), 0u, D3D11_MAP_WRITE_DISCARD, 0u, &scene_map))) {
            auto* output = static_cast<uint8_t*>(scene_map.pData);
            for (const auto& batch : frame.draw_batches) {
                const auto constants = make_gx_scene_constants(batch, src_x, src_y, src_w, src_h, efb_width_, efb_height_);
                std::memcpy(output, &constants, sizeof(constants));
                output += kSceneConstantStride;
            }
            ctx->Unmap(static_cast<ID3D11Buffer*>(scene_stream_), 0u);
        } else {
            ctx1 = nullptr;
        }

        auto* rtv = static_cast<ID3D11RenderTargetView*>(msaa_rtv_);
        auto* dsv = static_cast<ID3D11DepthStencilView*>(msaa_dsv_);
        ctx->OMSetRenderTargets(1u, &rtv, dsv);

        UINT stride = sizeof(GXVertex);
        UINT offset = 0u;
        auto* vb = static_cast<ID3D11Buffer*>(dynamic_vb_);
        auto* ib = static_cast<ID3D11Buffer*>(dynamic_ib_);
        auto* cb = static_cast<ID3D11Buffer*>(scene_cb_);
        ctx->IASetInputLayout(static_cast<ID3D11InputLayout*>(input_layout_));
        ctx->IASetVertexBuffers(0u, 1u, &vb, &stride, &offset);
        ctx->IASetIndexBuffer(ib, DXGI_FORMAT_R32_UINT, 0u);
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ctx->VSSetShader(static_cast<ID3D11VertexShader*>(vs_), nullptr, 0u);
        ctx->PSSetShader(static_cast<ID3D11PixelShader*>(ps_), nullptr, 0u);
        if (!ctx1) {
            ctx->VSSetConstantBuffers(0u, 1u, &cb);
            ctx->PSSetConstantBuffers(0u, 1u, &cb);
        }

        const float blend_factor[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        uint32_t cur_samp0 = ~0u;
        uint32_t cur_samp1 = ~0u;

        const auto film = find_paired_film_strip_batches(frame, v_count, i_count, src_x, src_y, src_w, src_h);
        for (size_t batch_index = 0; batch_index < frame.draw_batches.size(); ++batch_index) {
            const auto& batch = frame.draw_batches[batch_index];
            if (!gx_batch_indices_fit(batch, frame.indices.data(), i_count, v_count, v_count != frame.vertices.size())) continue;
            if (batch.cull_mode == 3u || batch.alpha_compare.is_always_fail()) continue;

            const bool full_efb = (batch_index >= film.first && batch_index < film.second) || should_ortho_batch_fill_efb(
                batch, frame.vertices.data(), v_count, frame.indices.data(), i_count,
                src_x, src_y, src_w, src_h);
            const HostViewportRect eb = compute_2d_ortho_efb_bounds(efb_width_, efb_height_, full_efb);
            const float sx = eb.width / src_w;
            const float sy = eb.height / src_h;

            void* rs_ptr = rs_cull_none_;
            if (batch.cull_mode == 1u) {
                rs_ptr = (is_cel_outline_pass(batch) && rs_cull_front_outline_) ? rs_cull_front_outline_ : rs_cull_front_;
            } else if (batch.cull_mode == 2u && rs_cull_back_) {
                rs_ptr = rs_cull_back_;
            }
            ctx->RSSetState(static_cast<ID3D11RasterizerState*>(rs_ptr));

            D3D11_VIEWPORT bvp{};
            bvp.TopLeftX = eb.x + (batch.viewport[0] - src_x) * sx;
            bvp.TopLeftY = eb.y + (batch.viewport[1] - src_y) * sy;
            bvp.Width    = (batch.viewport[2] > 0.0f) ? (batch.viewport[2] * sx) : eb.width;
            bvp.Height   = (batch.viewport[3] > 0.0f) ? (batch.viewport[3] * sy) : eb.height;
            bvp.MinDepth = std::clamp(batch.viewport[4], 0.0f, 1.0f);
            bvp.MaxDepth = std::clamp(batch.viewport[5], bvp.MinDepth, 1.0f);
            if (bvp.MaxDepth <= bvp.MinDepth) { bvp.MinDepth = 0.0f; bvp.MaxDepth = 1.0f; }
            ctx->RSSetViewports(1u, &bvp);

            const int32_t sc_x = static_cast<int32_t>(batch.scissor[0]) - static_cast<int32_t>(frame.disp_copy_src[0]);
            const int32_t sc_y = static_cast<int32_t>(batch.scissor[1]) - static_cast<int32_t>(frame.disp_copy_src[1]);
            const uint32_t raw_sw = (batch.scissor[2] > 0u) ? batch.scissor[2] : static_cast<uint32_t>(src_w);
            const uint32_t raw_sh = (batch.scissor[3] > 0u) ? batch.scissor[3] : static_cast<uint32_t>(src_h);
            D3D11_RECT srect{};
            srect.left   = static_cast<LONG>(std::clamp(eb.x + static_cast<float>(sc_x) * sx, 0.0f, static_cast<float>(efb_width_)));
            srect.top    = static_cast<LONG>(std::clamp(eb.y + static_cast<float>(sc_y) * sy, 0.0f, static_cast<float>(efb_height_)));
            srect.right  = static_cast<LONG>(std::clamp(eb.x + static_cast<float>(sc_x + static_cast<int32_t>(raw_sw)) * sx + 0.5f, static_cast<float>(srect.left), static_cast<float>(efb_width_)));
            srect.bottom = static_cast<LONG>(std::clamp(eb.y + static_cast<float>(sc_y + static_cast<int32_t>(raw_sh)) * sy + 0.5f, static_cast<float>(srect.top), static_cast<float>(efb_height_)));
            ctx->RSSetScissorRects(1u, &srect);

            if (ctx1) {
                const UINT first = static_cast<UINT>(batch_index * kSceneConstantRange);
                auto* cb_stream = static_cast<ID3D11Buffer*>(scene_stream_);
                ctx1->VSSetConstantBuffers1(0u, 1u, &cb_stream, &first, &kSceneConstantRange);
                ctx1->PSSetConstantBuffers1(0u, 1u, &cb_stream, &first, &kSceneConstantRange);
            } else {
                const auto constants = make_gx_scene_constants(batch, src_x, src_y, src_w, src_h, efb_width_, efb_height_);
                if (!write_discard(ctx, cb, &constants, sizeof(constants))) continue;
            }

            const uint32_t ws = (batch.texture.wrap_s <= 2u) ? batch.texture.wrap_s : 1u;
            const uint32_t wt = (batch.texture.wrap_t <= 2u) ? batch.texture.wrap_t : 1u;
            const uint32_t sidx = ws * 3u + wt;
            if (sidx != cur_samp0 && samplers_[sidx]) {
                cur_samp0 = sidx;
                auto* bss = static_cast<ID3D11SamplerState*>(samplers_[sidx]);
                ctx->PSSetSamplers(0u, 1u, &bss);
            }
            void* srv0_raw = batch.has_texture ? get_or_create_texture_srv(batch.texture, batch.tlut, decode_fn) : default_white_srv_;
            auto* srv0 = static_cast<ID3D11ShaderResourceView*>(srv0_raw);
            ctx->PSSetShaderResources(0u, 1u, &srv0);

            if (batch.has_stage1_tex) {
                const uint32_t ws1 = (batch.stage1_texture.wrap_s <= 2u) ? batch.stage1_texture.wrap_s : 1u;
                const uint32_t wt1 = (batch.stage1_texture.wrap_t <= 2u) ? batch.stage1_texture.wrap_t : 1u;
                const uint32_t sidx1 = ws1 * 3u + wt1;
                if (sidx1 != cur_samp1 && samplers_[sidx1]) {
                    cur_samp1 = sidx1;
                    auto* bss1 = static_cast<ID3D11SamplerState*>(samplers_[sidx1]);
                    ctx->PSSetSamplers(1u, 1u, &bss1);
                }
                void* srv1_raw = get_or_create_texture_srv(batch.stage1_texture, batch.stage1_tlut, decode_fn);
                auto* srv1 = static_cast<ID3D11ShaderResourceView*>(srv1_raw);
                ctx->PSSetShaderResources(1u, 1u, &srv1);
            }

            void* blend_ptr = get_or_create_d3d11_blend_state(
                static_cast<ID3D11Device*>(d3d_device_), static_cast<ID3D11Device1*>(d3d_logic_device_),
                batch, blend_opaque_, blend_alpha_, blend_additive_);
            if (!blend_ptr) continue;
            ctx->OMSetBlendState(static_cast<ID3D11BlendState*>(blend_ptr), blend_factor, 0xFFFFFFFFu);

            void* dss_ptr = get_or_create_d3d11_depth_state(
                static_cast<ID3D11Device*>(d3d_device_), batch, dss_depth_none_, dss_depth_rw_, dss_depth_ro_);
            ctx->OMSetDepthStencilState(static_cast<ID3D11DepthStencilState*>(dss_ptr), 0u);

            ctx->DrawIndexed(batch.index_count, batch.index_offset, 0);
            ++last_rendered_batches_;
            last_rendered_triangles_ += batch.index_count / 3u;
        }
    }

    if (efb_only) {
        resolve_efb();
        return true;
    }
    resolve_and_postprocess_to_output();
    if (!frame.overlay_texts.empty()) {
        render_overlay_texts_to_output(frame);
    }
    frame_resolved_ = true;
    return true;
#else
    (void)frame; (void)decode_fn; (void)efb_only;
    return false;
#endif
}

void Win32D3D11Host::end_frame_and_present() {
#ifdef _WIN32
    if (!frame_open_) return;
    frame_open_ = false;
    if (frame_failed_ || !initialized_ || !output_rtv_ || (!headless_ && IsIconic(static_cast<HWND>(hwnd_)))) return;
    if (!frame_resolved_) {
        resolve_and_postprocess_to_output();
        frame_resolved_ = true;
    }
    if (!headless_ && swap_chain_) {
        // Never call ID3D11DeviceContext::Flush() in the live frame loop!
        const UINT sync_interval = (cfg_.vsync && !cfg_.limit_fps_60) ? 1u : 0u;
        const auto status = static_cast<IDXGISwapChain*>(swap_chain_)->Present(sync_interval, 0u);
        last_present_occluded_ = status == DXGI_STATUS_OCCLUDED;
        window_present_observed_ = status == S_OK || last_present_occluded_;
        // A completed EFB still feeds captures when desktop composition hides the window.
        if (FAILED(status)) return;
    }
    ++completed_output_frames_;
#endif
}

bool Win32D3D11Host::capture_framebuffer_rgba8(uint32_t& out_w, uint32_t& out_h, std::vector<uint8_t>& out_rgba) {
    return capture_framebuffer_impl(out_w, out_h, out_rgba, false);
}

bool Win32D3D11Host::capture_framebuffer_impl(uint32_t& out_w, uint32_t& out_h,
                                              std::vector<uint8_t>& out_rgba, bool efb_only) {
#ifdef _WIN32
    if (!initialized_ || !d3d_device_ || !d3d_context_) return false;
    if (!efb_only && !frame_resolved_) {
        resolve_and_postprocess_to_output();
        frame_resolved_ = true;
    }
    auto* dev = static_cast<ID3D11Device*>(d3d_device_);
    auto* ctx = static_cast<ID3D11DeviceContext*>(d3d_context_);

    ID3D11Texture2D* src_tex = nullptr;
    if (!efb_only && headless_ && output_tex_) {
        src_tex = static_cast<ID3D11Texture2D*>(output_tex_);
    } else if (efb_resolved_tex_) {
        // Windowed mode: ALWAYS read from our owned non-MSAA RGBA8 EFB resolve target.
        // Never read swap_chain_->GetBuffer(0) after Present(), whose DISCARD contents are undefined!
        src_tex = static_cast<ID3D11Texture2D*>(efb_resolved_tex_);
    } else if (efb_color_tex_ && efb_msaa_samples_ <= 1u) {
        src_tex = static_cast<ID3D11Texture2D*>(efb_color_tex_);
    }
    if (!src_tex) return false;

    D3D11_TEXTURE2D_DESC desc{};
    src_tex->GetDesc(&desc);

    auto* staging = static_cast<ID3D11Texture2D*>(readback_staging_tex_);
    if (!staging || readback_staging_w_ != desc.Width || readback_staging_h_ != desc.Height) {
        safe_release<ID3D11Texture2D>(readback_staging_tex_);
        readback_staging_w_ = 0u;
        readback_staging_h_ = 0u;
        D3D11_TEXTURE2D_DESC sdesc = desc;
        sdesc.SampleDesc.Count = 1u;
        sdesc.SampleDesc.Quality = 0u;
        sdesc.Usage = D3D11_USAGE_STAGING;
        sdesc.BindFlags = 0u;
        sdesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        sdesc.MiscFlags = 0u;
        if (FAILED(dev->CreateTexture2D(&sdesc, nullptr, &staging)) || !staging) {
            return false;
        }
        readback_staging_tex_ = staging;
        readback_staging_w_   = desc.Width;
        readback_staging_h_   = desc.Height;
    }
    ctx->CopyResource(staging, src_tex);

    D3D11_MAPPED_SUBRESOURCE mapped{};
    bool ok = false;
    if (SUCCEEDED(ctx->Map(staging, 0u, D3D11_MAP_READ, 0u, &mapped))) {
        out_w = desc.Width;
        out_h = desc.Height;
        out_rgba.resize(static_cast<size_t>(out_w) * static_cast<size_t>(out_h) * 4u);
        const auto* src_bytes = static_cast<const uint8_t*>(mapped.pData);
        const bool is_bgra = (desc.Format == DXGI_FORMAT_B8G8R8A8_UNORM || desc.Format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB);
        for (uint32_t y = 0u; y < out_h; ++y) {
            const uint8_t* srow = src_bytes + static_cast<size_t>(y) * mapped.RowPitch;
            uint8_t* drow = out_rgba.data() + static_cast<size_t>(y) * static_cast<size_t>(out_w) * 4u;
            if (is_bgra) {
                for (uint32_t x = 0u; x < out_w; ++x) {
                    drow[x * 4u + 0u] = srow[x * 4u + 2u];
                    drow[x * 4u + 1u] = srow[x * 4u + 1u];
                    drow[x * 4u + 2u] = srow[x * 4u + 0u];
                    drow[x * 4u + 3u] = srow[x * 4u + 3u];
                }
            } else {
                std::memcpy(drow, srow, static_cast<size_t>(out_w) * 4u);
            }
        }
        ctx->Unmap(staging, 0u);
        ok = true;
    }

    return ok;
#else
    (void)efb_only; (void)out_w; (void)out_h; (void)out_rgba;
    return false;
#endif
}

bool Win32D3D11Host::dump_framebuffer_bmp(const std::string& path) {
    uint32_t w = 0u, h = 0u;
    std::vector<uint8_t> rgba;
    if (!capture_framebuffer_rgba8(w, h, rgba)) {
        return false;
    }
    return write_bmp24_from_rgba8(path, w, h, rgba.data(), static_cast<size_t>(w) * 4u, false);
}

bool Win32D3D11Host::dump_framebuffer_png(const std::string& path) {
    uint32_t w = 0u, h = 0u;
    std::vector<uint8_t> rgba;
    if (!capture_framebuffer_rgba8(w, h, rgba)) {
        return false;
    }
    return write_png24_from_rgba8(path, w, h, rgba.data(), static_cast<size_t>(w) * 4u, false);
}

} // namespace vj

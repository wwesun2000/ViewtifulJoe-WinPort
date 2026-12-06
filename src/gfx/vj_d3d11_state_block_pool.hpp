#pragma once

// ============================================================================
// Viewtiful Joe WinPort — D3D11 Rasterizer/Blend/Depth State Descriptor
// Interning Pool (Canonical GX -> D3D11 Mapping & Bounded LRU Eviction)
// Standalone C++20, zero <d3d11.h> / <windows.h> dependency.
// Uses distinct D3d11Sb* identifiers to coexist cleanly with
// vj_gx_efb_fog_state.hpp and vj_gx_types.hpp.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <vector>

namespace vj::gfx {

enum class D3d11SbCullMode : uint8_t {
    None  = 0u,
    Front = 1u,
    Back  = 2u
};

enum class D3d11SbCompareFunc : uint8_t {
    Never        = 0u,
    Less         = 1u,
    Equal        = 2u,
    LessEqual    = 3u,
    Greater      = 4u,
    NotEqual     = 5u,
    GreaterEqual = 6u,
    Always       = 7u
};

enum class D3d11SbBlendFactor : uint8_t {
    Zero         = 0u,
    One          = 1u,
    SrcColor     = 2u,
    InvSrcColor  = 3u,
    SrcAlpha     = 4u,
    InvSrcAlpha  = 5u,
    DstAlpha     = 6u,
    InvDstAlpha  = 7u,
    DstColor     = 8u,
    InvDstColor  = 9u
};

enum class D3d11SbBlendOp : uint8_t {
    Add        = 0u,
    Subtract   = 1u,
    RevSub     = 2u
};

struct D3d11SbRasterKey {
    D3d11SbCullMode cull_mode        = D3d11SbCullMode::Back;
    bool            front_ccw        = false;
    bool            scissor_enable   = true;
    bool            depth_clip       = true;
    bool            multisample      = false;

    [[nodiscard]] bool operator==(const D3d11SbRasterKey&) const noexcept = default;
};

struct D3d11SbDepthKey {
    bool               depth_enable = true;
    bool               depth_write  = true;
    D3d11SbCompareFunc depth_func   = D3d11SbCompareFunc::LessEqual;

    [[nodiscard]] bool operator==(const D3d11SbDepthKey&) const noexcept = default;
};

struct D3d11SbBlendKey {
    bool               blend_enable = false;
    D3d11SbBlendFactor src_factor   = D3d11SbBlendFactor::SrcAlpha;
    D3d11SbBlendFactor dst_factor   = D3d11SbBlendFactor::InvSrcAlpha;
    D3d11SbBlendOp     blend_op     = D3d11SbBlendOp::Add;
    uint8_t            write_mask   = 0x0Fu; // RGBA

    [[nodiscard]] bool operator==(const D3d11SbBlendKey&) const noexcept = default;
};

struct D3d11SbPipelineKey {
    D3d11SbRasterKey raster{};
    D3d11SbDepthKey  depth{};
    D3d11SbBlendKey  blend{};

    [[nodiscard]] bool operator==(const D3d11SbPipelineKey&) const noexcept = default;
};

struct D3d11SbHandle {
    uint32_t block_id = 0u;
    uint64_t key_hash = 0ull;

    [[nodiscard]] bool is_valid() const noexcept { return block_id != 0u; }
    [[nodiscard]] bool operator==(const D3d11SbHandle&) const noexcept = default;
};

struct D3d11SbPoolStats {
    size_t   capacity     = 0u;
    size_t   live_entries = 0u;
    uint64_t cache_hits   = 0ull;
    uint64_t cache_misses = 0ull;
    uint64_t evictions    = 0ull;
};

class VjD3d11StateBlockPool {
public:
    static constexpr size_t kDefaultCapacity = 512u;

    explicit VjD3d11StateBlockPool(size_t capacity = kDefaultCapacity);

    void reset() noexcept;

    // Interns a canonical hardware state key, returning an existing handle on hit or
    // allocating a new handle (evicting the least-recently-used block if full).
    [[nodiscard]] D3d11SbHandle intern(const D3d11SbPipelineKey& key);

    [[nodiscard]] const D3d11SbPipelineKey* find_key(uint32_t block_id) const noexcept;
    [[nodiscard]] static uint64_t hash_key(const D3d11SbPipelineKey& key) noexcept;

    // Canonical GX -> D3D11 state translation helpers matching Vulkan dynamic state
    [[nodiscard]] static D3d11SbCullMode map_gx_cull_mode(uint8_t gx_cull) noexcept;
    [[nodiscard]] static D3d11SbCompareFunc map_gx_compare_func(uint8_t gx_compare) noexcept;
    [[nodiscard]] static D3d11SbBlendFactor map_gx_blend_factor(uint8_t gx_factor, bool is_src) noexcept;
    [[nodiscard]] static D3d11SbBlendOp map_gx_blend_mode(uint8_t gx_blend_mode) noexcept;

    [[nodiscard]] D3d11SbPoolStats stats() const noexcept;

private:
    struct Entry {
        uint32_t           block_id       = 0u;
        uint64_t           key_hash       = 0ull;
        uint64_t           last_used_tick = 0ull;
        D3d11SbPipelineKey key{};
    };

    size_t             capacity_      = kDefaultCapacity;
    uint32_t           next_block_id_ = 1u;
    uint64_t           access_tick_   = 0ull;
    uint64_t           cache_hits_    = 0ull;
    uint64_t           cache_misses_  = 0ull;
    uint64_t           evictions_     = 0ull;
    std::vector<Entry> entries_;
};

} // namespace vj::gfx

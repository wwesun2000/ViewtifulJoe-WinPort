#include "../../src/gfx/vj_d3d11_state_block_pool.hpp"

#include <cstdint>
#include <iostream>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check((expr), #expr)

} // namespace

int main() {
    using namespace vj::gfx;

    VjD3d11StateBlockPool pool(3u);

    // 1. Deduplicated hash handles
    D3d11SbPipelineKey k_opaque{};
    k_opaque.raster.cull_mode  = VjD3d11StateBlockPool::map_gx_cull_mode(2u);
    k_opaque.depth.depth_func  = VjD3d11StateBlockPool::map_gx_compare_func(3u);
    k_opaque.blend.blend_enable = false;

    const auto h1 = pool.intern(k_opaque);
    const auto h1_dup = pool.intern(k_opaque);
    VJ_CHECK(h1.is_valid());
    VJ_CHECK(h1 == h1_dup);
    VJ_CHECK(pool.stats().cache_hits == 1ull);
    VJ_CHECK(pool.stats().cache_misses == 1ull);
    VJ_CHECK(pool.find_key(h1.block_id) != nullptr);
    VJ_CHECK(*pool.find_key(h1.block_id) == k_opaque);

    // 2. GX -> D3D11 blend/depth/cull mapping symmetry
    VJ_CHECK(VjD3d11StateBlockPool::map_gx_cull_mode(0u) == D3d11SbCullMode::None);
    VJ_CHECK(VjD3d11StateBlockPool::map_gx_cull_mode(1u) == D3d11SbCullMode::Front);
    VJ_CHECK(VjD3d11StateBlockPool::map_gx_cull_mode(2u) == D3d11SbCullMode::Back);
    VJ_CHECK(VjD3d11StateBlockPool::map_gx_compare_func(0u) == D3d11SbCompareFunc::Never);
    VJ_CHECK(VjD3d11StateBlockPool::map_gx_compare_func(1u) == D3d11SbCompareFunc::Less);
    VJ_CHECK(VjD3d11StateBlockPool::map_gx_compare_func(7u) == D3d11SbCompareFunc::Always);
    VJ_CHECK(VjD3d11StateBlockPool::map_gx_blend_factor(2u, true)  == D3d11SbBlendFactor::DstColor);
    VJ_CHECK(VjD3d11StateBlockPool::map_gx_blend_factor(2u, false) == D3d11SbBlendFactor::SrcColor);
    VJ_CHECK(VjD3d11StateBlockPool::map_gx_blend_factor(4u, true)  == D3d11SbBlendFactor::SrcAlpha);
    VJ_CHECK(VjD3d11StateBlockPool::map_gx_blend_factor(5u, false) == D3d11SbBlendFactor::InvSrcAlpha);
    VJ_CHECK(VjD3d11StateBlockPool::map_gx_blend_mode(1u) == D3d11SbBlendOp::Add);
    VJ_CHECK(VjD3d11StateBlockPool::map_gx_blend_mode(3u) == D3d11SbBlendOp::RevSub);

    // 3. Pool LRU eviction bounds (capacity = 3)
    D3d11SbPipelineKey k_alpha = k_opaque;
    k_alpha.blend.blend_enable = true;
    k_alpha.depth.depth_write  = false;
    const auto h2 = pool.intern(k_alpha);
    VJ_CHECK(h2 != h1);

    D3d11SbPipelineKey k_sub = k_alpha;
    k_sub.blend.blend_op = D3d11SbBlendOp::RevSub;
    const auto h3 = pool.intern(k_sub);
    VJ_CHECK(h3 != h2);
    VJ_CHECK(pool.stats().live_entries == 3u);

    // Touch h1 so h2 becomes LRU victim
    VJ_CHECK(pool.intern(k_opaque) == h1);

    D3d11SbPipelineKey k_hud = k_opaque;
    k_hud.depth.depth_enable = false;
    const auto h4 = pool.intern(k_hud);
    VJ_CHECK(h4.is_valid());
    VJ_CHECK(pool.stats().live_entries == 3u);
    VJ_CHECK(pool.stats().evictions == 1ull);
    VJ_CHECK(pool.find_key(h2.block_id) == nullptr); // h2 evicted!
    VJ_CHECK(pool.find_key(h1.block_id) != nullptr); // h1 retained!
    VJ_CHECK(pool.find_key(h3.block_id) != nullptr);
    VJ_CHECK(pool.find_key(h4.block_id) != nullptr);

    pool.reset();
    VJ_CHECK(pool.stats().live_entries == 0u);

    std::cout << "VjD3d11StateBlockPool tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}

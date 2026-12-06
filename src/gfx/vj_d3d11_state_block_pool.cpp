#include "vj_d3d11_state_block_pool.hpp"

#include <algorithm>

namespace vj::gfx {

VjD3d11StateBlockPool::VjD3d11StateBlockPool(size_t capacity)
    : capacity_(capacity > 0u ? capacity : 1u) {
    entries_.reserve(std::min<size_t>(capacity_, 64u));
}

void VjD3d11StateBlockPool::reset() noexcept {
    entries_.clear();
    next_block_id_ = 1u;
    access_tick_   = 0ull;
    cache_hits_    = 0ull;
    cache_misses_  = 0ull;
    evictions_     = 0ull;
}

uint64_t VjD3d11StateBlockPool::hash_key(const D3d11SbPipelineKey& key) noexcept {
    uint64_t h = 14695981039346656037ull;
    auto mix = [&h](uint8_t byte) noexcept {
        h ^= static_cast<uint64_t>(byte);
        h *= 1099511628211ull;
    };

    mix(static_cast<uint8_t>(key.raster.cull_mode));
    mix(static_cast<uint8_t>(key.raster.front_ccw ? 1u : 0u));
    mix(static_cast<uint8_t>(key.raster.scissor_enable ? 1u : 0u));
    mix(static_cast<uint8_t>(key.raster.depth_clip ? 1u : 0u));
    mix(static_cast<uint8_t>(key.raster.multisample ? 1u : 0u));

    mix(static_cast<uint8_t>(key.depth.depth_enable ? 1u : 0u));
    mix(static_cast<uint8_t>(key.depth.depth_write ? 1u : 0u));
    mix(static_cast<uint8_t>(key.depth.depth_func));

    mix(static_cast<uint8_t>(key.blend.blend_enable ? 1u : 0u));
    mix(static_cast<uint8_t>(key.blend.src_factor));
    mix(static_cast<uint8_t>(key.blend.dst_factor));
    mix(static_cast<uint8_t>(key.blend.blend_op));
    mix(key.blend.write_mask);
    return h;
}

D3d11SbHandle VjD3d11StateBlockPool::intern(const D3d11SbPipelineKey& key) {
    access_tick_ += 1ull;
    const uint64_t h = hash_key(key);

    for (auto& e : entries_) {
        if (e.key_hash == h && e.key == key) {
            e.last_used_tick = access_tick_;
            cache_hits_ += 1ull;
            return D3d11SbHandle{e.block_id, e.key_hash};
        }
    }

    cache_misses_ += 1ull;
    if (entries_.size() >= capacity_) {
        auto victim = std::min_element(
            entries_.begin(),
            entries_.end(),
            [](const Entry& a, const Entry& b) {
                return a.last_used_tick < b.last_used_tick;
            }
        );
        if (victim != entries_.end()) {
            entries_.erase(victim);
            evictions_ += 1ull;
        }
    }

    Entry neo{};
    neo.block_id       = next_block_id_++;
    neo.key_hash       = h;
    neo.last_used_tick = access_tick_;
    neo.key            = key;
    entries_.push_back(neo);
    return D3d11SbHandle{neo.block_id, neo.key_hash};
}

const D3d11SbPipelineKey* VjD3d11StateBlockPool::find_key(uint32_t block_id) const noexcept {
    for (const auto& e : entries_) {
        if (e.block_id == block_id) {
            return &e.key;
        }
    }
    return nullptr;
}

D3d11SbCullMode VjD3d11StateBlockPool::map_gx_cull_mode(uint8_t gx_cull) noexcept {
    switch (gx_cull) {
        case 1u:  return D3d11SbCullMode::Front; // GX_CULL_FRONT
        case 2u:  return D3d11SbCullMode::Back;  // GX_CULL_BACK
        case 0u:
        default:  return D3d11SbCullMode::None;  // GX_CULL_NONE
    }
}

D3d11SbCompareFunc VjD3d11StateBlockPool::map_gx_compare_func(uint8_t gx_compare) noexcept {
    switch (gx_compare) {
        case 0u: return D3d11SbCompareFunc::Never;
        case 1u: return D3d11SbCompareFunc::Less;
        case 2u: return D3d11SbCompareFunc::Equal;
        case 3u: return D3d11SbCompareFunc::LessEqual;
        case 4u: return D3d11SbCompareFunc::Greater;
        case 5u: return D3d11SbCompareFunc::NotEqual;
        case 6u: return D3d11SbCompareFunc::GreaterEqual;
        case 7u:
        default: return D3d11SbCompareFunc::Always;
    }
}

D3d11SbBlendFactor VjD3d11StateBlockPool::map_gx_blend_factor(uint8_t gx_factor, bool is_src) noexcept {
    switch (gx_factor) {
        case 0u: return D3d11SbBlendFactor::Zero;
        case 1u: return D3d11SbBlendFactor::One;
        case 2u: return is_src ? D3d11SbBlendFactor::DstColor : D3d11SbBlendFactor::SrcColor;
        case 3u: return is_src ? D3d11SbBlendFactor::InvDstColor : D3d11SbBlendFactor::InvSrcColor;
        case 4u: return D3d11SbBlendFactor::SrcAlpha;
        case 5u: return D3d11SbBlendFactor::InvSrcAlpha;
        case 6u: return D3d11SbBlendFactor::DstAlpha;
        case 7u: return D3d11SbBlendFactor::InvDstAlpha;
        default: return D3d11SbBlendFactor::One;
    }
}

D3d11SbBlendOp VjD3d11StateBlockPool::map_gx_blend_mode(uint8_t gx_blend_mode) noexcept {
    switch (gx_blend_mode) {
        case 3u: return D3d11SbBlendOp::RevSub; // GX_BM_SUBTRACT (dst - src)
        case 1u:
        default: return D3d11SbBlendOp::Add;    // GX_BM_BLEND
    }
}

D3d11SbPoolStats VjD3d11StateBlockPool::stats() const noexcept {
    D3d11SbPoolStats st{};
    st.capacity     = capacity_;
    st.live_entries = entries_.size();
    st.cache_hits   = cache_hits_;
    st.cache_misses = cache_misses_;
    st.evictions    = evictions_;
    return st;
}

} // namespace vj::gfx

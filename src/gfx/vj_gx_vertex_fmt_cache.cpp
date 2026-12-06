#include "vj_gx_vertex_fmt_cache.hpp"

#include <cstddef>

namespace vj::gfx {

void VjGxVertexFmtCache::reset() noexcept {
    cache_.clear();
    next_decl_id_ = 1u;
    cache_hits_   = 0ull;
    cache_misses_ = 0ull;
}

uint64_t VjGxVertexFmtCache::hash_layout_key(const VtxFmtLayoutKey& key) noexcept {
    uint64_t h = 14695981039346656037ull;
    auto mix_u32 = [&h](uint32_t v) noexcept {
        for (int s = 0; s < 32; s += 8) {
            h ^= static_cast<uint64_t>((v >> s) & 0xFFu);
            h *= 1099511628211ull;
        }
    };
    mix_u32(key.attr_mask);
    mix_u32(key.vtx_stride);
    return h;
}

const VtxFmtCompiledDecl& VjGxVertexFmtCache::get_or_build(const VtxFmtLayoutKey& key) {
    const uint64_t h = hash_layout_key(key);
    for (const auto& entry : cache_) {
        if (entry.key_hash == h && entry.key == key) {
            cache_hits_ += 1ull;
            return entry;
        }
    }
    cache_misses_ += 1ull;
    cache_.push_back(build_decl(next_decl_id_++, h, key));
    return cache_.back();
}

bool VjGxVertexFmtCache::is_compatible_with_gx_vertex(const VtxFmtCompiledDecl& decl) noexcept {
    if (decl.key.vtx_stride != kVtxFmtCanonicalStride) {
        return false;
    }
    for (const auto& attr : decl.attributes) {
        if (attr.byte_offset + attr.byte_size > kVtxFmtCanonicalStride) {
            return false;
        }
    }
    const auto* pos = find_attribute(decl, VtxFmtAttributeId::Pos);
    return (pos != nullptr && pos->byte_offset == static_cast<uint32_t>(offsetof(vj::GXVertex, pos)));
}

const VtxFmtAttributeDesc* VjGxVertexFmtCache::find_attribute(
    const VtxFmtCompiledDecl& decl,
    VtxFmtAttributeId attr_id
) noexcept {
    for (const auto& attr : decl.attributes) {
        if (attr.attr_id == attr_id) {
            return &attr;
        }
    }
    return nullptr;
}

VtxFmtCacheStats VjGxVertexFmtCache::stats() const noexcept {
    VtxFmtCacheStats st{};
    st.cached_decls = cache_.size();
    st.cache_hits   = cache_hits_;
    st.cache_misses = cache_misses_;
    return st;
}

VtxFmtCompiledDecl VjGxVertexFmtCache::build_decl(
    uint32_t decl_id,
    uint64_t key_hash,
    const VtxFmtLayoutKey& key
) {
    VtxFmtCompiledDecl decl{};
    decl.decl_id  = decl_id;
    decl.key_hash = key_hash;
    decl.key      = key;

    const uint32_t m = key.attr_mask;
    if ((m & kVtxAttrBitPos) != 0u) {
        decl.attributes.push_back({
            VtxFmtAttributeId::Pos, 0u, "POSITION", 0u, VtxFmtDataFormat::Float3,
            static_cast<uint32_t>(offsetof(vj::GXVertex, pos)), 12u
        });
    }
    if ((m & kVtxAttrBitNrm) != 0u) {
        decl.attributes.push_back({
            VtxFmtAttributeId::Nrm, 1u, "NORMAL", 0u, VtxFmtDataFormat::Float3,
            static_cast<uint32_t>(offsetof(vj::GXVertex, nrm)), 12u
        });
    }
    if ((m & kVtxAttrBitClr0) != 0u) {
        decl.attributes.push_back({
            VtxFmtAttributeId::Clr0, 2u, "COLOR", 0u, VtxFmtDataFormat::Float4,
            static_cast<uint32_t>(offsetof(vj::GXVertex, color0)), 16u
        });
    }
    if ((m & kVtxAttrBitTex0) != 0u) {
        decl.attributes.push_back({
            VtxFmtAttributeId::Tex0, 3u, "TEXCOORD", 0u, VtxFmtDataFormat::Float2,
            static_cast<uint32_t>(offsetof(vj::GXVertex, uv0)), 8u
        });
    }
    // Extended TEX1..TEX3 map past the 48-byte canonical GXVertex when requested
    uint32_t ext_offset = kVtxFmtCanonicalStride;
    const uint32_t ext_bits[3] = {kVtxAttrBitTex1, kVtxAttrBitTex2, kVtxAttrBitTex3};
    const VtxFmtAttributeId ext_ids[3] = {
        VtxFmtAttributeId::Tex1, VtxFmtAttributeId::Tex2, VtxFmtAttributeId::Tex3
    };
    for (uint32_t i = 0u; i < 3u; ++i) {
        if ((m & ext_bits[i]) != 0u) {
            decl.attributes.push_back({
                ext_ids[i], 4u + i, "TEXCOORD", 1u + i, VtxFmtDataFormat::Float2,
                ext_offset, 8u
            });
            ext_offset += 8u;
        }
    }

    decl.compatible_48b = is_compatible_with_gx_vertex(decl);
    return decl;
}

} // namespace vj::gfx
